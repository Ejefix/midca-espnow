#pragma once
#include <cstdint>
#include <vector>

/*
 * NetworkCommand — КомандыСетевогоПротокола.
 *
 * Чёткое разделение: вверху — запросы, внизу — ответы. Значения идут подряд
 * и не пересекаются, поэтому ответ никогда не будет принят за запрос.
 */
enum class NetworkCommand : uint8_t
{
    // ---------------- запросы ----------------
    DiscoveryRequest = 1, // кто рядом?
    RegisterRequest = 2,  // регистрация устройства (с подписью)

    // ---------------- ответы ----------------
    DiscoveryResponse = 3, // ответ на DiscoveryRequest
    RegisterResponse = 4   // ответ на RegisterRequest
};

// isRequest / isAnswer — к какой половине относится команда.
inline constexpr bool isRequest(NetworkCommand cmd)
{
    return cmd < NetworkCommand::DiscoveryResponse;
}

inline constexpr bool isAnswer(NetworkCommand cmd)
{
    return cmd >= NetworkCommand::DiscoveryResponse;
}

/*
 * ChannelSource — ОткудаКанал.
 *
 * Default     — свой канал по умолчанию, Wi-Fi не подключён (аудио-плата);
 * AccessPoint — канал выдан роутером, к которому устройство подключилось.
 */
enum class ChannelSource : uint8_t
{
    Default = 0,
    AccessPoint = 1
};

/*
 * NetworkCommandBuilder — СборщикКадров.
 *
 * Класс-утилита: экземпляр не нужен, все функции static. Умеет только
 * собирать байты кадров — состояние (id, белый список, связь) живёт
 * в ManagerEspNow.
 */
class NetworkCommandBuilder
{
public:
    NetworkCommandBuilder() = delete;

    // request — собрать кадр запроса (id — идентификатор запроса).
    static std::vector<uint8_t> request(NetworkCommand cmd, uint32_t id);

    // answer — собрать кадр ответа (id — эхо идентификатора запроса,
    // channel — текущий канал, source — откуда он взялся).
    static std::vector<uint8_t> answer(NetworkCommand cmd, uint32_t id, uint8_t channel, ChannelSource source);

private:
    // Шапка кадра: команда (1) + id (4).
    static std::vector<uint8_t> get_header(NetworkCommand cmd, uint32_t id);

    static std::vector<uint8_t> discoveryRequest(uint32_t id);
    static std::vector<uint8_t> registerRequest(uint32_t id);
    static std::vector<uint8_t> discoveryResponse(uint32_t id, uint8_t channel, ChannelSource source);
    static std::vector<uint8_t> registerResponse(uint32_t id);
};
