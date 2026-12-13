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
    CoreError          // invalid core (only 0 or 1)
};

/* Error text for logs. */
inline const char *espNowEspNowInitResultText(EspNowInitResult result)
{
    switch (result)
    {
    case EspNowInitResult::Ok:
        return "Ok";
    case EspNowInitResult::WifiNvsFailed:
        return "WifiNvsFailed";
    case EspNowInitResult::WifiNetifFailed:
        return "WifiNetifFailed";
    case EspNowInitResult::WifiInitFailed:
        return "WifiInitFailed";
    case EspNowInitResult::WifiStartFailed:
        return "WifiStartFailed";
    case EspNowInitResult::WifiChannelFailed:
        return "WifiChannelFailed";
    case EspNowInitResult::EspNowInitFailed:
        return "EspNowInitFailed";
    case EspNowInitResult::EspNowPeerFailed:
        return "EspNowPeerFailed";
    case EspNowInitResult::EspNowSendFailed:
        return "EspNowSendFailed";
    case EspNowInitResult::CoreError:
        return "CoreError";
    default:
        return "Unknown";
    }
}
