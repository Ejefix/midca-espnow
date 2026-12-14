#include "test_support.h"

#include "espnow_api.h"
#include "../../test_access.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace
{
    uint32_t nowMs()
    {
        return static_cast<uint32_t>(xTaskGetTickCount() * portTICK_PERIOD_MS);
    }

    // Poll begin() until the expected state is reached or the timeout expires.
    espnowAPI::EspNowState waitForState(espnowAPI::EspNowState expected, uint32_t timeoutMs)
    {
        const uint32_t end = nowMs() + timeoutMs;
        espnowAPI::EspNowState state = espnowAPI::begin();
        while ((state != expected) && (static_cast<int32_t>(end - nowMs()) > 0))
        {
            vTaskDelay(pdMS_TO_TICKS(20));
            state = espnowAPI::begin();
        }
        return state;
    }

    // Poll begin() until the registration window closes.
    espnowAPI::EspNowState waitForWindowClose(uint32_t timeoutMs)
    {
        const uint32_t end = nowMs() + timeoutMs;
        espnowAPI::EspNowState state = espnowAPI::begin();
        while ((state == espnowAPI::EspNowState::Registering) &&
               (static_cast<int32_t>(end - nowMs()) > 0))
        {
            vTaskDelay(pdMS_TO_TICKS(20));
            state = espnowAPI::begin();
        }
        return state;
    }

    int stateValue(espnowAPI::EspNowState state)
    {
        return static_cast<int>(state);
    }

    int resultValue(EspNowInitResult result)
    {
        return static_cast<int>(result);
    }
} // namespace

void testLifecycle()
{
    // Invalid core is rejected and does not leave an initialized manager.
    CHECK_EQ(resultValue(espnowAPI::init(2)), resultValue(EspNowInitResult::CoreError));

    CHECK_EQ(resultValue(espnowAPI::init(0)), resultValue(EspNowInitResult::Ok));
    CHECK_EQ(stateValue(espnowAPI::begin()), stateValue(espnowAPI::EspNowState::Normal));

    // Clear the whitelist; an empty list never requires a scan.
    espnowAPI::clearWhitelist();
    CHECK_EQ(stateValue(espnowAPI::begin()), stateValue(espnowAPI::EspNowState::Normal));

    // Explicit scan: Scanning; concurrent scan/registration are rejected.
    CHECK_EQ(resultValue(EspNowTestAccess::scanChannels()), resultValue(EspNowInitResult::Ok));
    CHECK_EQ(stateValue(espnowAPI::begin()), stateValue(espnowAPI::EspNowState::Scanning));
    CHECK_EQ(resultValue(EspNowTestAccess::scanChannels()), resultValue(EspNowInitResult::InitError));
    CHECK_EQ(resultValue(espnowAPI::registerESP(2)), resultValue(EspNowInitResult::InitError));
    CHECK_EQ(stateValue(waitForState(espnowAPI::EspNowState::Normal, 15000)),
             stateValue(espnowAPI::EspNowState::Normal));

    // Registration window: 2 s. Scan is rejected while the window is open.
    CHECK_EQ(resultValue(espnowAPI::registerESP(2)), resultValue(EspNowInitResult::Ok));
    CHECK_EQ(stateValue(espnowAPI::begin()), stateValue(espnowAPI::EspNowState::Registering));
    CHECK_EQ(resultValue(EspNowTestAccess::scanChannels()), resultValue(EspNowInitResult::InitError));

    // Restart the window after 1.2 s. At 2.7 s after the first call it must still be open
    // (the original 2 s window would already be closed).
    vTaskDelay(pdMS_TO_TICKS(1200));
    CHECK_EQ(resultValue(espnowAPI::registerESP(2)), resultValue(EspNowInitResult::Ok));
    vTaskDelay(pdMS_TO_TICKS(1500));
    CHECK_EQ(stateValue(espnowAPI::begin()), stateValue(espnowAPI::EspNowState::Registering));

    // With an empty whitelist the window closes into Normal.
    CHECK_EQ(stateValue(waitForWindowClose(5000)), stateValue(espnowAPI::EspNowState::Normal));
    CHECK_EQ(stateValue(espnowAPI::begin()), stateValue(espnowAPI::EspNowState::Normal));

    // Re-init: stops the previous manager (tasks and link) and starts again.
    CHECK_EQ(resultValue(espnowAPI::init(0)), resultValue(EspNowInitResult::Ok));
    CHECK_EQ(stateValue(espnowAPI::begin()), stateValue(espnowAPI::EspNowState::Normal));

    // A scan works after re-init.
    CHECK_EQ(resultValue(EspNowTestAccess::scanChannels()), resultValue(EspNowInitResult::Ok));
    CHECK_EQ(stateValue(waitForState(espnowAPI::EspNowState::Normal, 15000)),
             stateValue(espnowAPI::EspNowState::Normal));

    // clearWhitelist() during a registration window: the window ends in Normal.
    espnowAPI::clearWhitelist();
    CHECK_EQ(resultValue(espnowAPI::registerESP(2)), resultValue(EspNowInitResult::Ok));
    vTaskDelay(pdMS_TO_TICKS(300));
    espnowAPI::clearWhitelist();
    CHECK_EQ(stateValue(waitForWindowClose(5000)), stateValue(espnowAPI::EspNowState::Normal));
}
