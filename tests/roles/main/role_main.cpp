#include "espnow_api.h"
#include "../../test_access.h"
#include "../../whitelist_fixture.h"

#include "esp_err.h"
#include "esp_event.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "nvs_flash.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <cstdarg>
#include <atomic>
#include <cstdio>
#include <cstring>

/*
 * Channel-tracking scenario on four boards.
 *
 * Roles (fixed by MAC):
 *   PLAIN1 COM11 d8:85:ac:cb:22:04  S3, no router connection, ESP-NOW node A
 *   PLAIN1 COM8  d8:85:ac:cb:24:00  S3, second PLAIN1 board (same role), node A
 *   STA1   COM12 d8:85:ac:ca:10:04  S3, connected to router "Asterix", node B
 *   PLAIN2 COM13 d8:85:ac:cb:91:44  S3, no router connection, ESP-NOW node C
 *   STA2   COM3  4c:c3:82:c3:21:00  classic ESP32 WROOM, connected to router, node D
 *
 * Behavior:
 *   - all four nodes register for 30 s every 2 minutes (from 25 s since boot);
 *   - the two STA boards connect to router "Asterix"/"09090909", automatically
 *     reconnect when the router link is lost (e.g. the router changes channel)
 *     and log every router channel change;
 *   - the two PLAIN boards cannot follow the router directly: they periodically
 *     scan channels (12 s period, "scan needed" after 3 × 4 s) and learn the
 *     router channel from whitelisted STA peers' discovery responses (channel
 *     source = AccessPoint), then switch to that channel;
 *   - whitelist sync (15 s test period) and 30 s registration cycles run as before.
 *
 * Country "BY" and the short scan interval are configured through the public API.
 */

namespace
{
    constexpr const char *mRouterSsid = "Asterix";
    constexpr const char *mRouterPass = "09090909";
    constexpr const char *mCountry = "BY";
    constexpr uint32_t mScanIntervalMs = 4000;      // discovery every 4 s; scan-needed = 12 s
    constexpr uint32_t mSyncIntervalSec = 15;
    // Test registration: one 75 s window per 5-minute slot, at a random offset
    // inside the slot (0..225 s so the window fits before the next slot).
    constexpr int mRegisterSec = 75;
    constexpr uint32_t mRegisterWindowMs = 75000;
    constexpr uint32_t mRegisterSlotMs = 300000;
    constexpr uint32_t mRegisterMaxOffsetMs = mRegisterSlotMs - mRegisterWindowMs;
    // Full whitelist clear: once per hour (the initial clear at boot stays).
    constexpr uint32_t mWhitelistClearMs = 3600000;
    constexpr uint32_t mFirstClearMs = mWhitelistClearMs;

    const char *gRole = "?";
    bool gStaRole = false;
    std::atomic<bool> gRouterConnected{false};

    uint32_t nowMs()
    {
        return static_cast<uint32_t>(xTaskGetTickCount() * portTICK_PERIOD_MS);
    }

    uint32_t randomRegistrationOffset()
    {
        return esp_random() % (mRegisterMaxOffsetMs + 1u);
    }

    void logLine(const char *fmt, ...)
    {
        va_list args;
        va_start(args, fmt);
        const uint32_t ms = nowMs();
        std::printf("[%s %u.%03u] ", gRole, static_cast<unsigned>(ms / 1000),
                    static_cast<unsigned>(ms % 1000));
        std::vprintf(fmt, args);
        std::printf("\n");
        std::fflush(stdout);
        va_end(args);
    }

    const char *stateName(espnowAPI::EspNowState state)
    {
        switch (state)
        {
        case espnowAPI::EspNowState::Normal:
            return "Normal";
        case espnowAPI::EspNowState::Registering:
            return "Registering";
        case espnowAPI::EspNowState::Scanning:
            return "Scanning";
        default:
            return "Unknown";
        }
    }

    const char *detectRole()
    {
        static const uint8_t plain1Mac[6] = {0xD8, 0x85, 0xAC, 0xCB, 0x22, 0x04};
        static const uint8_t plain1bMac[6] = {0xD8, 0x85, 0xAC, 0xCB, 0x24, 0x00};
        static const uint8_t sta1Mac[6] = {0xD8, 0x85, 0xAC, 0xCA, 0x10, 0x04};
        static const uint8_t plain2Mac[6] = {0xD8, 0x85, 0xAC, 0xCB, 0x91, 0x44};
        static const uint8_t sta2Mac[6] = {0x4C, 0xC3, 0x82, 0xC3, 0x21, 0x00};

        uint8_t mac[6]{};
        esp_read_mac(mac, ESP_MAC_WIFI_STA);
        std::printf("[ROLE] MAC %02X:%02X:%02X:%02X:%02X:%02X\n",
                    mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

        if ((std::memcmp(mac, plain1Mac, sizeof(mac)) == 0) ||
            (std::memcmp(mac, plain1bMac, sizeof(mac)) == 0))
        {
            return "PLAIN1";
        }
        if (std::memcmp(mac, sta1Mac, sizeof(mac)) == 0)
        {
            return "STA1";
        }
        if (std::memcmp(mac, plain2Mac, sizeof(mac)) == 0)
        {
            return "PLAIN2";
        }
        if (std::memcmp(mac, sta2Mac, sizeof(mac)) == 0)
        {
            return "STA2";
        }
        return "PLAIN1";
    }

    void ensureInfra()
    {
        nvs_flash_init();
        esp_netif_init();
        esp_event_loop_create_default();
    }

    uint8_t currentChannel()
    {
        uint8_t primary = 0;
        wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE;
        if (esp_wifi_get_channel(&primary, &second) != ESP_OK)
        {
            return 0;
        }
        return primary;
    }

    bool staConnected()
    {
        return gRouterConnected.load();
    }

    void onWifiEvent(void *, esp_event_base_t, int32_t eventId, void *)
    {
        if (eventId == WIFI_EVENT_STA_CONNECTED)
        {
            gRouterConnected.store(true);
        }
        else if (eventId == WIFI_EVENT_STA_DISCONNECTED)
        {
            gRouterConnected.store(false);
        }
    }

    bool connectRouter(uint32_t timeoutMs)
    {
        wifi_config_t staCfg{};
        std::strncpy(reinterpret_cast<char *>(staCfg.sta.ssid), mRouterSsid, sizeof(staCfg.sta.ssid) - 1);
        std::strncpy(reinterpret_cast<char *>(staCfg.sta.password), mRouterPass, sizeof(staCfg.sta.password) - 1);
        esp_wifi_set_config(WIFI_IF_STA, &staCfg);

        const uint32_t end = nowMs() + timeoutMs;
        do
        {
            if (staConnected())
            {
                return true;
            }
            esp_wifi_connect();
            vTaskDelay(pdMS_TO_TICKS(500));
        } while (static_cast<int32_t>(end - nowMs()) > 0);

        return staConnected();
    }

    // ---- STA role (connected to the router; follows router channel changes) --
    void runSta()
    {
        ensureInfra();
        esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &onWifiEvent, nullptr);

        const EspNowInitResult initResult = espnowAPI::init(0);
        logLine("espnowAPI::init: %s", espNowInitResultText(initResult));
        if (initResult != EspNowInitResult::Ok)
        {
            for (;;)
            {
                vTaskDelay(pdMS_TO_TICKS(1000));
            }
        }
        espnowAPI::clearWhitelist();
        logLine("initial whitelist cleared");

        bool connected = connectRouter(15000);
        logLine("connected to router: %s", connected ? "yes" : "no");
        uint8_t lastRouterChannel = connected ? currentChannel() : 0;
        if (connected)
        {
            logLine("router channel: %u", static_cast<unsigned>(lastRouterChannel));
        }
        bool wasConnected = connected;
        uint32_t nextReconnectAt = 0;

        uint32_t registerSlotBase = nowMs();
        uint32_t nextRegisterAt = registerSlotBase + randomRegistrationOffset();
        uint32_t nextClearAt = mFirstClearMs;
        logLine("register: window %d s once per %u s slot, next in %u s (random), clear every %u min",
                mRegisterSec, static_cast<unsigned>(mRegisterSlotMs / 1000),
                static_cast<unsigned>((nextRegisterAt - nowMs()) / 1000),
                static_cast<unsigned>(mWhitelistClearMs / 60000));
        int previousState = -1;
        uint8_t lastStableChannel = currentChannel();

        for (;;)
        {
            const uint32_t now = nowMs();
            const espnowAPI::EspNowState state = espnowAPI::begin();

            if (static_cast<int>(state) != previousState)
            {
                logLine("state: %s", stateName(state));
                if ((previousState == static_cast<int>(espnowAPI::EspNowState::Scanning)) &&
                    (state == espnowAPI::EspNowState::Normal))
                {
                    lastStableChannel = currentChannel();
                    logLine("scan done: channel=%u", static_cast<unsigned>(lastStableChannel));
                }
                previousState = static_cast<int>(state);
            }

            if (state == espnowAPI::EspNowState::Normal)
            {
                // Track the router link: reconnect automatically when it is lost
                // (router channel change, router reboot, registration disconnect...).
                if (staConnected())
                {
                    if (!wasConnected)
                    {
                        wasConnected = true;
                        logLine("router reconnected: channel=%u", static_cast<unsigned>(currentChannel()));
                    }
                    nextReconnectAt = 0;

                    const uint8_t channel = currentChannel();
                    if (channel != lastRouterChannel)
                    {
                        if (lastRouterChannel != 0)
                        {
                            logLine("router channel changed: %u -> %u",
                                    static_cast<unsigned>(lastRouterChannel),
                                    static_cast<unsigned>(channel));
                        }
                        lastRouterChannel = channel;
                    }
                }
                else
                {
                    if (wasConnected)
                    {
                        wasConnected = false;
                        logLine("router link lost, reconnecting...");
                    }
                    if (now >= nextReconnectAt)
                    {
                        nextReconnectAt = now + 1000;
                        esp_wifi_connect();
                    }
                }

                if (now >= nextClearAt)
                {
                    /* Test mode: clear the whole whitelist once per hour. With
                     * SPIFFS not mounted it stays in RAM only. */
                    espnowAPI::clearWhitelist();
                    logLine("cycle: periodic whitelist cleared");
                    nextClearAt += mWhitelistClearMs;
                }
                if (now >= nextRegisterAt)
                {
                    const EspNowInitResult rr = espnowAPI::registerESP(mRegisterSec);
                    logLine("cycle: register (%d s) -> %s", mRegisterSec, espNowInitResultText(rr));
                    if (rr == EspNowInitResult::Ok)
                    {
                        registerSlotBase += mRegisterSlotMs;
                        const uint32_t offset = randomRegistrationOffset();
                        nextRegisterAt = registerSlotBase + offset;
                        logLine("cycle: next registration offset %u s in 5-min slot, in %u s",
                                static_cast<unsigned>(offset / 1000),
                                static_cast<unsigned>((nextRegisterAt - now) / 1000));
                    }
                    else
                    {
                        nextRegisterAt = now + 5000;
                        logLine("cycle: registration retry in 5 s");
                    }
                }
            }

            vTaskDelay(pdMS_TO_TICKS(50));
        }
    }

    // ---- PLAIN role (no router; follows the channel by periodic scanning) ----
    void runPlain()
    {
        ensureInfra();

        const EspNowInitResult initResult = espnowAPI::init(0);
        logLine("espnowAPI::init: %s", espNowInitResultText(initResult));
        if (initResult != EspNowInitResult::Ok)
        {
            for (;;)
            {
                vTaskDelay(pdMS_TO_TICKS(1000));
            }
        }
        espnowAPI::clearWhitelist();
        logLine("initial whitelist cleared");

        uint32_t lastStableChannel = currentChannel();
        logLine("channel: %u", static_cast<unsigned>(lastStableChannel));

        uint32_t registerSlotBase = nowMs();
        uint32_t nextRegisterAt = registerSlotBase + randomRegistrationOffset();
        uint32_t nextClearAt = mFirstClearMs;
        logLine("register: window %d s once per %u s slot, next in %u s (random), clear every %u min",
                mRegisterSec, static_cast<unsigned>(mRegisterSlotMs / 1000),
                static_cast<unsigned>((nextRegisterAt - nowMs()) / 1000),
                static_cast<unsigned>(mWhitelistClearMs / 60000));
        int previousState = -1;

        for (;;)
        {
            const uint32_t now = nowMs();
            const espnowAPI::EspNowState state = espnowAPI::begin();

            if (static_cast<int>(state) != previousState)
            {
                logLine("state: %s", stateName(state));
                if ((previousState == static_cast<int>(espnowAPI::EspNowState::Scanning)) &&
                    (state == espnowAPI::EspNowState::Normal))
                {
                    const uint8_t channel = currentChannel();
                    logLine("scan done: channel=%u", static_cast<unsigned>(channel));
                    if (channel != lastStableChannel)
                    {
                        logLine("channel changed: %u -> %u",
                                static_cast<unsigned>(lastStableChannel),
                                static_cast<unsigned>(channel));
                        lastStableChannel = channel;
                    }
                }
                previousState = static_cast<int>(state);
            }

            if (state == espnowAPI::EspNowState::Normal)
            {
                if (now >= nextClearAt)
                {
                    espnowAPI::clearWhitelist();
                    logLine("cycle: periodic whitelist cleared");
                    nextClearAt += mWhitelistClearMs;
                }
                if (now >= nextRegisterAt)
                {
                    const EspNowInitResult rr = espnowAPI::registerESP(mRegisterSec);
                    logLine("cycle: register (%d s) -> %s", mRegisterSec, espNowInitResultText(rr));
                    if (rr == EspNowInitResult::Ok)
                    {
                        registerSlotBase += mRegisterSlotMs;
                        const uint32_t offset = randomRegistrationOffset();
                        nextRegisterAt = registerSlotBase + offset;
                        logLine("cycle: next registration offset %u s in 5-min slot, in %u s",
                                static_cast<unsigned>(offset / 1000),
                                static_cast<unsigned>((nextRegisterAt - now) / 1000));
                    }
                    else
                    {
                        nextRegisterAt = now + 5000;
                        logLine("cycle: registration retry in 5 s");
                    }
                }
            }

            vTaskDelay(pdMS_TO_TICKS(50));
        }
    }
} // namespace

extern "C" void app_main(void)
{
    std::printf("\n===== ESP-NOW role test start =====\n");
    std::fflush(stdout);

    // Public API settings: country, fast discovery/scan-needed, short test sync period.
    espnowAPI::setCountry(mCountry);
    // Test-only overrides of the internal timers (not part of the public API).
    EspNowTestAccess::setScanInterval(mScanIntervalMs);
    EspNowTestAccess::setWhitelistSyncInterval(mSyncIntervalSec);
    // Fixed common whitelist list from tests/whitelist_fixture.h: every board
    // answers with the same 600 MACs so whitelist sync is deterministic.
    EspNowTestAccess::setWhitelistFixture(kWhitelistFixture, kWhitelistFixtureCount);
    std::printf("[ROLE] fixed whitelist fixture: %zu MACs\n", kWhitelistFixtureCount);
    std::fflush(stdout);

    gRole = detectRole();
    gStaRole = (std::strcmp(gRole, "STA1") == 0) || (std::strcmp(gRole, "STA2") == 0);
    if (gStaRole)
    {
        runSta();
    }
    else
    {
        runPlain();
    }
}
