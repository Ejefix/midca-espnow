#include "espnow_api.h"

#include <cstdio>
#include <cstdlib>

#include "manager_esp_now.h"

/*
 * Мост между C++-фасадом (namespace espnowAPI) и классом ManagerEspNow.
 * Никакой логики здесь нет — только вызовы методов.
 */

namespace
{
    // Единственный экземпляр менеджера ESP-NOW.
    ManagerEspNow *gEspNow = nullptr;

    /*
     * Программная ошибка: API вызван до init(). Такого билда быть не должно,
     * поэтому не возвращаем «ошибку», а останавливаем прошивку.
     */
    [[noreturn]] void fatalNotInitialized(const char *function)
    {
        std::printf("[ESPNOW] FATAL: %s() called before espnowAPI::init()\n", function);
        std::fflush(stdout);
        std::abort();
    }

    void requireInitialized(const char *function)
    {
        if (gEspNow == nullptr)
        {
            fatalNotInitialized(function);
        }
    }
} // namespace

namespace espnowAPI
{
    EspNowInitResult init(int core)
    {
        if (gEspNow != nullptr)
        {
            delete gEspNow; // остановит задачи и освободит ресурсы
            gEspNow = nullptr;
        }

        gEspNow = new ManagerEspNow{};

        const EspNowInitResult result = gEspNow->init(core);
        if (result != EspNowInitResult::Ok)
        {
            // Неудачный init не должен оставлять «полуживой» объект: следующий
            // вызов API обязан упасть, а не работать с мусором.
            delete gEspNow;
            gEspNow = nullptr;
        }

        return result;
    }

    void begin()
    {
        requireInitialized("espnowAPI::begin");
        gEspNow->begin();
    }

    EspNowInitResult registerESP()
    {
        requireInitialized("espnowAPI::registerESP");
        return gEspNow->registerESP();
    }

    void clearWhitelist()
    {
        requireInitialized("espnowAPI::clearWhitelist");
        gEspNow->clear_whitelist();
    }

    void scanChannels()
    {
        requireInitialized("espnowAPI::scanChannels");
        gEspNow->scanChannels();
    }
} // namespace espnowAPI
