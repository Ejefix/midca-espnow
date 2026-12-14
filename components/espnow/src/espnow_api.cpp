#include "espnow_api.h"
#include "espnow_log.h"

#include <cstdio>
#include <cstdlib>

#include "manager_esp_now.h"

/*
 * Bridge between the C++ facade (namespace espnowAPI) and the ManagerEspNow class.
 * There is no logic here — only method calls.
 */

namespace
{
    // The single ESP-NOW manager instance.
    ManagerEspNow *gEspNow = nullptr;

    /*
     * Programming error: the API is called before init(). Such a build must not
     * exist, so instead of returning an "error" we halt the firmware.
     */
    [[noreturn]] void fatalNotInitialized(const char *function)
    {
        ESPNOW_LOGF("[ESPNOW] FATAL: %s() called before espnowAPI::init()\n", function);
        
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
            delete gEspNow; // stops tasks and releases resources
            gEspNow = nullptr;
        }

        gEspNow = new ManagerEspNow{};

        const EspNowInitResult result = gEspNow->init(core);
        if (result != EspNowInitResult::Ok)
        {
            // A failed init must not leave a "half-alive" object: the next
            // API call is required to fail rather than work with garbage.
            delete gEspNow;
            gEspNow = nullptr;
        }

        return result;
    }

    EspNowState begin()
    {
        requireInitialized("espnowAPI::begin");

        switch (gEspNow->begin())
        {
        case ManagerEspNow::Mode::Normal:
            return EspNowState::Normal;
        case ManagerEspNow::Mode::Registering:
            return EspNowState::Registering;
        case ManagerEspNow::Mode::Scanning:
            return EspNowState::Scanning;
        default:
            return EspNowState::Normal;
        }
    }

    EspNowInitResult registerESP(int sec)
    {
        requireInitialized("espnowAPI::registerESP");
        return gEspNow->registerESP(sec);
    }

    void clearWhitelist()
    {
        requireInitialized("espnowAPI::clearWhitelist");
        gEspNow->clear_whitelist();
    }

    void setCountry(const char *code)
    {
        ManagerEspNow::setCountry(code);
    }
} // namespace espnowAPI
