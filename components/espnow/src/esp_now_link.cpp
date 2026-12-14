#include "esp_now_link.h"
#include "espnow_log.h"

#include <cctype>
#include <cstdio>
#include <cstring>

#include "esp_event.h"
#include "esp_netif.h"
#include "esp_now.h"
#include "esp_wifi.h"
#include "nvs_flash.h"

#include "freertos/task.h"

namespace
{
    // Broadcast address [ESPNOW]: the frame is sent to everyone over the air.
    constexpr uint8_t mBroadcastMac[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
} // namespace
std::atomic<EspNowLink *> EspNowLink::instance{nullptr};
std::atomic<int> EspNowLink::mActiveCallbacks{0};
std::atomic<bool> EspNowLink::mClosing{false};
char EspNowLink::mCountry[3] = {0, 0, 0};

EspNowLink::~EspNowLink()
{
    cleanup();
}

void EspNowLink::cleanup()
{
    /* No new callback may start using this object once mClosing is set. */
    mClosing.store(true);
    instance.store(nullptr);
    ready.store(false);

    if (handlerRegistered)
    {
        esp_event_handler_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, &EspNowLink::onWifiEvent);
        handlerRegistered = false;
    }
    if (espNowInited)
    {
        esp_now_deinit();
        espNowInited = false;
    }
    mUnicastPeers.clear();
    if (wifiStarted)
    {
        esp_wifi_stop();
        wifiStarted = false;
    }
    if (wifiInited)
    {
        esp_wifi_deinit();
        wifiInited = false;
    }

    /* Wait for callbacks that are already running; new ones return immediately. */
    while (mActiveCallbacks.load() > 0)
    {
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

void EspNowLink::setCountry(const char *code)
{
    mCountry[0] = 0;
    mCountry[1] = 0;
    mCountry[2] = 0;

    if ((code == nullptr) || (std::strlen(code) != 2))
    {
        return;
    }
    mCountry[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(code[0])));
    mCountry[1] = static_cast<char>(std::toupper(static_cast<unsigned char>(code[1])));
}
EspNowInitResult EspNowLink::init() // Initialize ESP-NOW
{
    if (ready.load()) // Check whether initialization has already been done
    {
        return EspNowInitResult::Ok; // Return success
    }

    mClosing.store(false);

    ESPNOW_LOGF("[LINK] init: nvs\n");
    esp_err_t err = nvs_flash_init(); // Initialize NVS

    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) // Check whether NVS needs to be erased
    {
        if (nvs_flash_erase() != ESP_OK || nvs_flash_init() != ESP_OK) // Erase and reinitialize NVS
        {
            ESPNOW_LOGF("[ESPNOW] NVS init failed\n"); // Log the error
            return EspNowInitResult::WifiNvsFailed;     // Return the NVS error
        }
    }
    else if (err != ESP_OK) // Check other NVS errors
    {
        ESPNOW_LOGF("[ESPNOW] NVS: %s\n", esp_err_to_name(err)); // Log the error cause
        return EspNowInitResult::WifiNvsFailed;                   // Return the NVS error
    }

    ESPNOW_LOGF("[LINK] init: netif\n");
    err = esp_netif_init(); // Initialize the network interface

    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) // Check the initialization result
    {
        ESPNOW_LOGF("[ESPNOW] esp_netif_init: %s\n", esp_err_to_name(err)); // Log the error
        return EspNowInitResult::WifiNetifFailed;                           // Return the network interface error
    }

    ESPNOW_LOGF("[LINK] init: event loop\n");
    err = esp_event_loop_create_default(); // Create the system event loop

    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) // Check the event loop creation result
    {
        ESPNOW_LOGF("[ESPNOW] event loop: %s\n", esp_err_to_name(err)); // Log the error
        return EspNowInitResult::WifiNetifFailed;                       // Return the network interface error
    }

    ESPNOW_LOGF("[LINK] init: wifi sta netif\n");
    /* The default STA netif may already exist (for example, after a previous
     * espnowAPI::init()/shutdown cycle); creating a second one fails with a
     * duplicate key, so reuse the existing interface when present. */
    esp_netif_t *staNetif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (staNetif == nullptr)
    {
        staNetif = esp_netif_create_default_wifi_sta(); // Create the Wi-Fi STA interface
    }

    if (staNetif == nullptr)
    {
        ESPNOW_LOGF("[ESPNOW] esp_netif_create_default_wifi_sta: null\n");
        return EspNowInitResult::WifiNetifFailed;
    }

    ESPNOW_LOGF("[LINK] init: wifi init\n");
    wifi_init_config_t wifiCfg = WIFI_INIT_CONFIG_DEFAULT(); // Get the default Wi-Fi configuration
    err = esp_wifi_init(&wifiCfg);                           // Initialize Wi-Fi

    if (err != ESP_OK) // Check the Wi-Fi initialization result
    {
        ESPNOW_LOGF("[ESPNOW] esp_wifi_init: %s\n", esp_err_to_name(err)); // Log the error
        return EspNowInitResult::WifiInitFailed;                           // Return the Wi-Fi error
    }
    wifiInited = true;

    if (mCountry[0] != 0)
    {
        ESPNOW_LOGF("[LINK] init: country %s\n", mCountry);
        err = esp_wifi_set_country_code(mCountry, true);
        if (err != ESP_OK)
        {
            ESPNOW_LOGF("[ESPNOW] esp_wifi_set_country_code(%s): %s\n", mCountry, esp_err_to_name(err));
            cleanup();
            return EspNowInitResult::WifiInitFailed;
        }
    }

    ESPNOW_LOGF("[LINK] init: wifi storage\n");
    err = esp_wifi_set_storage(WIFI_STORAGE_RAM); // Keep Wi-Fi settings in RAM only

    if (err != ESP_OK)
    {
        ESPNOW_LOGF("[ESPNOW] esp_wifi_set_storage: %s\n", esp_err_to_name(err));
        cleanup();
        return EspNowInitResult::WifiInitFailed;
    }

    ESPNOW_LOGF("[LINK] init: wifi mode\n");
    err = esp_wifi_set_mode(WIFI_MODE_STA); // Set station mode

    if (err != ESP_OK) // Check the mode setting result
    {
        ESPNOW_LOGF("[ESPNOW] esp_wifi_set_mode: %s\n", esp_err_to_name(err)); // Log the error
        cleanup();
        return EspNowInitResult::WifiInitFailed; // Return the Wi-Fi error
    }

    ESPNOW_LOGF("[LINK] init: wifi start\n");
    err = esp_wifi_start(); // Start Wi-Fi

    if (err != ESP_OK) // Check the start result
    {
        ESPNOW_LOGF("[ESPNOW] esp_wifi_start: %s\n", esp_err_to_name(err)); // Log the error
        cleanup();
        return EspNowInitResult::WifiStartFailed; // Return the start error
    }
    wifiStarted = true;

    ESPNOW_LOGF("[LINK] init: wifi channel\n");
    err = esp_wifi_set_channel(mDefaultChannel, WIFI_SECOND_CHAN_NONE); // Set the ESP-NOW channel
    if (err != ESP_OK) // Check the channel setting result
    {
        ESPNOW_LOGF("[ESPNOW] esp_wifi_set_channel(%u): %s\n", static_cast<unsigned>(mDefaultChannel), esp_err_to_name(err)); // Log the error
        cleanup();
        return EspNowInitResult::WifiChannelFailed; // Return the channel error
    }

    // Track connection to the access point: the channel source depends on it.
    ESPNOW_LOGF("[LINK] init: wifi event handler\n");
    err = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &EspNowLink::onWifiEvent, this);

    if (err != ESP_OK)
    {
        ESPNOW_LOGF("[ESPNOW] esp_event_handler_register: %s\n", esp_err_to_name(err));
        cleanup();
        return EspNowInitResult::WifiNetifFailed;
    }
    handlerRegistered = true;

    ESPNOW_LOGF("[LINK] init: esp_now_init\n");
    err = esp_now_init(); // Initialize ESP-NOW

    if (err != ESP_OK) // Check the ESP-NOW initialization result
    {
        ESPNOW_LOGF("[ESPNOW] esp_now_init: %s\n", esp_err_to_name(err)); // Log the error
        cleanup();
        return EspNowInitResult::EspNowInitFailed; // Return the ESP-NOW error
    }
    espNowInited = true;

    esp_now_peer_info_t peer{};                    // Create the broadcast peer description
    std::memcpy(peer.peer_addr, mBroadcastMac, 6); // Copy the broadcast MAC address
    peer.channel = 0;                              // 0 — current interface channel (needed for channel changes)
    peer.ifidx = WIFI_IF_STA;                      // Use the Wi-Fi STA interface
    peer.encrypt = false;                          // Disable encryption for broadcast packets

    ESPNOW_LOGF("[LINK] init: add broadcast peer\n");
    err = esp_now_add_peer(&peer); // Add the broadcast peer

    if (err != ESP_OK && err != ESP_ERR_ESPNOW_EXIST) // Check the registration result
    {
        ESPNOW_LOGF("[ESPNOW] add broadcast peer: %s (%d)\n", esp_err_to_name(err), err); // Log the error
        cleanup();
        return EspNowInitResult::EspNowInitFailed; // Return the ESP-NOW error
    }

    ESPNOW_LOGF("[LINK] init: register recv cb\n");
    instance.store(this);                                   // Save the pointer to the current object
    err = esp_now_register_recv_cb(&EspNowLink::onReceive); // Register the receive callback

    if (err != ESP_OK) // Check the callback registration result
    {
        ESPNOW_LOGF("[ESPNOW] register callback: %s\n", esp_err_to_name(err)); // Log the error
        cleanup();
        return EspNowInitResult::EspNowInitFailed; // Return the ESP-NOW error
    }

    ready.store(true); // Mark ESP-NOW as ready

    ESPNOW_LOGF("[ESPNOW] ready, channel %u\n", static_cast<unsigned>(mDefaultChannel)); // Log success

    return EspNowInitResult::Ok; // Return success
}
bool EspNowLink::isReady() const
{
    return ready;
}

uint8_t EspNowLink::channel() const
{
    if (!ready)
    {
        return mDefaultChannel; // Link is not up yet
    }

    uint8_t primary = 0;                               // Primary channel
    wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE; // Second channel not needed

    if (esp_wifi_get_channel(&primary, &second) != ESP_OK)
    {
        return mDefaultChannel; // Driver did not respond — return our own
    }

    return primary; // Current channel: our own or the one assigned by the access point
}

uint8_t EspNowLink::channelDefault() const
{
    return mDefaultChannel;
}

void EspNowLink::onWifiEvent(void *arg, esp_event_base_t, int32_t eventId, void *)
{
    auto *self = static_cast<EspNowLink *>(arg);

    if (self == nullptr || mClosing.load())
    {
        return;
    }

    ++mActiveCallbacks;
    if (mClosing.load())
    {
        --mActiveCallbacks;
        return;
    }

    if (eventId == WIFI_EVENT_STA_CONNECTED)
    {
        self->staConnected.store(true); // The access point now defines the channel
    }
    else if (eventId == WIFI_EVENT_STA_DISCONNECTED)
    {
        self->staConnected.store(false); // Disconnected — our own channel again
    }

    --mActiveCallbacks;
}

bool EspNowLink::isStaConnected() const
{
    /* The driver query is authoritative: the WIFI_EVENT flag may lag right after
     * association, which would let ManagerChannelScan allow a scan while connected. */
    if (ready)
    {
        wifi_ap_record_t ap{};
        return esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
    }
    return staConnected;
}

ChannelSource EspNowLink::channelSource() const
{
    return isStaConnected() ? ChannelSource::AccessPoint : ChannelSource::Default;
}
bool EspNowLink::setChannel(uint8_t channel)
{
    if (!ready)
    {
        return false;
    }

    if (channel < 1 || channel > 13) // 2.4 GHz band
    {
        ESPNOW_LOGF("[ESPNOW] invalid channel %u\n", static_cast<unsigned>(channel));
        return false;
    }

    uint8_t current = 0;                               // Current channel
    wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE; // Second channel not needed

    if (esp_wifi_get_channel(&current, &second) == ESP_OK && current == channel)
    {
        return true; // Already on this channel — nothing to switch
    }

    if (isStaConnected()) // While connected to an AP, the router defines the channel
    {
        ESPNOW_LOGF("[ESPNOW] channel is set by the AP, call disconnectFromAp() first\n");
        return false;
    }

    const esp_err_t err = esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);

    if (err != ESP_OK)
    {
        ESPNOW_LOGF("[ESPNOW] set_channel(%u): %s\n", static_cast<unsigned>(channel), esp_err_to_name(err));
        return false;
    }

    return true;
}

bool EspNowLink::disconnectFromAp()
{
    if (!ready)
    {
        return false;
    }

    if (!isStaConnected())
    {
        return true; // Already disconnected
    }

    const esp_err_t err = esp_wifi_disconnect();

    if (err != ESP_OK && err != ESP_ERR_WIFI_NOT_CONNECT)
    {
        ESPNOW_LOGF("[ESPNOW] esp_wifi_disconnect: %s\n", esp_err_to_name(err));
        return false;
    }

    // Wait for the driver to release the AP, otherwise set_channel will not apply.
    for (int i = 0; i < 200 && isStaConnected(); ++i) // ~2 seconds
    {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    return !isStaConnected();
}

bool EspNowLink::send(const std::vector<uint8_t> &data)
{
    return sendTo(mBroadcastMac, data);
}

bool EspNowLink::sendTo(const uint8_t *mac, const std::vector<uint8_t> &data) // Send a packet
{
    if (!ready || mac == nullptr || data.empty() || data.size() > mMaxPayload) // Check the parameters
    {
        return false; // Exit on error
    }

    std::lock_guard<std::mutex> lock(sendMutex);

    /* ESP-NOW requires every unicast destination to be registered as a peer;
     * only the broadcast peer is added at init. Register on demand in a FIFO
     * buffer of the last 5 destinations (the oldest is removed when it is full). */
    if ((std::memcmp(mac, mBroadcastMac, 6) != 0) && !ensureUnicastPeer(mac))
    {
        return false;
    }

    esp_err_t err = esp_now_send(mac, data.data(), data.size()); // Send the packet

    if (err != ESP_OK) // Check the result
    {
        ESPNOW_LOGF("[ESPNOW] Send error: %s (%d)\n", esp_err_to_name(err), err); // Log the cause
        return false;                                                              // Report the error
    }

    return true; // Packet accepted by the driver for transmission
}

bool EspNowLink::ensureUnicastPeer(const uint8_t *mac)
{
    for (const auto &cached : mUnicastPeers)
    {
        if (std::memcmp(cached.data(), mac, 6) == 0)
        {
            return true;
        }
    }

    char peerText[18]{};
    std::snprintf(peerText, sizeof(peerText), "%02X:%02X:%02X:%02X:%02X:%02X",
                  mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    esp_now_peer_info_t peer{};
    std::memcpy(peer.peer_addr, mac, 6);
    peer.channel = 0;
    peer.ifidx = WIFI_IF_STA;
    peer.encrypt = false;

    while (mUnicastPeers.size() >= mMaxUnicastPeers)
    {
        const esp_err_t delErr = esp_now_del_peer(mUnicastPeers.front().data());
        if ((delErr != ESP_OK) && (delErr != ESP_ERR_ESPNOW_NOT_FOUND))
        {
            ESPNOW_LOGF("[ESPNOW] del cached peer: %s\n", esp_err_to_name(delErr));
        }
        mUnicastPeers.pop_front();
    }

    esp_err_t addErr = esp_now_add_peer(&peer);
    if ((addErr == ESP_ERR_ESPNOW_FULL) && !mUnicastPeers.empty())
    {
        // The table may contain peers added outside this cache; free one slot and retry.
        esp_now_del_peer(mUnicastPeers.front().data());
        mUnicastPeers.pop_front();
        addErr = esp_now_add_peer(&peer);
    }

    if ((addErr != ESP_OK) && (addErr != ESP_ERR_ESPNOW_EXIST))
    {
        ESPNOW_LOGF("[ESPNOW] add peer %s: %s (%d)\n",
                    peerText, esp_err_to_name(addErr), addErr);
        return false;
    }

    std::array<uint8_t, 6> entry{};
    std::memcpy(entry.data(), mac, 6);
    mUnicastPeers.push_back(entry);
    return true;
}

bool EspNowLink::addUnicastPeer(const uint8_t *mac)
{
    if (!ready || (mac == nullptr) || mClosing.load() ||
        (std::memcmp(mac, mBroadcastMac, 6) == 0))
    {
        return false;
    }

    std::lock_guard<std::mutex> lock(sendMutex);
    return ensureUnicastPeer(mac);
}

bool EspNowLink::removeUnicastPeer(const uint8_t *mac)
{
    if ((mac == nullptr) || (std::memcmp(mac, mBroadcastMac, 6) == 0))
    {
        return false;
    }

    std::lock_guard<std::mutex> lock(sendMutex);

    /* Remove only when the buffer is already full (5 peers). */
    if (mUnicastPeers.size() < mMaxUnicastPeers)
    {
        return false;
    }

    for (auto it = mUnicastPeers.begin(); it != mUnicastPeers.end(); ++it)
    {
        if (std::memcmp(it->data(), mac, 6) == 0)
        {
            mUnicastPeers.erase(it);
            const esp_err_t err = esp_now_del_peer(mac);
            if ((err != ESP_OK) && (err != ESP_ERR_ESPNOW_NOT_FOUND))
            {
                char peerText[18]{};
                std::snprintf(peerText, sizeof(peerText), "%02X:%02X:%02X:%02X:%02X:%02X",
                              mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
                ESPNOW_LOGF("[ESPNOW] del peer %s: %s (%d)\n", peerText, esp_err_to_name(err), err);
            }
            return true;
        }
    }
    return false;
}

void EspNowLink::onReceive(const esp_now_recv_info_t *info, const uint8_t *data, int dataLen) // Receive an ESP-NOW packet
{
    EspNowLink *self = instance.load();
    if (self == nullptr || mClosing.load()) // Check the pointers / shutdown state
    {
        return; // Exit on error
    }

    ++mActiveCallbacks;
    if (mClosing.load()) // Shutdown started while entering the callback
    {
        --mActiveCallbacks;
        return;
    }

    if (info != nullptr && data != nullptr &&
        info->src_addr != nullptr && info->des_addr != nullptr &&
        dataLen > 0 && dataLen <= static_cast<int>(mMaxPayload))
    {
        taskENTER_CRITICAL(&self->mux); // Lock access to the queue

        if (self->count < mQueueSize) // Check for a free slot
        {
            ReceivedFrame &slot = self->queue[self->head]; // Pick the free slot

            std::memcpy(slot.srcMac, info->src_addr, 6); // Copy the sender MAC
            std::memcpy(slot.dstMac, info->des_addr, 6); // Copy the receiver MAC

            slot.len = static_cast<uint8_t>(dataLen);                   // Store the packet size
            std::memcpy(slot.data, data, static_cast<size_t>(dataLen)); // Copy the data

            self->head = static_cast<uint8_t>((self->head + 1) % mQueueSize); // Advance the write position
            ++self->count;                                                    // Increment the packet count
        }

        taskEXIT_CRITICAL(&self->mux); // Release the lock
    }

    --mActiveCallbacks;
}

std::vector<ReceivedFrame> EspNowLink::read()
{
    std::vector<ReceivedFrame> frames;

    for (;;)
    {
        ReceivedFrame slot{};

        taskENTER_CRITICAL(&mux);
        if (count == 0)
        {
            taskEXIT_CRITICAL(&mux);
            break;
        }
        slot = queue[tail];
        tail = static_cast<uint8_t>((tail + 1) % mQueueSize);
        --count;
        taskEXIT_CRITICAL(&mux);

        frames.push_back(slot);
    }

    return frames;
}
