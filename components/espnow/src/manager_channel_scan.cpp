#include "manager_channel_scan.h"

void ManagerChannelScan::setScanAllowed(bool allowed)
{
    scanAllowed = allowed;
}

bool ManagerChannelScan::isScan()
{
    return scanAllowed && scan;
}

void ManagerChannelScan::clear()
{
    mcs.clear();
}

std::pair<uint8_t, bool> ManagerChannelScan::get_channel()
{
    for (auto it = mcs.begin(); it != mcs.end(); ++it)
    {
        if (it->wifi)
        {

            return {it->channel, true};
        }
    }
    return {0, false};
}

void ManagerChannelScan::add(const manager_channel_scan &mcu)
{
    for (auto it = mcs.begin(); it != mcs.end(); ++it)
    {
        if (mcu.id == it->id)
            return;
    }
    mcs.push_back(mcu);
}
