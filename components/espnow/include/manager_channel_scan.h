#pragma once
#include <cstdint>
#include <deque>
/*
 * ManagerChannelScan — МенеджерСканированияКаналов.
 *
 * Назначение: решает, нужно ли запускать сканирование каналов.
 *
 * Плата, которая подключается к Wi-Fi, сразу получает запрет на сканирование:
 * её канал задаёт точка доступа, переключаться нельзя.
 */
struct manager_channel_scan
{
    uint64_t id;
    uint8_t channel;
    bool wifi{};
};

class ManagerChannelScan
{
public:
    // setScanAllowed — Разрешить/запретить сканирование каналов.
    void setScanAllowed(bool allowed);
    bool isScan();
    void clear();
    std::pair<uint8_t, bool> get_channel();
    void add(const manager_channel_scan &mcu);

private:
    bool scanAllowed{false}; // по умолчанию сканировать нельзя
    bool scan{true};
    std::deque<manager_channel_scan> mcs;
};