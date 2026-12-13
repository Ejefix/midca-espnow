#include "espnow_api.h"

#include "manager_esp_now.h"

/*
 * Мост между C++-фасадом (namespace espnowAPI) и классом ManagerEspNow.
 * Никакой логики здесь нет — только вызовы методов.
 */

namespace
{
    // Единственный экземпляр менеджера ESP-NOW.
    ManagerEspNow *gEspNow;
} // namespace

namespace espnowAPI
{
    EspNowInitResult init(int core)
    {
        if (gEspNow != nullptr)
        {
            delete gEspNow; // остановит задачу и удалит strip
            gEspNow = nullptr;
        }
        gEspNow = new ManagerEspNow{};
        return gEspNow->init(core);
    }

    void begin()
    {
        if (gEspNow)
            gEspNow->begin();
    }

    EspNowInitResult registerESP()
    {
        if (gEspNow)
            return gEspNow->registerESP();
        return EspNowInitResult::InitError;
    }

    void clearWhitelist()
    {
        if (gEspNow)
            gEspNow->clear_whitelist();
    }
    void scanChannels()
    {
        if (gEspNow)
            gEspNow->scanChannels();
    }
} // namespace espnowAPI
