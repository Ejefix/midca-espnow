#pragma once
#include <cstdint>

#include "manager_esp_now.h"

/*
 * Test-only friend of ManagerEspNow.
 *
 * Shortening the whitelist sync period and the discovery/scan-needed interval is
 * needed to run the scenarios in minutes instead of half an hour. These knobs are
 * deliberately NOT part of the public espnowAPI facade (only production settings
 * belong there); the tests reach the internals through this friend class.
 */
class EspNowTestAccess
{
public:
    static void setScanInterval(uint32_t ms)
    {
        ManagerEspNow::setScanInterval(ms);
    }

    static void setWhitelistSyncInterval(uint32_t seconds)
    {
        ManagerEspNow::setWhitelistSyncInterval(seconds);
    }

    // Explicit scan trigger: the application never does this (scans are decided
    // automatically by ManagerChannelScan); tests use it to exercise scan execution.
    static EspNowInitResult scanChannels()
    {
        return (ManagerEspNow::mActive != nullptr) ? ManagerEspNow::mActive->scanChannels()
                                                   : EspNowInitResult::InitError;
    }
};
