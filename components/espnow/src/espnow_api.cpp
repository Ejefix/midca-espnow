#include "espnow_api.h"

#include "manager_esp_now.h"

/*
 * Мост между C++-фасадом (namespace espnowAPI) и классом ManagerEspNow.
 * Никакой логики здесь нет — только вызовы методов.
 */

namespace
{
    // Единственный экземпляр менеджера ESP-NOW.
    ManagerEspNow gEspNow;
} // namespace

namespace espnowAPI
{
    EspNowInitResult init(int core)
    {
        return gEspNow.init(core);
    }

    void begin()
    {
        gEspNow.begin();
    }

    EspNowInitResult registerESP()
    {
        return gEspNow.registerESP();
    }

    void clearWhitelist()
    {
        gEspNow.clear_whitelist();
    }
    void scanChannels()
    {
        gEspNow.scanChannels();
    }
} // namespace espnowAPI
