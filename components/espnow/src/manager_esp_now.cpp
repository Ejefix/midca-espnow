#include "manager_esp_now.h"
#include "espnow_log.h"
#include "espnow_api.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>
#include "esp_mac.h"
#include "esp_random.h"
#include <vector>

#include "esp_spiffs.h"
#include "ed25519_api.h"

namespace
{
    // Time since boot in milliseconds — for the log prefix.
    unsigned uptimeMs()
    {
        return static_cast<unsigned>(xTaskGetTickCount() * portTICK_PERIOD_MS);
    }

    // MAC as text "AA:BB:CC:DD:EE:FF".
    const char *macText(const uint8_t *mac, char *buf)
    {
        std::snprintf(buf, 18, "%02X:%02X:%02X:%02X:%02X:%02X",
                      mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        return buf;
    }

    /* The whitelist is a file on SPIFFS:
     *   /spiffs/whitelistEspNow.bin
     * The application decides whether to mount SPIFFS (partition label "spiffs").
     * If it is not mounted, the whitelist works in RAM only: load warns and starts
     * empty, save warns and does nothing. No error/abort in that case.
     * File format: "WLST" + version (1 byte) + count (uint16) + count × 6-byte MAC.
     * A mounted write failure keeps the list dirty; begin() retries every 10 s. */
constexpr const char *mWlPath = "/spiffs/whitelistEspNow.bin";
constexpr const char *mWlSpiffsPartition = "spiffs";
constexpr uint8_t mWlMagic[4] = {'W', 'L', 'S', 'T'};
constexpr uint8_t mWlVersion = 1;
} // namespace

std::atomic<uint32_t> ManagerEspNow::mWhitelistSyncIntervalMs{30u * 60u * 1000u};
std::atomic<uint32_t> ManagerEspNow::mScanIntervalMs{60000u};
const uint64_t *ManagerEspNow::mTestWhitelistFixture = nullptr;
size_t ManagerEspNow::mTestWhitelistFixtureCount = 0;
ManagerEspNow *ManagerEspNow::mActive = nullptr;

void ManagerEspNow::setScanInterval(uint32_t ms)
{
    if (ms < 1000u)
    {
        ms = 1000u;
    }
    if (ms > 600000u)
    {
        ms = 600000u;
    }
    mScanIntervalMs.store(ms);
}

void ManagerEspNow::setCountry(const char *code)
{
    EspNowLink::setCountry(code);
}

EspNowInitResult ManagerEspNow::init(int core) // Initialize the manager
{
    mActive = this;

    if ((core != 0) && (core != 1))
    {
        return EspNowInitResult::CoreError;
    }

    runCore = core;
    running = true;
    status = Mode::Normal;
    registrator.setScanAllowed(false); // link is not up yet; updated once link is ready
    registrator.setPeersPresent(false);
    registrator.setScanTimeout(3u * mScanIntervalMs.load());
    registrator.resetTimer(uptimeMs());
    ESPNOW_LOGF("[ESPNOW] init: link\n");
    auto answer = link.init(); // Initialize ESP-NOW
    ESPNOW_LOGF("[ESPNOW] init: link -> %d\n", static_cast<int>(answer));

    // MAC of our device
    esp_read_mac(ownMac, ESP_MAC_WIFI_STA); // Get the Wi-Fi interface MAC
    {
        char own[18]{};
        ESPNOW_LOGF("[ESPNOW] my MAC: %s (numeric %llu), channel %u\n",
                    macText(ownMac, own),
                    static_cast<unsigned long long>(get_mac_ESP(ownMac)),
                    static_cast<unsigned>(link.channel()));
    }

    if (answer != EspNowInitResult::Ok) // Report the real failure cause first
    {
        return answer;
    }

    if (!loadWhitelist())
    {
        ESPNOW_LOGF("[ESPNOW] whitelist: failed to read from SPIFFS\n");
        return EspNowInitResult::StorageFailed;
    }
    ESPNOW_LOGF("[ESPNOW] init: whitelist ok\n");

    {
        ESPNOW_LOGF("[ESPNOW] init: create scan task\n");
        runningTasks.fetch_add(1);
        BaseType_t result = xTaskCreatePinnedToCore( // Create the task
            scanTask,                                // Task function
            "NetworkScan",                           // Task name
            espnowAPI::scanTaskStack,                // Stack size
            this,                                    // Pass the object
            1,                                       // Priority
            nullptr,                                 // No handle: the task exits by itself
            runCore                                  // Current core
        );

        if (result != pdPASS) // Check task creation
        {
            runningTasks.fetch_sub(1);
            ESPNOW_LOGF("[ESPNOW] Failed to create scan task!\n"); // Log the error
            return EspNowInitResult::EspNowInitFailed;             // Return the error
        }
    }

    {
        ESPNOW_LOGF("[ESPNOW] init: create whitelist sync task\n");
        runningTasks.fetch_add(1);
        BaseType_t result = xTaskCreatePinnedToCore( // Create the task
            whitelistSyncTask,                       // Task function
            "WhitelistSync",                         // Task name
            espnowAPI::scanTaskStack,                // Stack size
            this,                                    // Pass the object
            1,                                       // Priority
            nullptr,                                 // No handle: the task exits by itself
            runCore                                  // Current core
        );

        if (result != pdPASS) // Check task creation
        {
            runningTasks.fetch_sub(1);
            ESPNOW_LOGF("[ESPNOW] Failed to create whitelist sync task!\n");
            return EspNowInitResult::EspNowInitFailed;
        }
    }

    registrator.setScanAllowed(!link.isStaConnected());
    registrator.setPeersPresent(!isWhitelistEmpty());
    ESPNOW_LOGF("[ESPNOW] init: done\n");
    return EspNowInitResult::Ok;
}

void ManagerEspNow::scanTask(void *arg) // Periodic discovery task
{
    auto *self = static_cast<ManagerEspNow *>(arg); // Get the manager object

    while (self->running.load()) // Main loop
    {
        if (self->status.load() == Mode::Normal)
        {
            self->sendDiscoveryRequest(self);
        }

        const uint32_t until = uptimeMs() + mScanIntervalMs.load();
        while (self->running.load() && (static_cast<int32_t>(until - uptimeMs()) > 0))
        {
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }

    self->runningTasks.fetch_sub(1);
    vTaskDelete(nullptr);
}

void ManagerEspNow::change_channelTask(void *arg)
{
    auto *self = static_cast<ManagerEspNow *>(arg); // Get the manager object

    if (self->waitWhileRunning(1000))
    {
        int channel{1};
        int errors{};
        self->registrator.clear();
        while (self->running.load() && channel < 14 && errors < 4)
        {
            if (self->link.setChannel(channel))
            {
                ++channel;
                errors = 0;
                self->sendDiscoveryRequest(self);
            }
            else
            {
                ++errors;
            }
            if (!self->waitWhileRunning(300))
            {
                break;
            }
        }

        if (self->running.load())
        {
            /* Grace window before choosing the channel: peers may answer the last
             * probes slightly after the per-channel dwell (observed up to ~0.7 s
             * with several boards on the air). Keep the status Scanning while
             * waiting so begin() still feeds those late replies to the registrator;
             * otherwise the scan would fall back to the default channel. */
            self->waitWhileRunning(600);
        }

        if (self->running.load())
        {
            /* ManagerChannelScan decides which channel we should be on and whether the
             * current channel needs changing: the AP channel reported by whitelisted
             * STA peers, or the default channel when there is no such report. */
            const uint8_t target = self->registrator.selectChannel(self->link.channelDefault());
            if (target != self->link.channel())
            {
                self->link.setChannel(target);
            }
            /* Scan complete: entering Normal resets the scan timer. */
            std::lock_guard<std::mutex> lock(self->stateMutex);
            self->setStatus(Mode::Normal);
        }
    }

    self->runningTasks.fetch_sub(1);
    vTaskDelete(nullptr);
}

void ManagerEspNow::registerTask(void *arg)
{
    auto *self = static_cast<ManagerEspNow *>(arg); // Get the manager object
    TickType_t start = xTaskGetTickCount();
    TickType_t duration = pdMS_TO_TICKS(self->interval_register.load());

    for (;;)
    {
        TickType_t nextSend = start;
        while (self->running.load() && (xTaskGetTickCount() - start) < duration) // Run for the window duration
        {
            const TickType_t now = xTaskGetTickCount();
            if (static_cast<int32_t>(now - nextSend) >= 0)
            {
                if (self->set_default_channel())
                {
                    ESPNOW_LOGF("[ESPNOW] TX registration: current channel = %u\n", // Log the current channel
                                static_cast<unsigned>(self->link.channel()));       // Cast the channel for printf
                    const auto id = self->hashCommandId();
                    const auto data = NetworkCommandBuilder::request(NetworkCommand::RegisterRequest, id);
                    if (self->link.isReady() && !data.empty())
                    {
                        const unsigned ms = uptimeMs();
                        ESPNOW_LOGF("[ESPNOW %u.%03u] TX  registration: request, req=%u\n",
                                    ms / 1000, ms % 1000, static_cast<unsigned>(id));
                        self->addPendingId(id);
                        if (!self->link.send(data))
                        {
                            self->removePendingId(id);
                            ESPNOW_LOGF("[ESPNOW] registration request not sent\n");
                        }
                    }

                    /* A short registration window needs more than one request:
                     * period = window/3, clamped to 5..30 seconds. */
                    uint32_t periodMs = static_cast<uint32_t>(self->interval_register.load()) / 3u;
                    if (periodMs < 5000u)
                    {
                        periodMs = 5000u;
                    }
                    if (periodMs > 30000u)
                    {
                        periodMs = 30000u;
                    }
                    nextSend = xTaskGetTickCount() + pdMS_TO_TICKS(periodMs);
                }
                else
                {
                    nextSend = xTaskGetTickCount() + pdMS_TO_TICKS(1000);
                }
            }

            /* Sleep until the next request or the end of the window, whichever
             * comes first; wake up early when registerESP() extends the window. */
            TickType_t wake = nextSend;
            const TickType_t windowEnd = start + duration;
            if (static_cast<int32_t>(wake - windowEnd) > 0)
            {
                wake = windowEnd;
            }
            while (self->running.load() && (static_cast<int32_t>(xTaskGetTickCount() - wake) < 0))
            {
                if (self->restartTask.exchange(false))
                {
                    start = xTaskGetTickCount();
                    duration = pdMS_TO_TICKS(self->interval_register.load());
                    nextSend = start;
                    break;
                }
                vTaskDelay(pdMS_TO_TICKS(20));
            }
        }

        /* End of the window. Decide under stateMutex: either a restart was requested
         * (registerESP() may have set it just before the window closed), or the window
         * is really over and the resulting status is published. */
        bool restart = false;
        const bool wlEmpty = self->isWhitelistEmpty();
        {
            std::lock_guard<std::mutex> lock(self->stateMutex);
            if (self->running.load() && self->restartTask.exchange(false))
            {
                restart = true;
            }
            else
            {
                /* The window is over. Entering Normal resets ManagerChannelScan's timer;
                 * after the timeout it will decide to scan (if peers are known and we are
                 * not tied to an access point). */
                self->setStatus(Mode::Normal);
            }
        }

        if (restart)
        {
            start = xTaskGetTickCount();
            duration = pdMS_TO_TICKS(self->interval_register.load());
            continue;
        }

        if (wlEmpty)
        {
            ESPNOW_LOGF("[ESPNOW] registration complete: whitelist is empty, no scan needed\n");
        }
        else
        {
            ESPNOW_LOGF("[ESPNOW] registration complete: peers present, scan timer restarted\n");
        }
        break;
    }

    self->runningTasks.fetch_sub(1);
    vTaskDelete(nullptr);
}

bool ManagerEspNow::set_default_channel()
{
    const uint8_t channel{1};
    if (link.channel() != channel && link.isStaConnected())
    {
        if (link.disconnectFromAp())
        {
            return link.setChannel(channel);
        }
    }
    return link.setChannel(channel);
}

EspNowInitResult ManagerEspNow::scanChannels() // Explicit channel scan request
{
    /* Ask ManagerChannelScan whether scanning is allowed (e.g. not while connected to
     * an access point: the AP defines the channel). */
    registrator.setScanAllowed(!link.isStaConnected());
    registrator.setPeersPresent(!isWhitelistEmpty());
    if (!running.load() || !registrator.isScan())
    {
        ESPNOW_LOGF("[ESPNOW] scanChannels: scanning is not allowed (connected to AP or disabled)\n");
        return EspNowInitResult::InitError;
    }
    return startScan();
}

EspNowInitResult ManagerEspNow::startScan() // Execute the scan decision
{
    Mode previous{};
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        /* A scan starts only from a normal state: a repeated call during
         * scanning/registration is ignored, otherwise two channel switchers interfere
         * with each other. */
        if (status.load() != Mode::Normal)
        {
            ESPNOW_LOGF("[ESPNOW] scanChannels: manager busy (status=%d), scan not started\n",
                        static_cast<int>(status.load()));
            return EspNowInitResult::InitError;
        }
        previous = status.load();
        status.store(Mode::Scanning);
    }

    runningTasks.fetch_add(1);
    BaseType_t result = xTaskCreatePinnedToCore( // Create the task
        change_channelTask,                      // Task function
        "change_channel",                        // Task name
        espnowAPI::channelTaskStack,             // Stack size
        this,                                    // Pass the object
        2,                                       // Priority
        nullptr,                                 // No handle: the task exits by itself
        runCore                                  // Current core
    );

    if (result != pdPASS) // Check task creation
    {
        runningTasks.fetch_sub(1);
        {
            std::lock_guard<std::mutex> lock(stateMutex);
            status.store(previous);
        }
        ESPNOW_LOGF("[ESPNOW] Failed to create scan task!\n"); // Log the error
        return EspNowInitResult::EspNowInitFailed;             // Return the error
    }

    return EspNowInitResult::Ok;
}
ManagerEspNow::Mode ManagerEspNow::begin() // Received frame dispatcher
{
    if (!link.isReady())
    {
        return status.load();
    }

    /* Feed the scan decision manager: radio state, whitelist presence, timeout. */
    registrator.setScanAllowed(!link.isStaConnected());
    registrator.setPeersPresent(!isWhitelistEmpty());
    registrator.setScanTimeout(3u * mScanIntervalMs.load());

    trimPending(); // Trim the queue of sent IDs

    for (const ReceivedFrame &packet : link.read())
    {
        if (isOwnPacket(packet)) // Our own frame — skip
        {
            continue;
        }

        if (packet.len < mHeaderSize) // Smaller than the header — cannot parse
        {
            continue;
        }

        const uint32_t id = readRequestId(packet); // ID from the header

        switch (packet.data[0])
        {
        case static_cast<uint8_t>(NetworkCommand::DiscoveryRequest):
            onDiscoveryRequest(packet, id);
            break;

        case static_cast<uint8_t>(NetworkCommand::RegisterRequest):
            /* Known MACs are handled by onRegisterRequest() too: it verifies the
             * signature and sends RegisterResponse without adding the MAC again.
             * This lets a peer whose earlier reply was lost confirm its request. */
            onRegisterRequest(packet, id);
            break;

        case static_cast<uint8_t>(NetworkCommand::DiscoveryResponse):
            onDiscoveryResponse(packet, id);
            break;

        case static_cast<uint8_t>(NetworkCommand::RegisterResponse):
            onRegisterResponse(packet, id);
            break;

        case static_cast<uint8_t>(NetworkCommand::WhitelistRequest):
            if (isWhitelist(packet.srcMac))
                onWhitelistRequest(packet, id);
            break;

        case static_cast<uint8_t>(NetworkCommand::WhitelistResponse):
            if (isWhitelist(packet.srcMac))
                onWhitelistResponse(packet, id);
            break;

        default:
            break;
        }
    }

    /* Deferred whitelist save if the previous one failed (at most once every 10 s). */
    if (whitelistNeedsSave() &&
        (static_cast<int32_t>(uptimeMs() - whitelistRetryAtMs.load()) >= 0))
    {
        if (saveWhitelist())
        {
            ESPNOW_LOGF("[ESPNOW] whitelist: deferred SPIFFS save completed\n");
        }
    }

    /* ManagerChannelScan owns the decision: needScan() is true when scanning is
     * allowed (not connected to an AP), peers exist and no reset event arrived for
     * the configured timeout. ManagerEspNow only starts the scan. */
    if ((status.load() == Mode::Normal) && registrator.needScan(uptimeMs()))
    {
        ESPNOW_LOGF("[ESPNOW] ManagerChannelScan: timer expired, starting channel scan\n");
        const EspNowInitResult sr = startScan();
        if (sr != EspNowInitResult::Ok)
        {
            ESPNOW_LOGF("[ESPNOW] automatic channel scan not started: %s\n", espNowInitResultText(sr));
        }
    }

    return status.load();
}

void ManagerEspNow::setStatus(Mode next)
{
    if (next == Mode::Normal)
    {
        registrator.resetTimer(uptimeMs()); // entering Normal restarts the scan timer
    }
    status.store(next);
}

// --- requests --------------------------------------------------------------

void ManagerEspNow::onDiscoveryRequest(const ReceivedFrame &packet, uint32_t id) // "Who is nearby?"
{
    auto data = NetworkCommandBuilder::answer(NetworkCommand::DiscoveryResponse, id, link.channel(), link.channelSource());

    if (!link.isReady() || data.empty())
    {
        return;
    }

    const unsigned ms = uptimeMs();
    char from[18]{};
    ESPNOW_LOGF("[ESPNOW %u.%03u] RX  scan: nearby-peer request from %s, replying\n",
                ms / 1000, ms % 1000, macText(packet.srcMac, from));
    if (!link.send(data))
    {
        ESPNOW_LOGF("[ESPNOW] scan reply not sent\n");
    }
}

void ManagerEspNow::onRegisterRequest(const ReceivedFrame &packet, uint32_t id) // Registration
{
    if (status.load() != Mode::Registering) // Accept registration only in our own window
    {
        return;
    }

    const uint64_t mac = get_mac_ESP(packet.srcMac);

    if (packet.len < mHeaderSize + 64) // No signature
    {
        return;
    }

    uint8_t signature[64]{};
    std::memcpy(signature, packet.data + mHeaderSize, sizeof(signature));

    const unsigned ms = uptimeMs();
    char from[18]{};

    if (ed25519API::verify(mac, signature) != Ed25519Result::Ok) // Signature mismatch
    {
        ESPNOW_LOGF("[ESPNOW %u.%03u] RX  registration: request from %s, signature INVALID, ignoring\n",
                    ms / 1000, ms % 1000, macText(packet.srcMac, from));
        return;
    }

    bool added = false;
    bool full = false;
    size_t count = 0;
    {
        std::lock_guard<std::mutex> lock(whitelistMutex);
        const bool known = whitelist.find(mac) != whitelist.end();
        if (!known && (whitelist.size() >= espnowAPI::max_whitelist))
        {
            full = true;
        }
        else
        {
            added = whitelist.insert(mac).second;
        }
        count = whitelist.size();
    }

    if (full) // Whitelist limit reached — reject new devices
    {
        ESPNOW_LOGF("[ESPNOW %u.%03u] RX registration: request from %s, whitelist full (%u MAC), ignoring\n",
                    ms / 1000, ms % 1000, macText(packet.srcMac, from),
                    static_cast<unsigned>(espnowAPI::max_whitelist));
        return;
    }

    if (added) // New MAC — save to SPIFFS immediately (if mounted)
    {
        saveWhitelist();
    }

    ESPNOW_LOGF("[ESPNOW %u.%03u] RX registration: request from %s, signature OK, whitelist: %zu addresses\n",
                ms / 1000, ms % 1000, macText(packet.srcMac, from), count);

    auto data = NetworkCommandBuilder::answer(NetworkCommand::RegisterResponse, id, link.channel(), link.channelSource());

    if (link.isReady() && !data.empty())
    {
        if (!link.send(data))
        {
            ESPNOW_LOGF("[ESPNOW] registration reply not sent\n");
        }
    }
}

// --- responses -------------------------------------------------------------

void ManagerEspNow::onDiscoveryResponse(const ReceivedFrame &packet, uint32_t id) // Reply to our scan
{
    if (packet.len < mHeaderSize + 2) // Channel + channel source
    {
        return;
    }

    if (!isPendingId(id)) // Reply is not for our request
    {
        return;
    }

    const uint8_t channel = packet.data[mHeaderSize];
    const auto source = static_cast<ChannelSource>(packet.data[mHeaderSize + 1]);

    const unsigned ms = uptimeMs();
    char from[18]{};
    ESPNOW_LOGF("[ESPNOW %u.%03u] RX  scan: nearby-peer response from %s, channel = %u (%s), req = %u\n",
                ms / 1000, ms % 1000, macText(packet.srcMac, from),
                static_cast<unsigned>(channel),
                source == ChannelSource::AccessPoint ? "from router" : "default",
                static_cast<unsigned>(id));

    /* Report the event to ManagerChannelScan: an AP-connected whitelisted peer
     * answered, so we are on the router channel and the scan timer is reset.
     * Non-connected peers do not reset it: two PLAIN boards on a stale channel must
     * not keep each other alive and never follow the router. */
    if (isWhitelist(packet.srcMac))
    {
        registrator.notePeerReply(ms, source == ChannelSource::AccessPoint);
    }

    if (status.load() == Mode::Scanning && isWhitelist(packet.srcMac) && source == ChannelSource::AccessPoint)
    {
        manager_channel_scan mcu{};
        mcu.wifi = source == ChannelSource::AccessPoint;
        mcu.channel = channel;
        mcu.id = get_mac_ESP(packet.srcMac);
        registrator.add(mcu);
    }
}

void ManagerEspNow::onRegisterResponse(const ReceivedFrame &packet, uint32_t id) // We have been registered
{
    if (status.load() != Mode::Registering || !isPendingId(id)) // Not waiting or foreign ID
    {
        return;
    }

    const unsigned ms = uptimeMs();
    char from[18]{};
    ESPNOW_LOGF("[ESPNOW %u.%03u] RX  registration: %s confirmed our request, req=%u\n",
                ms / 1000, ms % 1000, macText(packet.srcMac, from), static_cast<unsigned>(id));
}

// --- whitelist exchange ----------------------------------------------------

void ManagerEspNow::setWhitelistSyncInterval(uint32_t seconds)
{
    if ((seconds == 0) || (seconds > 24u * 60u * 60u))
    {
        return;
    }
    mWhitelistSyncIntervalMs.store(seconds * 1000u);
}

void ManagerEspNow::setWhitelistFixture(const uint64_t *list, size_t count)
{
    mTestWhitelistFixture = list;
    mTestWhitelistFixtureCount = (list != nullptr) ? count : 0;
}

void ManagerEspNow::onWhitelistRequest(const ReceivedFrame &packet, uint32_t id)
{
    /* Snapshot under the lock, send without it: sending up to seven frames must not
     * block registration, whitelist changes or the sync task. */
    std::vector<uint64_t> snapshot;
    const uint64_t *fixture = mTestWhitelistFixture;
    const size_t fixtureCount = mTestWhitelistFixtureCount;
    if ((fixture != nullptr) && (fixtureCount > 0))
    {
        /* Test-only: every board answers with the same fixed list so the
         * whitelist exchange is deterministic and all boards converge to it. */
        snapshot.assign(fixture, fixture + fixtureCount);
        const unsigned ms = uptimeMs();
        ESPNOW_LOGF("[ESPNOW %u.%03u] whitelist sync: fixed fixture snapshot -> %zu addresses\n",
                    ms / 1000, ms % 1000, snapshot.size());
    }
    else
    {
        std::lock_guard<std::mutex> lock(whitelistMutex);
        snapshot.assign(whitelist.begin(), whitelist.end());
    }

    if (snapshot.empty())
    {
        return;
    }

    {
        const unsigned ms = uptimeMs();
        char from[18]{};
        ESPNOW_LOGF("[ESPNOW %u.%03u] whitelist sync: TX list broadcast (request from %s), %zu addresses\n",
                    ms / 1000, ms % 1000, macText(packet.srcMac, from), snapshot.size());
    }

    constexpr size_t kBatch = NetworkCommandBuilder::mWhitelistBatchEntries;
    const size_t frames = (snapshot.size() + kBatch - 1) / kBatch;
    size_t frameIndex = 0;
    for (size_t offset = 0; offset < snapshot.size(); offset += kBatch)
    {
        const size_t count = std::min(kBatch, snapshot.size() - offset);
        auto data = NetworkCommandBuilder::whitelistResponse(id, snapshot, offset, count);
        if (data.empty())
        {
            ESPNOW_LOGF("[ESPNOW] whitelist sync: response frame %zu/%zu not built\n",
                        frameIndex + 1, frames);
            ++frameIndex;
            continue;
        }
        const unsigned ms = uptimeMs();
        ESPNOW_LOGF("[ESPNOW %u.%03u] whitelist sync: TX list broadcast, frame %zu/%zu, %zu addresses, %zu bytes\n",
                    ms / 1000, ms % 1000,
                    frameIndex + 1, frames, count, data.size());
        if (!link.send(data))
        {
            ESPNOW_LOGF("[ESPNOW] whitelist sync: response frame %zu/%zu not sent\n",
                        frameIndex + 1, frames);
        }
        ++frameIndex;
    }

    /* Responses are broadcast; the requester is not added to the unicast peer cache. */
}

void ManagerEspNow::onWhitelistResponse(const ReceivedFrame &packet, uint32_t id)
{
    if (packet.len < mHeaderSize + sizeof(uint64_t))
    {
        return; // Too short to carry at least one MAC
    }
    uint32_t receivedId{};
    std::memcpy(&receivedId, packet.data + 1, sizeof(receivedId));

    if (receivedId != id)
    {
        return;
    }

    const size_t payloadSize = packet.len - mHeaderSize;
    const size_t maxPayload = NetworkCommandBuilder::mWhitelistBatchEntries * sizeof(uint64_t);

    if ((payloadSize == 0) || ((payloadSize % sizeof(uint64_t)) != 0) || (payloadSize > maxPayload))
    {
        return; // Not a whole number of MACs or more than one batch allows
    }

    const uint64_t own = get_mac_ESP(ownMac);
    const size_t received = payloadSize / sizeof(uint64_t);
    size_t added{0};
    for (size_t offset = 0; offset < payloadSize; offset += sizeof(uint64_t))
    {
        uint64_t mac{};
        std::memcpy(&mac, packet.data + mHeaderSize + offset, sizeof(mac));
        if ((mac != 0) && (mac != own) && !isWhitelistFull()) // Skip empty and own MAC
        {
            std::lock_guard<std::mutex> lock(whitelistMutex);
            if (whitelist.insert(mac).second)
            {
                ++added;
            }
        }
    }
    size_t total{0};
    {
        std::lock_guard<std::mutex> lock(whitelistMutex);
        total = whitelist.size();
    }
    if (added > 0)
    {
        saveWhitelist();
    }

    const unsigned ms = uptimeMs();
    char from[18]{};
    ESPNOW_LOGF("[ESPNOW %u.%03u] whitelist sync: from %s: received %zu, added %zu, total %zu\n",
                ms / 1000, ms % 1000, macText(packet.srcMac, from), received, added, total);
}

void ManagerEspNow::broadcastWhitelistRequest()
{
    const uint32_t id = hashCommandId();
    auto data = NetworkCommandBuilder::whitelistRequest(id);
    if (!link.isReady() || data.empty())
    {
        ESPNOW_LOGF("[ESPNOW] whitelist sync: cannot build/send broadcast request\n");
        return;
    }

    const unsigned ms = uptimeMs();
    ESPNOW_LOGF("[ESPNOW %u.%03u] whitelist sync: TX broadcast request, req=%u, channel %u\n",
                ms / 1000, ms % 1000, static_cast<unsigned>(id),
                static_cast<unsigned>(link.channel()));
    if (!link.send(data))
    {
        ESPNOW_LOGF("[ESPNOW] whitelist sync: broadcast request not sent\n");
    }
}

void ManagerEspNow::whitelistSyncTask(void *arg)
{
    auto *self = static_cast<ManagerEspNow *>(arg);
    uint32_t lastRun = uptimeMs();

    while (self->running.load())
    {
        // Wait for the configured interval; re-read it periodically so tests can shorten it.
        while (self->running.load())
        {
            const uint32_t interval = mWhitelistSyncIntervalMs.load();
            if (static_cast<uint32_t>(uptimeMs() - lastRun) >= interval)
            {
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
        if (!self->running.load())
        {
            break;
        }

        // The sync is not run while a channel scan is in progress; retry soon.
        while (self->running.load() &&
               ((self->status.load() == Mode::Scanning) || !self->link.isReady()))
        {
            vTaskDelay(pdMS_TO_TICKS(500));
        }
        if (!self->running.load())
        {
            break;
        }

        size_t peers = 0;
        {
            std::lock_guard<std::mutex> lock(self->whitelistMutex);
            peers = self->whitelist.size();
        }

        /* One broadcast request per round; every whitelisted receiver answers
         * with a broadcast whitelist response. No point-to-point loop. */
        if (peers != 0)
        {
            ESPNOW_LOGF("[ESPNOW] whitelist sync: start round, %zu peer(s), channel %u\n",
                        peers, static_cast<unsigned>(self->link.channel()));
            self->broadcastWhitelistRequest();
        }

        if (self->running.load())
        {
            ESPNOW_LOGF("[ESPNOW] whitelist sync: round complete\n");
        }
        lastRun = uptimeMs();
    }

    self->runningTasks.fetch_sub(1);
    vTaskDelete(nullptr);
}

// --- shared helpers --------------------------------------------------------

uint32_t ManagerEspNow::readRequestId(const ReceivedFrame &packet)
{
    uint32_t id = 0;
    std::memcpy(&id, packet.data + 1, sizeof(id));
    return id;
}

void ManagerEspNow::sendDiscoveryRequest(ManagerEspNow *self)
{
    if (!self)
    {
        return;
    }
    auto id = self->hashCommandId();
    auto data = NetworkCommandBuilder::request(NetworkCommand::DiscoveryRequest, id);
    if (self->link.isReady() && !data.empty())
    {
        const unsigned ms = uptimeMs();
        ESPNOW_LOGF("[ESPNOW %u.%03u] TX  scan: looking for peers, req=%u, channel %u\n",
                    ms / 1000, ms % 1000, static_cast<unsigned>(id),
                    static_cast<unsigned>(self->link.channel()));
        self->addPendingId(id);
        if (!self->link.send(data))
        {
            self->removePendingId(id);
            ESPNOW_LOGF("[ESPNOW] scan request not sent\n");
        }
    }
}

bool ManagerEspNow::isOwnPacket(const ReceivedFrame &packet) const
{
    return std::memcmp(packet.srcMac, ownMac, sizeof(ownMac)) == 0;
}

bool ManagerEspNow::isPendingId(uint32_t id) const
{
    bool found = false;

    taskENTER_CRITICAL(&mux);
    for (uint32_t sentId : requestId)
    {
        if (sentId == id)
        {
            found = true;
            break;
        }
    }
    taskEXIT_CRITICAL(&mux);

    return found;
}

bool ManagerEspNow::isWhitelist(const uint8_t mac[6]) const
{
    const uint64_t id = get_mac_ESP(mac);
    std::lock_guard<std::mutex> lock(whitelistMutex);
    return whitelist.find(id) != whitelist.end();
}

bool ManagerEspNow::isWhitelistEmpty() const
{
    std::lock_guard<std::mutex> lock(whitelistMutex);
    return whitelist.empty();
}

bool ManagerEspNow::isWhitelistFull() const
{
    std::lock_guard<std::mutex> lock(whitelistMutex);
    return whitelist.size() >= espnowAPI::max_whitelist;
}

bool ManagerEspNow::whitelistNeedsSave() const
{
    return whitelistDirty.load();
}

void ManagerEspNow::trimPending()
{
    taskENTER_CRITICAL(&mux);
    while (requestId.size() > mPendingMax)
    {
        requestId.pop_front();
    }
    taskEXIT_CRITICAL(&mux);
}

void ManagerEspNow::addPendingId(uint32_t id)
{
    taskENTER_CRITICAL(&mux);
    requestId.push_back(id);
    taskEXIT_CRITICAL(&mux);
}

void ManagerEspNow::removePendingId(uint32_t id)
{
    taskENTER_CRITICAL(&mux);
    for (auto it = requestId.begin(); it != requestId.end(); ++it)
    {
        if (*it == id)
        {
            requestId.erase(it);
            break;
        }
    }
    taskEXIT_CRITICAL(&mux);
}

bool ManagerEspNow::waitWhileRunning(uint32_t ms)
{
    const uint32_t until = uptimeMs() + ms;
    while (running.load() && (static_cast<int32_t>(until - uptimeMs()) > 0))
    {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    return running.load();
}

EspNowInitResult ManagerEspNow::registerESP(int sec)
{
    if (isWhitelistFull()) // Whitelist limit reached — do not register new devices
    {
        ESPNOW_LOGF("[ESPNOW] registerESP: whitelist full (%u MAC), registration unavailable\n",
                    static_cast<unsigned>(espnowAPI::max_whitelist));
        return EspNowInitResult::WhitelistSizeError;
    }

    if ((sec > 1) && (sec <= mMaxRegisterSec))
    {
        interval_register.store(sec * 1000);
    }

    {
        std::lock_guard<std::mutex> lock(stateMutex);
        if (status.load() == Mode::Registering)
        {
            restartTask.store(true);
            return EspNowInitResult::Ok;
        }
        if (status.load() == Mode::Scanning)
        {
            ESPNOW_LOGF("[ESPNOW] registerESP: channel scan in progress, registration unavailable\n");
            return EspNowInitResult::InitError;
        }
    }

    runningTasks.fetch_add(1);
    BaseType_t result = xTaskCreatePinnedToCore( // Create the task
        registerTask,                            // Task function
        "RegisterTask",                          // Task name
        espnowAPI::registerTaskStack,            // Stack size
        this,                                    // Pass the object
        1,                                       // Priority
        nullptr,                                 // No handle: the task exits by itself
        runCore                                  // Current core
    );

    if (result != pdPASS) // Check task creation
    {
        runningTasks.fetch_sub(1);
        ESPNOW_LOGF("[ESPNOW] Failed to create register task!\n"); // Log the error
        return EspNowInitResult::EspNowInitFailed;                 // Return the error
    }

    {
        std::lock_guard<std::mutex> lock(stateMutex);
        status.store(Mode::Registering);
    }
    return EspNowInitResult::Ok;
}

void ManagerEspNow::clear_whitelist()
{
    {
        std::lock_guard<std::mutex> lock(whitelistMutex);
        whitelist.clear();
        whitelistDirty = true;
    }

    saveWhitelist();

    /* Nobody to look for: ManagerChannelScan stops considering a scan needed. */
    registrator.setPeersPresent(false);
    registrator.clear();

    ESPNOW_LOGF("[ESPNOW] whitelist cleared\n");
}

uint64_t ManagerEspNow::get_mac_ESP() const
{
    uint64_t mac = 0;
    esp_efuse_mac_get_default(reinterpret_cast<uint8_t *>(&mac));
    return mac;
}

uint64_t ManagerEspNow::get_mac_ESP(const uint8_t srcMac[6]) const
{
    uint64_t mac = 0;
    std::memcpy(&mac, srcMac, 6);
    return mac;
}

uint32_t ManagerEspNow::hashCommandId() const
{
    uint32_t hash = 2166136261u; // FNV-1a: initial value

    for (uint8_t byte : ownMac) // Mix in the device MAC
    {
        hash = (hash ^ byte) * 16777619u;
    }

    const uint32_t random = esp_random(); // Random value from the hardware RNG
    hash = (hash ^ random) * 16777619u;   // Mix in the random value

    // Final mixing: adjacent values must not produce similar hashes
    hash ^= hash >> 16;
    hash *= 0x7feb352dU;
    hash ^= hash >> 15;
    hash *= 0x846ca68bU;
    hash ^= hash >> 16;

    return hash;
}

bool ManagerEspNow::loadWhitelist()
{
    std::vector<uint64_t> macs;

    if (!esp_spiffs_mounted(mWlSpiffsPartition))
    {
        ESPNOW_LOGF("[ESPNOW] whitelist: SPIFFS partition \"%s\" is not mounted; starting empty (RAM only)\n",
                    mWlSpiffsPartition);
        std::lock_guard<std::mutex> lock(whitelistMutex);
        whitelist.clear();
        whitelistDirty = false;
        return true;
    }

    FILE *file = std::fopen(mWlPath, "rb");
    if (file == nullptr)
    {
        ESPNOW_LOGF("[ESPNOW] whitelist: file %s not found; starting empty\n", mWlPath);
        std::lock_guard<std::mutex> lock(whitelistMutex);
        whitelist.clear();
        whitelistDirty = false;
        return true;
    }

    uint8_t magic[4]{};
    uint8_t version = 0;
    uint16_t count = 0;
    const bool headerOk =
        (std::fread(magic, 1, sizeof(magic), file) == sizeof(magic)) &&
        (std::memcmp(magic, mWlMagic, sizeof(magic)) == 0) &&
        (std::fread(&version, 1, sizeof(version), file) == sizeof(version)) &&
        (version == mWlVersion) &&
        (std::fread(&count, 1, sizeof(count), file) == sizeof(count));

    if (headerOk && (count <= espnowAPI::max_whitelist))
    {
        macs.reserve(count);
        for (uint16_t i = 0; i < count; ++i)
        {
            uint8_t bytes[6]{};
            if (std::fread(bytes, 1, sizeof(bytes), file) != sizeof(bytes))
            {
                macs.clear();
                break;
            }
            uint64_t mac = 0;
            std::memcpy(&mac, bytes, sizeof(bytes));
            macs.push_back(mac);
        }
    }
    std::fclose(file);

    if (!headerOk || (macs.size() != count))
    {
        ESPNOW_LOGF("[ESPNOW] whitelist: file %s is corrupt or incomplete; starting empty\n", mWlPath);
        macs.clear();
    }

    {
        std::lock_guard<std::mutex> lock(whitelistMutex);
        whitelist.clear();
        for (uint64_t mac : macs)
        {
            whitelist.insert(mac);
        }
        whitelistDirty = false;
    }

    ESPNOW_LOGF("[ESPNOW] whitelist loaded from SPIFFS: %zu addresses\n", macs.size());
    return true;
}

bool ManagerEspNow::saveWhitelist()
{
    if (!esp_spiffs_mounted(mWlSpiffsPartition))
    {
        ESPNOW_LOGF("[ESPNOW] whitelist: SPIFFS partition \"%s\" is not mounted; not saving (RAM only)\n",
                    mWlSpiffsPartition);
        whitelistDirty.store(false);
        return false;
    }

    /* Snapshot under the mutex; the file is written without holding the lock. */
    std::vector<uint64_t> macs;
    {
        std::lock_guard<std::mutex> lock(whitelistMutex);
        macs.assign(whitelist.begin(), whitelist.end());
    }

    FILE *file = std::fopen(mWlPath, "wb");
    if (file == nullptr)
    {
        ESPNOW_LOGF("[ESPNOW] whitelist: cannot open %s for writing\n", mWlPath);
        whitelistDirty.store(true);
        whitelistRetryAtMs.store(uptimeMs() + 10000);
        return false;
    }

    const uint16_t count = static_cast<uint16_t>(macs.size());
    bool ok = (std::fwrite(mWlMagic, 1, sizeof(mWlMagic), file) == sizeof(mWlMagic)) &&
              (std::fwrite(&mWlVersion, 1, sizeof(mWlVersion), file) == sizeof(mWlVersion)) &&
              (std::fwrite(&count, 1, sizeof(count), file) == sizeof(count));

    for (uint64_t mac : macs)
    {
        uint8_t bytes[6]{};
        std::memcpy(bytes, &mac, sizeof(bytes));
        if (std::fwrite(bytes, 1, sizeof(bytes), file) != sizeof(bytes))
        {
            ok = false;
            break;
        }
    }
    if (std::fclose(file) != 0)
    {
        ok = false;
    }

    if (!ok)
    {
        ESPNOW_LOGF("[ESPNOW] whitelist: failed to write %s\n", mWlPath);
        whitelistDirty.store(true);
        whitelistRetryAtMs.store(uptimeMs() + 10000);
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(whitelistMutex);
        /* If the list changed while writing, leave it dirty so begin() retries. */
        whitelistDirty.store(whitelist.size() != macs.size());
    }

    ESPNOW_LOGF("[ESPNOW] whitelist saved to SPIFFS: %zu addresses\n", macs.size());
    return true;
}

ManagerEspNow::~ManagerEspNow()
{
    if (mActive == this)
    {
        mActive = nullptr;
    }

    /* Tasks poll `running` and exit on their own; wait until all of them are done
     * before touching the members they use. */
    running.store(false);
    while (runningTasks.load() > 0)
    {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    /* Unsaved whitelist changes — last attempt to write them. */
    if (whitelistNeedsSave())
    {
        saveWhitelist();
    }
}
