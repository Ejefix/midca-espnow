#pragma once
#include <cstdint>

/*
 * EspNowInitResult — result of ESP-NOW initialization.
 *
 * Only Wi-Fi and ESP-NOW errors; no audio, LED or button errors. Ok == 0.
 */
enum class EspNowInitResult : uint8_t
{
    Ok = 0,
    WifiNvsFailed,     // NVS init failed
    WifiNetifFailed,   // netif / event loop failed
    WifiInitFailed,    // esp_wifi_init / mode failed
    WifiStartFailed,   // esp_wifi_start failed
    WifiChannelFailed, // failed to set the channel
    EspNowInitFailed,  // esp_now_init failed
    EspNowPeerFailed,  // failed to add a peer
    EspNowSendFailed,  // failed to send a frame
    CoreError,          // invalid core (only 0 or 1)
    InitError,
    StorageFailed,      // whitelist storage (NVS) is not available
    WhitelistSizeError  // whitelist limit reached (espnowAPI::max_whitelist)
};

/* Error text for logs. */
const char *espNowInitResultText(EspNowInitResult result);
