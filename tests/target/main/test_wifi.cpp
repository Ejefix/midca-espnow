#include "test_support.h"

#include "espnow_api.h"
#include "../../test_access.h"

#include "esp_err.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs_flash.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <cstring>

namespace
{
    // External test router (2.4 GHz).
    constexpr const char *mRouterSsid = "Asterix";
    constexpr const char *mRouterPass = "09090909";

    // Our own ESP softAP (distinct SSID so it cannot be confused with the router).
    constexpr const char *mEspApSsid = "Asterix_ESP";
    constexpr const char *mEspApPass = "09090909";
    constexpr uint8_t mEspApChannel = 12;
    constexpr const char *mCountry = "BY"; // allows channel 12

    uint32_t nowMs()
    {
        return static_cast<uint32_t>(xTaskGetTickCount() * portTICK_PERIOD_MS);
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
        wifi_ap_record_t ap{};
        return esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
    }

    bool wifiApUpOnChannel(uint8_t expectedChannel)
    {
        wifi_mode_t mode{};
        if ((esp_wifi_get_mode(&mode) != ESP_OK) || ((mode & WIFI_MODE_AP) == 0))
        {
            return false;
        }
        return currentChannel() == expectedChannel;
    }

    bool wifiStaModeActive()
    {
        wifi_mode_t mode{};
        return (esp_wifi_get_mode(&mode) == ESP_OK) && ((mode & WIFI_MODE_STA) != 0);
    }

    bool connectSta(const char *ssid, const char *pass, uint32_t timeoutMs)
    {
        wifi_config_t sta{};
        std::strncpy(reinterpret_cast<char *>(sta.sta.ssid), ssid, sizeof(sta.sta.ssid) - 1);
        std::strncpy(reinterpret_cast<char *>(sta.sta.password), pass, sizeof(sta.sta.password) - 1);
        if (esp_wifi_set_config(WIFI_IF_STA, &sta) != ESP_OK)
        {
            return false;
        }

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

    void cleanupExternalWifi()
    {
        esp_wifi_stop();
        esp_wifi_deinit();
    }

    void ensureInfra()
    {
        CHECK(nvs_flash_init() == ESP_OK);

        const esp_err_t netifErr = esp_netif_init();
        CHECK((netifErr == ESP_OK) || (netifErr == ESP_ERR_INVALID_STATE));

        const esp_err_t loopErr = esp_event_loop_create_default();
        CHECK((loopErr == ESP_OK) || (loopErr == ESP_ERR_INVALID_STATE));
    }
} // namespace

/*
 * Scenario: Wi-Fi is already up (softAP "Asterix_ESP" / "09090909", channel 12,
 * no client yet) before our project calls espnowAPI::init().
 * Records what happens and checks that the existing AP survives the attempt.
 */
void testPreexistingSoftAp()
{
    ensureInfra();

    if (esp_netif_get_handle_from_ifkey("WIFI_AP_DEF") == nullptr)
    {
        CHECK(esp_netif_create_default_wifi_ap() != nullptr);
    }

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    CHECK_EQ(esp_wifi_init(&cfg), ESP_OK);
    CHECK_EQ(esp_wifi_set_country_code(mCountry, true), ESP_OK);
    CHECK_EQ(esp_wifi_set_storage(WIFI_STORAGE_RAM), ESP_OK);
    CHECK_EQ(esp_wifi_set_mode(WIFI_MODE_AP), ESP_OK);

    wifi_config_t wc{};
    std::strncpy(reinterpret_cast<char *>(wc.ap.ssid), mEspApSsid, sizeof(wc.ap.ssid) - 1);
    wc.ap.ssid_len = static_cast<uint8_t>(std::strlen(mEspApSsid));
    std::strncpy(reinterpret_cast<char *>(wc.ap.password), mEspApPass, sizeof(wc.ap.password) - 1);
    wc.ap.channel = mEspApChannel;
    wc.ap.authmode = WIFI_AUTH_WPA2_PSK;
    wc.ap.max_connection = 4;
    CHECK_EQ(esp_wifi_set_config(WIFI_IF_AP, &wc), ESP_OK);
    CHECK_EQ(esp_wifi_start(), ESP_OK);
    CHECK(wifiApUpOnChannel(mEspApChannel));

    // Our project tries to bring Wi-Fi up again while the softAP is already running.
    const EspNowInitResult result = espnowAPI::init(0);
    std::printf("  [wifi] pre-existing softAP ch%u (no client) -> espnowAPI::init: %s\n",
                static_cast<unsigned>(mEspApChannel), espNowInitResultText(result));

    CHECK(wifiApUpOnChannel(mEspApChannel));
    CHECK(wifiStaModeActive() || (result != EspNowInitResult::Ok));
    CHECK_EQ(static_cast<int>(result), static_cast<int>(EspNowInitResult::WifiInitFailed));

    if (result != EspNowInitResult::Ok)
    {
        cleanupExternalWifi();
    }
}

/*
 * Scenario: before init() we are already connected to the external router
 * "Asterix" / "09090909". Skipped when the router is not in range.
 */
void testPreexistingSta()
{
    ensureInfra();

    if (esp_netif_get_handle_from_ifkey("WIFI_STA_DEF") == nullptr)
    {
        CHECK(esp_netif_create_default_wifi_sta() != nullptr);
    }

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    CHECK_EQ(esp_wifi_init(&cfg), ESP_OK);
    CHECK_EQ(esp_wifi_set_country_code(mCountry, true), ESP_OK);
    CHECK_EQ(esp_wifi_set_storage(WIFI_STORAGE_RAM), ESP_OK);
    CHECK_EQ(esp_wifi_set_mode(WIFI_MODE_STA), ESP_OK);
    CHECK_EQ(esp_wifi_start(), ESP_OK);

    if (!connectSta(mRouterSsid, mRouterPass, 15000))
    {
        std::printf("  [wifi] SKIP pre-existing STA: router '%s' is not reachable\n", mRouterSsid);
        cleanupExternalWifi();
        return;
    }

    const uint8_t apChannel = currentChannel();
    std::printf("  [wifi] pre-existing STA connected to '%s', channel=%u\n",
                mRouterSsid, static_cast<unsigned>(apChannel));
    CHECK(staConnected());

    // Scenario: the router connection is already up, then our project tries to bring Wi-Fi up.
    const EspNowInitResult result = espnowAPI::init(0);
    std::printf("  [wifi] pre-existing STA -> espnowAPI::init: %s\n", espNowInitResultText(result));

    CHECK(staConnected());
    CHECK_EQ(currentChannel(), apChannel);
    CHECK_EQ(static_cast<int>(result), static_cast<int>(EspNowInitResult::WifiInitFailed));

    if (result != EspNowInitResult::Ok)
    {
        cleanupExternalWifi();
    }
}

/*
 * Scenario: Wi-Fi driver is initialized and in STA mode, but not started; then our
 * project tries to bring Wi-Fi up. Safe failure, no crash.
 */
void testWifiInitializedNotStarted()
{
    ensureInfra();

    if (esp_netif_get_handle_from_ifkey("WIFI_STA_DEF") == nullptr)
    {
        CHECK(esp_netif_create_default_wifi_sta() != nullptr);
    }

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    CHECK_EQ(esp_wifi_init(&cfg), ESP_OK);
    CHECK_EQ(esp_wifi_set_storage(WIFI_STORAGE_RAM), ESP_OK);
    CHECK_EQ(esp_wifi_set_mode(WIFI_MODE_STA), ESP_OK);

    const EspNowInitResult result = espnowAPI::init(0);
    std::printf("  [wifi] initialized-not-started STA -> espnowAPI::init: %s\n", espNowInitResultText(result));

    wifi_mode_t mode{};
    CHECK_EQ(esp_wifi_get_mode(&mode), ESP_OK);
    CHECK((mode & WIFI_MODE_STA) != 0);
    CHECK_EQ(static_cast<int>(result), static_cast<int>(EspNowInitResult::WifiInitFailed));

    if (result != EspNowInitResult::Ok)
    {
        cleanupExternalWifi();
    }
}

/*
 * Scenario: our project has already brought Wi-Fi up (espnowAPI::init()).
 * Then, while it is running, an external softAP is raised (no router connection yet),
 * and afterwards the STA connects to the external router "Asterix".
 * Checks that the class reacts to the new connection (channel source, scan blocked).
 */
void testWifiStateChangesAfterInit()
{
    ensureInfra();

    CHECK_EQ(static_cast<int>(espnowAPI::init(0)), static_cast<int>(EspNowInitResult::Ok));
    espnowAPI::clearWhitelist();
    CHECK_EQ(static_cast<int>(espnowAPI::begin()), static_cast<int>(espnowAPI::EspNowState::Normal));

    // Someone raises an external softAP while our ESP-NOW/Wi-Fi is already running.
    // Country "BY" was configured through espnowAPI::setCountry() before init.
    CHECK_EQ(esp_wifi_set_mode(WIFI_MODE_APSTA), ESP_OK);

    wifi_config_t ap{};
    std::strncpy(reinterpret_cast<char *>(ap.ap.ssid), mEspApSsid, sizeof(ap.ap.ssid) - 1);
    ap.ap.ssid_len = static_cast<uint8_t>(std::strlen(mEspApSsid));
    std::strncpy(reinterpret_cast<char *>(ap.ap.password), mEspApPass, sizeof(ap.ap.password) - 1);
    ap.ap.channel = mEspApChannel;
    ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
    ap.ap.max_connection = 4;
    CHECK_EQ(esp_wifi_set_config(WIFI_IF_AP, &ap), ESP_OK);
    const esp_err_t channelErr = esp_wifi_set_channel(mEspApChannel, WIFI_SECOND_CHAN_NONE);
    CHECK_EQ(channelErr, ESP_OK);
    const esp_err_t startErr = esp_wifi_start();
    CHECK((startErr == ESP_OK) || (startErr == ESP_ERR_INVALID_STATE));

    wifi_mode_t mode{};
    CHECK_EQ(esp_wifi_get_mode(&mode), ESP_OK);
    CHECK((mode & WIFI_MODE_AP) != 0);
    std::printf("  [wifi] external softAP raised after init: channel=%u (no STA connected yet)\n",
                static_cast<unsigned>(currentChannel()));
    CHECK_EQ(static_cast<int>(espnowAPI::begin()), static_cast<int>(espnowAPI::EspNowState::Normal));

    // Now connect STA to the external router while ESP-NOW is running.
    if (!connectSta(mRouterSsid, mRouterPass, 15000))
    {
        std::printf("  [wifi] SKIP STA-connect part: router '%s' is not reachable\n", mRouterSsid);
        esp_wifi_set_mode(WIFI_MODE_STA);
        return;
    }

    const uint8_t apChannel = currentChannel();
    std::printf("  [wifi] STA connected to '%s' after init: channel=%u\n",
                mRouterSsid, static_cast<unsigned>(apChannel));
    CHECK(staConnected());

    // While connected to the AP, ManagerChannelScan prohibits scanning: the AP defines
    // the channel, so scanChannels() refuses and the state stays Normal.
    CHECK_EQ(static_cast<int>(EspNowTestAccess::scanChannels()), static_cast<int>(EspNowInitResult::InitError));
    CHECK_EQ(static_cast<int>(espnowAPI::begin()), static_cast<int>(espnowAPI::EspNowState::Normal));
    CHECK(staConnected());
    CHECK_EQ(currentChannel(), apChannel);

    // After disconnecting from the router scanning is allowed again.
    esp_wifi_disconnect();
    const uint32_t disconnectEnd = nowMs() + 3000;
    while (staConnected() && (static_cast<int32_t>(disconnectEnd - nowMs()) > 0))
    {
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    CHECK(!staConnected());

    CHECK_EQ(static_cast<int>(espnowAPI::begin()), static_cast<int>(espnowAPI::EspNowState::Normal));
    CHECK_EQ(static_cast<int>(EspNowTestAccess::scanChannels()), static_cast<int>(EspNowInitResult::Ok));
    CHECK_EQ(static_cast<int>(espnowAPI::begin()), static_cast<int>(espnowAPI::EspNowState::Scanning));
    const uint32_t scanEnd = nowMs() + 15000;
    espnowAPI::EspNowState state = espnowAPI::begin();
    while ((state == espnowAPI::EspNowState::Scanning) && (static_cast<int32_t>(scanEnd - nowMs()) > 0))
    {
        vTaskDelay(pdMS_TO_TICKS(20));
        state = espnowAPI::begin();
    }
    CHECK_EQ(static_cast<int>(state), static_cast<int>(espnowAPI::EspNowState::Normal));

    // Stop the external AP; leave the manager active.
    esp_wifi_set_mode(WIFI_MODE_STA);
}
