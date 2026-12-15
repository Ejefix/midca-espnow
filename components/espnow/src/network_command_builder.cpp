#include "network_command_builder.h"
#include <cstring>
#include <cstdio>
#include "ed25519_api.h"

std::vector<uint8_t> NetworkCommandBuilder::request(NetworkCommand cmd, uint32_t id)
{
    if (!isRequest(cmd)) // A request must come from the upper half
    {
        return {};
    }

    switch (cmd)
    {
    case NetworkCommand::DiscoveryRequest:
        return discoveryRequest(id);
    case NetworkCommand::RegisterRequest:
        return registerRequest(id);
    case NetworkCommand::WhitelistRequest:
        return whitelistRequest(id);
    default:
        return {};
    }
}

std::vector<uint8_t> NetworkCommandBuilder::answer(NetworkCommand cmd, uint32_t id, uint8_t channel, ChannelSource source)
{
    if (!isAnswer(cmd)) // An answer must come from the lower half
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

    data.push_back(static_cast<uint8_t>(cmd)); // Command

    const auto *bytes = reinterpret_cast<const uint8_t *>(&id); // ID bytes
    data.insert(data.end(), bytes, bytes + sizeof(id));

    return data;
}

std::vector<uint8_t> NetworkCommandBuilder::discoveryRequest(uint32_t id) // Discovery request
{
    return get_header(NetworkCommand::DiscoveryRequest, id);
}

std::vector<uint8_t> NetworkCommandBuilder::registerRequest(uint32_t id) // Registration request
{
    uint8_t signature[64];
    if (ed25519API::signature(signature) != Ed25519Result::Ok)
    {
        return {};
    }

    std::vector<uint8_t> data = get_header(NetworkCommand::RegisterRequest, id); // Header
    data.reserve(data.size() + 64);
    data.insert(data.end(), signature, signature + 64); // Ed25519 signature

    return data;
}

std::vector<uint8_t> NetworkCommandBuilder::discoveryResponse(uint32_t id, uint8_t channel, ChannelSource source) // Discovery response
{
    std::vector<uint8_t> data = get_header(NetworkCommand::DiscoveryResponse, id); // Header
    data.push_back(channel);                                                       // Channel
    data.push_back(static_cast<uint8_t>(source));                                  // Where the channel came from: default or from the AP
    return data;
}

std::vector<uint8_t> NetworkCommandBuilder::registerResponse(uint32_t id) // Registration response
{
    return get_header(NetworkCommand::RegisterResponse, id);
}

std::vector<uint8_t> NetworkCommandBuilder::whitelistRequest(uint32_t id) // "Give me your whitelist"
{
    return get_header(NetworkCommand::WhitelistRequest, id);
}

std::vector<uint8_t> NetworkCommandBuilder::whitelistResponse(
    uint32_t id, const std::vector<uint64_t> &list, size_t offset, size_t count)
{
    if (id == 0) // Reject a request without an identifier
    {
        return {};
    }
    if ((count == 0) || (count > mWhitelistBatchEntries) ||
        (offset > list.size()) || (count > (list.size() - offset)))
    {
        return {};
    }

    std::vector<uint8_t> data = get_header(NetworkCommand::WhitelistResponse, id);
    data.reserve(data.size() + count * sizeof(uint64_t));
    bool ok{false};
    for (size_t i = 0; i < count; ++i)
    {
        const uint64_t mac = list[offset + i];
        if (mac == 0)
        {
            continue;
        }
        ok = true;
        const auto *bytes = reinterpret_cast<const uint8_t *>(&mac);
        data.insert(data.end(), bytes, bytes + sizeof(uint64_t));
    }
    if (!ok)
    {
        return {};
    }
    return data;
}
