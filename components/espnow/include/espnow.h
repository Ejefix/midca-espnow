#pragma once
#include <cstdint>

/*
 * espnow — публичный C++-фасад компонента ESP-NOW.
 *
 * Внутри — класс ManagerEspNow (и EspNowLink). Потребителю детали
 * (задачи FreeRTOS, буферы, whitelist) не видны.
 *
 * Ровно то, что нужно прошивке: поднять связь, крутить begin() в цикле,
 * открыть регистрацию и стереть белый список.
 */
namespace espnow
{
    /* Поднять ESP-NOW (Wi-Fi STA + ESP-NOW) на указанном ядре. core — 0 или 1, явно. */
    bool init(int core);

    /* Разобрать принятые кадры; вызывать в цикле. */
    void begin();

    /* Открыть окно регистрации. true — задача запущена. */
    bool registerESP();

    /* Стереть белый список. */
    void clearWhitelist();
} // namespace espnow
