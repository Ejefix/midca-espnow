#pragma once
#include <cstdint>

#include "espnow_result.h"

/*
 * espnow — public C++ facade of the ESP-NOW component.
 *
 * Internally it contains the ManagerEspNow class (and EspNowLink). The consumer
 * does not see the details (FreeRTOS tasks, buffers, whitelist).
 *
 * Exactly what the firmware needs: bring up the link, call begin() in a loop,
 * open registration and clear the whitelist. Channel scanning is decided and
 * started automatically (ManagerChannelScan -> ManagerEspNow), the application
 * only observes the state returned by begin().
 *
 * Precondition: espnowAPI::init() must be called before any other call
 * (except init). Violation is a programmer error: the firmware aborts
 * with a message in the log.
 */
namespace espnowAPI
{
    /* ESP-NOW state after begin(). Scanning is automatic; the application only
     * observes the state (e.g. for logs). */
    enum class EspNowState : uint8_t
    {
        Normal = 0,  // normal operation
        Registering, // registration window is open
        Scanning     // channel scan is in progress
    };

    /*
     * --- API settings: task stacks and whitelist limit ---
     *
     * Stack sizes (bytes). 15-minute measurements on ESP32-S3 (50 / 500 /
     * 2000 MAC, 4 registration windows, channel scans, saving the whitelist
     * to NVS):
     *   NetworkScan    — maximum 1184 B;
     *   RegisterTask   — maximum 1136 B;
     *   change_channel — maximum 1184 B.
     * Worker tasks get 2048 B: 864 B of headroom above the maximum (73%),
     * about 58% of the stack is used. The stack does not depend on the
     * whitelist size (verified with 50 / 500 / 2000 MAC).
     */
    inline constexpr uint32_t scanTaskStack = 2048;     // NetworkScan
    inline constexpr uint32_t registerTaskStack = 2048; // RegisterTask
    inline constexpr uint32_t channelTaskStack = 2048;  // change_channel

    /*
     * Maximum whitelist entries: 200 MACs.
     *
     * Heap memory (measurements at 50 / 500 / 2000 MAC):
     *   +10 whitelist entries ≈ +280 bytes of heap (≈28 B per entry: a std::set
     *   node + allocator overhead; measured: 50→500 = +12.6 KB, 500→2000 = +42.5 KB).
     *   Saving to NVS additionally allocates a temporary std::vector snapshot:
     *   8 B per entry (≈80 B per 10 entries), plus NVS buffers.
     * 200 entries ≈ 5.6 KB of heap permanently; the NVS blob is 200 × 8 = 1600 B
     * (fits into the standard 24 KB NVS partition).
     */
    inline constexpr uint32_t max_whitelist = 200;

    /*
     * Bring up ESP-NOW (Wi-Fi STA + ESP-NOW) on the specified core.
     * core — 0 or 1, passed explicitly.
     * Returns the specific failure reason (EspNowInitResult).
     */
    EspNowInitResult init(int core);

    /* Process received frames and feed the scan decision manager; call in a loop.
     * Returns the current state; a channel scan is started automatically when
     * ManagerChannelScan decides it is needed. */
    EspNowState begin();

    /* Open the registration window. Returns the specific failure reason. */
    EspNowInitResult registerESP(int sec = 3 * 60);

    /* Clear the whitelist. */
    void clearWhitelist();

    /*
     * Country code for the 2.4 GHz band (two letters, e.g. "BY", "RU", "US"),
     * passed to esp_wifi_set_country_code() during init(). Default: not set
     * (the ESP-IDF default "01" allows channels 1..11 only). Call before init().
     */
    void setCountry(const char *code);
} // namespace espnowAPI
