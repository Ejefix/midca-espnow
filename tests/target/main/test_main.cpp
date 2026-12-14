#include "test_support.h"

#include "espnow_api.h"
#include "../../test_access.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

void testProtocol();
void testConfig();
void testChannelScan();
void testSignature();
void testPreexistingSoftAp();
void testPreexistingSta();
void testWifiInitializedNotStarted();
void testWifiStateChangesAfterInit();
void testLifecycle();

int g_testsRun = 0;
int g_testsFailed = 0;

extern "C" void app_main(void)
{
    std::printf("\n===== ESP-NOW target tests start =====\n");
    std::fflush(stdout);

    // Country is an API setting: channel 12 requires a country that allows it.
    espnowAPI::setCountry("BY");
    // Short discovery period so a channel change would trigger a scan quickly.
    EspNowTestAccess::setScanInterval(2000);

    TEST_RUN(testProtocol);
    TEST_RUN(testConfig);
    TEST_RUN(testChannelScan);
    TEST_RUN(testSignature);
    TEST_RUN(testPreexistingSoftAp);
    TEST_RUN(testPreexistingSta);
    TEST_RUN(testWifiInitializedNotStarted);
    TEST_RUN(testWifiStateChangesAfterInit);
    TEST_RUN(testLifecycle);

    std::printf("\n===== target tests: %d run, %d failed =====\n", g_testsRun, g_testsFailed);
    std::printf("[TESTS DONE] failures=%d\n", g_testsFailed);
    std::fflush(stdout);

    for (;;)
    {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
