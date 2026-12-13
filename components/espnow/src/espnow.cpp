#include "espnow.h"

#include "manager_esp_now.h"

/*
 * Мост между C++-фасадом (namespace espnow) и классом ManagerEspNow.
 * Никакой логики здесь нет — только вызовы методов.
 */

namespace
{
    // Единственный экземпляр менеджера ESP-NOW.
    ManagerEspNow gEspNow;
} // namespace

namespace espnow
{
    bool init(int core)
    {
        return gEspNow.init(core) == EspNowInitResult::Ok;
    }

    void begin()
    {
        gEspNow.begin();
    }

    bool registerESP()
    {
        return gEspNow.registerESP() == EspNowInitResult::Ok;
    }

    void clearWhitelist()
    {
        gEspNow.clear_whitelist();
    }
} // namespace espnow
