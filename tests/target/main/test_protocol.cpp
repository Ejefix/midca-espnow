#include "test_support.h"

#include "ed25519_api.h"
#include "network_command_builder.h"

#include <cstring>
#include <vector>

namespace
{
    uint32_t readId(const std::vector<uint8_t> &frame)
    {
        uint32_t id = 0;
        if (frame.size() >= 5)
        {
            std::memcpy(&id, frame.data() + 1, sizeof(id));
        }
        return id;
    }
} // namespace

void testProtocol()
{
    // Command classification: requests are the first half, answers the second.
    CHECK(isRequest(NetworkCommand::DiscoveryRequest));
    CHECK(isRequest(NetworkCommand::RegisterRequest));
    CHECK(isAnswer(NetworkCommand::DiscoveryResponse));
    CHECK(isAnswer(NetworkCommand::RegisterResponse));
    CHECK(!isRequest(NetworkCommand::DiscoveryResponse));
    CHECK(!isAnswer(NetworkCommand::RegisterRequest));

    // DiscoveryRequest: command (1) + id (4, little-endian), no payload.
    auto discovery = NetworkCommandBuilder::request(NetworkCommand::DiscoveryRequest, 0x11223344u);
    CHECK_EQ(discovery.size(), size_t{5});
    CHECK_EQ(discovery[0], uint8_t{1});
    CHECK_EQ(discovery[1], uint8_t{0x44});
    CHECK_EQ(discovery[2], uint8_t{0x33});
    CHECK_EQ(discovery[3], uint8_t{0x22});
    CHECK_EQ(discovery[4], uint8_t{0x11});
    CHECK_EQ(readId(discovery), 0x11223344u);

    // RegisterRequest: command (2) + id (4) + 64-byte manufacturer signature.
    auto registration = NetworkCommandBuilder::request(NetworkCommand::RegisterRequest, 0xA1B2C3D4u);
    CHECK_EQ(registration.size(), size_t{69});
    CHECK_EQ(registration[0], uint8_t{2});
    CHECK_EQ(readId(registration), 0xA1B2C3D4u);

    uint8_t signature[ed25519API::mSignatureSize]{};
    CHECK_EQ(static_cast<int>(ed25519API::signature(signature)), static_cast<int>(Ed25519Result::Ok));
    CHECK(std::memcmp(registration.data() + 5, signature, sizeof(signature)) == 0);

    // DiscoveryResponse: command (3) + id (4) + channel (1) + source (1).
    auto discoveryReply = NetworkCommandBuilder::answer(
        NetworkCommand::DiscoveryResponse, 0x01020304u, 7, ChannelSource::AccessPoint);
    CHECK_EQ(discoveryReply.size(), size_t{7});
    CHECK_EQ(discoveryReply[0], uint8_t{3});
    CHECK_EQ(readId(discoveryReply), 0x01020304u);
    CHECK_EQ(discoveryReply[5], uint8_t{7});
    CHECK_EQ(discoveryReply[6], uint8_t{1});

    auto defaultReply = NetworkCommandBuilder::answer(
        NetworkCommand::DiscoveryResponse, 0x01020304u, 11, ChannelSource::Default);
    CHECK_EQ(defaultReply.size(), size_t{7});
    CHECK_EQ(defaultReply[5], uint8_t{11});
    CHECK_EQ(defaultReply[6], uint8_t{0});

    // RegisterResponse: command (4) + id (4); channel/source are not encoded.
    auto registerReply = NetworkCommandBuilder::answer(
        NetworkCommand::RegisterResponse, 0xDEADBEEFu, 7, ChannelSource::AccessPoint);
    CHECK_EQ(registerReply.size(), size_t{5});
    CHECK_EQ(registerReply[0], uint8_t{4});
    CHECK_EQ(readId(registerReply), 0xDEADBEEFu);

    // Wrong half of the command range is rejected.
    CHECK(NetworkCommandBuilder::request(NetworkCommand::DiscoveryResponse, 1).empty());
    CHECK(NetworkCommandBuilder::request(NetworkCommand::RegisterResponse, 1).empty());
    CHECK(NetworkCommandBuilder::answer(NetworkCommand::DiscoveryRequest, 1, 7, ChannelSource::Default).empty());
    CHECK(NetworkCommandBuilder::answer(NetworkCommand::RegisterRequest, 1, 7, ChannelSource::Default).empty());

    // Unknown command values are rejected too.
    CHECK(NetworkCommandBuilder::request(static_cast<NetworkCommand>(0), 1).empty());
    CHECK(NetworkCommandBuilder::answer(static_cast<NetworkCommand>(0), 1, 7, ChannelSource::Default).empty());
    CHECK(NetworkCommandBuilder::request(static_cast<NetworkCommand>(0xFF), 1).empty());
    CHECK(NetworkCommandBuilder::answer(static_cast<NetworkCommand>(0xFF), 1, 7, ChannelSource::Default).empty());

    // Whitelist sync classification and frames.
    CHECK(isRequest(NetworkCommand::WhitelistRequest));
    CHECK(isAnswer(NetworkCommand::WhitelistResponse));
    CHECK(!isRequest(NetworkCommand::WhitelistResponse));
    CHECK(!isAnswer(NetworkCommand::WhitelistRequest));

    auto whitelistRequest = NetworkCommandBuilder::request(NetworkCommand::WhitelistRequest, 0x55667788u);
    CHECK_EQ(whitelistRequest.size(), size_t{5});
    CHECK_EQ(whitelistRequest[0], uint8_t{5});
    CHECK_EQ(readId(whitelistRequest), 0x55667788u);

    CHECK_EQ(NetworkCommandBuilder::mWhitelistBatchEntries, size_t{150});
    std::vector<uint64_t> entries{0x1122334455667788ULL, 0xAABBCCDDEEFF0011ULL};
    auto whitelistReply = NetworkCommandBuilder::whitelistResponse(0x0A0B0C0Du, entries, 0, entries.size());
    CHECK_EQ(whitelistReply.size(), size_t{5 + 2 * 8});
    CHECK_EQ(whitelistReply[0], uint8_t{6});
    CHECK_EQ(readId(whitelistReply), 0x0A0B0C0Du);
    uint64_t entry0 = 0;
    uint64_t entry1 = 0;
    std::memcpy(&entry0, whitelistReply.data() + 5, sizeof(entry0));
    std::memcpy(&entry1, whitelistReply.data() + 13, sizeof(entry1));
    CHECK_EQ(entry0, 0x1122334455667788ULL);
    CHECK_EQ(entry1, 0xAABBCCDDEEFF0011ULL);

    std::vector<uint64_t> empty;
    CHECK(NetworkCommandBuilder::whitelistResponse(0, entries, 0, entries.size()).empty());
    CHECK(NetworkCommandBuilder::whitelistResponse(1, empty, 0, 0).empty());
    CHECK(NetworkCommandBuilder::whitelistResponse(1, entries, 0, entries.size() + 1).empty());
}
