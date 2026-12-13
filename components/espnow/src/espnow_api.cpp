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

    EspNowInitResult begin()
    {
        if (gEspNow == nullptr)
        {
            return EspNowInitResult::InitError;
        }

        gEspNow->begin();
        return EspNowInitResult::Ok;
    }

    EspNowInitResult registerESP()
    {
        if (gEspNow)
            return gEspNow->registerESP();
        return EspNowInitResult::InitError;
    }

    EspNowInitResult clearWhitelist()
    {
        if (gEspNow == nullptr)
        {
            return EspNowInitResult::InitError;
        }

        gEspNow->clear_whitelist();
        return EspNowInitResult::Ok;
    }
    EspNowInitResult scanChannels()
    {
        if (gEspNow == nullptr)
        {
            return EspNowInitResult::InitError;
        }

        gEspNow->scanChannels();
        return EspNowInitResult::Ok;
    }
} // namespace espnowAPI
