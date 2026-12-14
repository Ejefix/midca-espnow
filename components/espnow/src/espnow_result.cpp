#include "espnow_result.h"

const char *espNowInitResultText(EspNowInitResult result)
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
    case EspNowInitResult::InitError:
        return "InitError";
      case EspNowInitResult::StorageFailed:
          return "StorageFailed";
      case EspNowInitResult::WhitelistSizeError:
          return "WhitelistSizeError";
      default:
        return "Unknown";
    }
}
