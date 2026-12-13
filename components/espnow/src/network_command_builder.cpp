#include "network_command_builder.h"
#include <cstring>
#include <cstdio>
#include "ed25519_api.h"

std::vector<uint8_t> NetworkCommandBuilder::request(NetworkCommand cmd, uint32_t id)
{
    if (!isRequest(cmd)) // Запрос должен быть из верхней половины
    {
        return {};
    }

    switch (cmd)
    {
    case NetworkCommand::DiscoveryRequest:
        return discoveryRequest(id);
    case NetworkCommand::RegisterRequest:
        return registerRequest(id);
    default:
        return {};
    }
}

std::vector<uint8_t> NetworkCommandBuilder::answer(NetworkCommand cmd, uint32_t id, uint8_t channel, ChannelSource source)
{
    if (!isAnswer(cmd)) // Ответ должен быть из нижней половины
    {
        return {};
    }

    switch (cmd)
    {
    case NetworkCommand::DiscoveryResponse:
        return discoveryResponse(id, channel, source);
    case NetworkCommand::RegisterResponse:
        return registerResponse(id);
    default:
        return {};
    }
}

std::vector<uint8_t> NetworkCommandBuilder::get_header(NetworkCommand cmd, uint32_t id)
{
    std::vector<uint8_t> data;
    data.reserve(sizeof(uint8_t) + sizeof(id));

    data.push_back(static_cast<uint8_t>(cmd)); // Команда

    const auto *bytes = reinterpret_cast<const uint8_t *>(&id); // Байты ID
    data.insert(data.end(), bytes, bytes + sizeof(id));

    return data;
}

std::vector<uint8_t> NetworkCommandBuilder::discoveryRequest(uint32_t id) // Запрос обнаружения
{
    return get_header(NetworkCommand::DiscoveryRequest, id);
}

std::vector<uint8_t> NetworkCommandBuilder::registerRequest(uint32_t id) // Запрос регистрации
{
    uint8_t signature[64]; 
    if (ed25519API::signature(signature) != Ed25519Result::Ok)
    {
        return {};
    }

    std::vector<uint8_t> data = get_header(NetworkCommand::RegisterRequest, id); // Шапка
    data.reserve(data.size() + 64);
    data.insert(data.end(), signature, signature + 64); // Подпись Ed25519

    return data;
}

std::vector<uint8_t> NetworkCommandBuilder::discoveryResponse(uint32_t id, uint8_t channel, ChannelSource source) // Ответ обнаружения
{
    std::vector<uint8_t> data = get_header(NetworkCommand::DiscoveryResponse, id); // Шапка
    data.push_back(channel);                          // Канал
    data.push_back(static_cast<uint8_t>(source));     // Откуда канал: по умолчанию или от AP
    return data;
}

std::vector<uint8_t> NetworkCommandBuilder::registerResponse(uint32_t id) // Ответ регистрации
{
    return get_header(NetworkCommand::RegisterResponse, id);
}
