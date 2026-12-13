#pragma once
#include <cstdint>

#include "espnow_result.h"

/*
 * espnow — публичный C++-фасад компонента ESP-NOW.
 *
 * Внутри — класс ManagerEspNow (и EspNowLink). Потребителю детали
 * (задачи FreeRTOS, буферы, whitelist) не видны.
 *
 * Ровно то, что нужно прошивке: поднять связь, крутить begin() в цикле,
 * открыть регистрацию и стереть белый список.
 *
 * Предусловие: перед любым вызовом (кроме init) должен быть выполнен
 * espnowAPI::init(). Нарушение — ошибка программиста: прошивка аварийно
 * останавливается с сообщением в логе.
 */
namespace espnowAPI
{
/*
 * Поднять ESP-NOW (Wi-Fi STA + ESP-NOW) на указанном ядре.
 * core — 0 или 1, передаётся явно.
 * Возвращает конкретную причину отказа (EspNowInitResult).
 */
EspNowInitResult init(int core);

/* Разобрать принятые кадры; вызывать в цикле. */
void begin();

/* Открыть окно регистрации. Возвращает конкретную причину отказа. */
EspNowInitResult registerESP();

/* Стереть белый список. */
void clearWhitelist();

/* Запустить перебор каналов. */
void scanChannels();
} // namespace espnowAPI
