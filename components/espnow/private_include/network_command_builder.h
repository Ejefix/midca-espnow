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

    // Maximum number of MACs in one WhitelistResponse frame (150 × 8 = 1200 bytes;
    // with the 5-byte header = 1205 bytes, fits into ESP-NOW v2's 1470-byte payload).
    static constexpr size_t mWhitelistBatchEntries = 150;

    // request — build a request frame (id — request identifier).
    static std::vector<uint8_t> request(NetworkCommand cmd, uint32_t id);

    // answer — build a response frame (id — echo of the request identifier,
    // channel — current channel, source — where it came from).
    static std::vector<uint8_t> answer(NetworkCommand cmd, uint32_t id, uint8_t channel, ChannelSource source);

    /*
     * whitelistResponse — one frame from a slice of the whitelist vector:
     *   header (cmd + id) + count × uint64 (MACs).
     * list is the whole vector; [offset, offset + count) is the part to send.
     * The builder does not care how large list is — the caller controls the batch
     * size (up to mWhitelistBatchEntries) and passes the slice by reference, so no
     * temporary array/vector is allocated.
     */
    static std::vector<uint8_t> whitelistResponse(uint32_t id,
                                                  const std::vector<uint64_t> &list,
                                                  size_t offset,
                                                  size_t count);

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
