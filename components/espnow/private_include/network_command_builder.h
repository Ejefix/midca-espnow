#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

/*
 * NetworkCommand — network protocol commands.
 *
 * Requests and responses keep their original wire values: 1, 2, 5 are requests,
 * 3, 4, 6 are responses. isRequest()/isAnswer() classify explicitly, so a
 * response is never taken for a request.
 */
enum class NetworkCommand : uint8_t
{
    // ---------------- requests ----------------
    DiscoveryRequest = 1, // who is nearby?
    RegisterRequest = 2,  // device registration (with signature)
    WhitelistRequest = 5, // "send me your whitelist" (with signature)

    // ---------------- responses ----------------
    DiscoveryResponse = 3, // response to DiscoveryRequest
    RegisterResponse = 4,  // response to RegisterRequest
    WhitelistResponse = 6  // one chunk of the whitelist (with signature)
};

// isRequest / isAnswer — which half the command belongs to.
inline constexpr bool isRequest(NetworkCommand cmd)
{
    return (cmd == NetworkCommand::DiscoveryRequest) ||
           (cmd == NetworkCommand::RegisterRequest) ||
           (cmd == NetworkCommand::WhitelistRequest);
}

inline constexpr bool isAnswer(NetworkCommand cmd)
{
    return (cmd == NetworkCommand::DiscoveryResponse) ||
           (cmd == NetworkCommand::RegisterResponse) ||
           (cmd == NetworkCommand::WhitelistResponse);
}

/*
 * ChannelSource — channel source.
 *
 * Default     — own default channel, Wi-Fi is not connected (audio board);
 * AccessPoint — channel assigned by the router the device connected to.
 */
enum class ChannelSource : uint8_t
{
    Default = 0,
    AccessPoint = 1
};

/*
 * NetworkCommandBuilder — frame builder.
 *
 * Utility class: no instance is needed, all functions are static. It only builds
 * frame bytes — the state (id, whitelist, link) lives
 * in ManagerEspNow.
 */
class NetworkCommandBuilder
{
public:
    NetworkCommandBuilder() = delete;

    // Maximum number of MACs in one WhitelistResponse frame (20 × 8 = 160 bytes).
    static constexpr size_t mWhitelistBatchEntries = 20;

    // request — build a request frame (id — request identifier).
    static std::vector<uint8_t> request(NetworkCommand cmd, uint32_t id);

    // answer — build a response frame (id — echo of the request identifier,
    // channel — current channel, source — where it came from).
    static std::vector<uint8_t> answer(NetworkCommand cmd, uint32_t id, uint8_t channel, ChannelSource source);

    /*
     * whitelistResponse — one chunk of our whitelist:
     *   header (cmd + id) + chunkIndex + chunkCount + count + count×uint64 + signature.
     */
    static std::vector<uint8_t> whitelistResponse(uint32_t id,
                                                  const uint64_t list[mWhitelistBatchEntries]);

    // whitelistRequest — "give me your whitelist": header + device signature.
    static std::vector<uint8_t> whitelistRequest(uint32_t id);
private:
    
    // Frame header: command (1) + id (4).
    static std::vector<uint8_t> get_header(NetworkCommand cmd, uint32_t id);

    static std::vector<uint8_t> discoveryRequest(uint32_t id);
    static std::vector<uint8_t> registerRequest(uint32_t id);
    static std::vector<uint8_t> discoveryResponse(uint32_t id, uint8_t channel, ChannelSource source);
    static std::vector<uint8_t> registerResponse(uint32_t id);
};
