#include "espnow_api.h"
#include "ed25519_api.h"

#include <cstdio>

#include "esp_mac.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/*
 * Точка входа отдельного проекта ESP-NOW.
 *
 * При старте проверяем, что вшитая подпись производителя соответствует MAC
 * ЭТОЙ платы. Если подписи нет или она не сходится — значит прошивка собрана
 * или прошита под другое устройство: печатаем ALERT и останавливаемся.
 */

namespace
{
    // Core for the ESP-NOW manager tasks (0 or 1), given explicitly.
    constexpr int mEspNowCore = 0;

    // Свой deviceId: MAC как uint64 (little-endian), как в get_mac_ESP().
    uint64_t ownDeviceId()
    {
        uint64_t mac = 0;
        esp_efuse_mac_get_default(reinterpret_cast<uint8_t *>(&mac));
        return mac;
    }
} // namespace

extern "C" void app_main(void)
{
    const uint64_t ownId = ownDeviceId();

    uint8_t sig[ed25519API::mSignatureSize];

    if (ed25519API::signature(sig) != Ed25519Result::Ok)
    {
        std::printf("\n[ALERT ESPNOW] подпись производителя отсутствует!\n");
        std::printf("[ALERT ESPNOW] прошивка не для этого устройства — останавливаюсь.\n");
        std::fflush(stdout);

        for (;;)
        {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }

    if (ed25519API::verify(ownId, sig) != Ed25519Result::Ok)
    {
        std::printf("\n[ALERT ESPNOW] подпись НЕ соответствует этой плате!\n");
        std::printf("[ALERT ESPNOW] deviceId = %llu\n", static_cast<unsigned long long>(ownId));
        std::printf("[ALERT ESPNOW] прошивка собрана/прошита под другое устройство — останавливаюсь.\n");
        std::fflush(stdout);

        for (;;)
        {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }

    std::printf("[ESPNOW] подпись верна для этой платы (deviceId = %llu)\n",
                static_cast<unsigned long long>(ownId));

    const EspNowInitResult net = espnowAPI::init(mEspNowCore);
    if (net != EspNowInitResult::Ok)
    {
        std::printf("[ALERT ESPNOW] ESP-NOW init failed: %s\n", espNowInitResultText(net));
        std::fflush(stdout);

        for (;;)
        {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }

    std::printf("[ESPNOW] ready on core %d\n", mEspNowCore);

    for (;;)
    {
        espnowAPI::begin();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
