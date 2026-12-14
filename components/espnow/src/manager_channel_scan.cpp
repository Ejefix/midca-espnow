#include "manager_channel_scan.h"

void ManagerChannelScan::setScanAllowed(bool allowed)
{
    std::lock_guard<std::mutex> lock(mux);
    scanAllowed = allowed;
}

void ManagerChannelScan::setPeersPresent(bool present)
{
    std::lock_guard<std::mutex> lock(mux);
    peersPresent = present;
}

void ManagerChannelScan::setScanTimeout(uint32_t ms)
{
    std::lock_guard<std::mutex> lock(mux);
    timeoutMs = ms;
}

void ManagerChannelScan::resetTimer(uint32_t nowMs)
{
    std::lock_guard<std::mutex> lock(mux);
    lastResetMs = nowMs;
}

void ManagerChannelScan::notePeerReply(uint32_t nowMs, bool fromAccessPoint)
{
    if (!fromAccessPoint)
    {
        return; // a non-connected peer does not prove we are on the router channel
    }
    resetTimer(nowMs);
}

bool ManagerChannelScan::isScan() const
{
    std::lock_guard<std::mutex> lock(mux);
    return scanAllowed && scan;
}

bool ManagerChannelScan::needScan(uint32_t nowMs) const
{
    std::lock_guard<std::mutex> lock(mux);
    if (!scanAllowed || !scan || !peersPresent)
    {
        return false;
    }
    return static_cast<uint32_t>(nowMs - lastResetMs) >= timeoutMs;
}

uint8_t ManagerChannelScan::selectChannel(uint8_t defaultChannel) const
{
    std::lock_guard<std::mutex> lock(mux);
    for (const auto &entry : mcs)
    {
        if (entry.wifi)
        {
            return entry.channel;
        }
    }
    return defaultChannel;
}

void ManagerChannelScan::clear()
{
    std::lock_guard<std::mutex> lock(mux);
    mcs.clear();
}

std::pair<uint8_t, bool> ManagerChannelScan::get_channel()
{
    std::lock_guard<std::mutex> lock(mux);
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
    std::lock_guard<std::mutex> lock(mux);
    for (auto it = mcs.begin(); it != mcs.end(); ++it)
    {
        if (mcu.id == it->id)
            return;
    }
    mcs.push_back(mcu);
}
