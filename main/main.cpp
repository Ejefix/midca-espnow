#include "espnow_api.h"
#include "ed25519_api.h"

#include <cstdio>

#include "esp_mac.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

// Demo application: uses the public API only; local log macro (no internal headers).
#define ESPNOW_LOGF(...) std::printf(__VA_ARGS__)

/*
 * Entry point of the standalone ESP-NOW project.
 *
 * At startup we verify that the embedded manufacturer signature matches the MAC
 * of THIS board. If the signature is missing or does not match, the firmware was
 * built or flashed for a different device: we print an ALERT and stop.
 *
 * Next is the API demo test: the loop polls begin(), prints every state
 * transition (Normal / Registering / Scanning) and opens a registration window.
 * Channel scanning is not driven by the application: ManagerChannelScan decides
 * when it is needed and ManagerEspNow starts it automatically.
 *
 * Plus a stack test: once every 10 s (and on state changes) we print the maximum
 * stack used by each of our tasks over the entire test run:
 *
 *   [STACK] max used: main=.../8192 ... | peak: ...
 *
 * The scenario runs in a loop, so on the board you can see that all states
 * are reachable and the transitions work.
 */

namespace
{
    // Core for the ESP-NOW manager tasks (0 or 1), given explicitly.
    constexpr int mEspNowCore = 0;

    // How often the demo test opens a registration window.
    constexpr uint32_t mTestRegisterPeriodMs = 240000; // registration window every 4 min
    constexpr uint32_t mFirstRegisterAtMs = 20000;     // first window after 20 s
    constexpr uint32_t mStackReportPeriodMs = 10000;   // stack report every 10 s

    struct StackProbe
    {
        const char *name;
        bool currentTask; // true — measure the current task (main)
        uint32_t totalBytes;
        uint32_t maxUsedBytes;
    };

    StackProbe gStackProbes[] = {
        {"main", true, CONFIG_ESP_MAIN_TASK_STACK_SIZE, 0},
        {"NetworkScan", false, espnowAPI::scanTaskStack, 0},
        {"RegisterTask", false, espnowAPI::registerTaskStack, 0},
        {"change_channel", false, espnowAPI::channelTaskStack, 0},
    };

    /* Time since startup in milliseconds (as in the manager). */
    uint32_t uptimeMs()
    {
        return static_cast<uint32_t>(xTaskGetTickCount() * portTICK_PERIOD_MS);
    }

    // Own deviceId: MAC as uint64 (little-endian), as in get_mac_ESP().
    uint64_t ownDeviceId()
    {
        uint64_t mac = 0;
        esp_efuse_mac_get_default(reinterpret_cast<uint8_t *>(&mac));
        return mac;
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

    /*
     * Update stack maxima. uxTaskGetStackHighWaterMark() returns
     * the minimum remaining stack in bytes over the task's entire lifetime; therefore,
     * the maximum used stack = total - remaining.
     * The register/change_channel tasks delete themselves, so we poll
     * frequently (on every loop iteration) and remember the maximum.
     */
    void updateStackProbes()
    {
        for (StackProbe &probe : gStackProbes)
        {
            const TaskHandle_t handle = probe.currentTask
                                            ? xTaskGetCurrentTaskHandle()
                                            : xTaskGetHandle(probe.name);
            if (handle == nullptr)
            {
                continue; // task not created yet or already finished
            }

            const uint32_t freeBytes =
                static_cast<uint32_t>(uxTaskGetStackHighWaterMark(handle));
            const uint32_t usedBytes = (freeBytes <= probe.totalBytes)
                                           ? (probe.totalBytes - freeBytes)
                                           : 0;
            if (usedBytes > probe.maxUsedBytes)
            {
                probe.maxUsedBytes = usedBytes;
            }
        }
    }

    void printStackReport()
    {
        ESPNOW_LOGF("[STACK] max used:");
        uint32_t peakPct = 0;
        const char *peakName = "-";

        for (const StackProbe &probe : gStackProbes)
        {
            const uint32_t pct =
                (probe.totalBytes > 0)
                    ? ((probe.maxUsedBytes * 100u) / probe.totalBytes)
                    : 0;
            ESPNOW_LOGF(" %s=%u/%u (%u%%)", probe.name,
                        static_cast<unsigned>(probe.maxUsedBytes),
                        static_cast<unsigned>(probe.totalBytes),
                        static_cast<unsigned>(pct));
            if (pct > peakPct)
            {
                peakPct = pct;
                peakName = probe.name;
            }
        }

        ESPNOW_LOGF(" | peak: %s %u%%\n", peakName, static_cast<unsigned>(peakPct));
    }
} // namespace

extern "C" void app_main(void)
{
    const uint64_t ownId = ownDeviceId();

    uint8_t sig[ed25519API::mSignatureSize];

    if (ed25519API::signature(sig) != Ed25519Result::Ok)
    {
        ESPNOW_LOGF("\n[ALERT ESPNOW] manufacturer signature is missing!\n");
        ESPNOW_LOGF("[ALERT ESPNOW] firmware is not for this device — stopping.\n");
        

        for (;;)
        {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }

    if (ed25519API::verify(ownId, sig) != Ed25519Result::Ok)
    {
        ESPNOW_LOGF("\n[ALERT ESPNOW] signature does NOT match this board!\n");
        ESPNOW_LOGF("[ALERT ESPNOW] deviceId = %llu\n", static_cast<unsigned long long>(ownId));
        ESPNOW_LOGF("[ALERT ESPNOW] firmware was built/flashed for a different device — stopping.\n");
        

        for (;;)
        {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }

    ESPNOW_LOGF("[ESPNOW] signature valid for this board (deviceId = %llu)\n",
                static_cast<unsigned long long>(ownId));

    const EspNowInitResult net = espnowAPI::init(mEspNowCore);
    if (net != EspNowInitResult::Ok)
    {
        ESPNOW_LOGF("[ALERT ESPNOW] ESP-NOW init failed: %s\n", espNowInitResultText(net));
        

        for (;;)
        {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }

    ESPNOW_LOGF("[ESPNOW] ready on core %d, demo/test loop\n", mEspNowCore);

    const uint32_t start = uptimeMs();
    uint32_t nextRegisterAt = start + mFirstRegisterAtMs;
    uint32_t nextStackReportAt = start + mStackReportPeriodMs;

    espnowAPI::EspNowState prevState = espnowAPI::EspNowState::Normal;

    for (;;)
    {
        const uint32_t now = uptimeMs();
        const espnowAPI::EspNowState state = espnowAPI::begin();
        updateStackProbes();

        // 1) Print every state transition.
        if (state != prevState)
        {
            ESPNOW_LOGF("[ESPNOW] state: %s\n", stateName(state));
            
            prevState = state;
            printStackReport(); // snapshot of the maxima at the transition
        }

        // 2) Normal: open the registration window periodically. Scans are automatic.
        if (state == espnowAPI::EspNowState::Normal)
        {
            if (now >= nextRegisterAt)
            {
                const EspNowInitResult reg = espnowAPI::registerESP();
                ESPNOW_LOGF("[ESPNOW] test register -> registerESP: %s\n",
                            espNowInitResultText(reg));
                
                nextRegisterAt = now + mTestRegisterPeriodMs;
            }
        }

        // 3) Periodic stack report (maximum over the entire test run).
        if (now >= nextStackReportAt)
        {
            printStackReport();
            nextStackReportAt = now + mStackReportPeriodMs;
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
