#include "test_runner.h"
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

void testNetworkCommandBuilder()
{
    // Command classification: requests are the first half, answers the second.
    CHECK(isRequest(NetworkCommand::DiscoveryRequest));
    CHECK(isRequest(NetworkCommand::RegisterRequest));
    CHECK(isRequest(NetworkCommand::WhitelistRequest));
    CHECK(isAnswer(NetworkCommand::DiscoveryResponse));
    CHECK(isAnswer(NetworkCommand::RegisterResponse));
    CHECK(isAnswer(NetworkCommand::WhitelistResponse));
    CHECK(!isRequest(NetworkCommand::DiscoveryResponse));
    CHECK(!isRequest(NetworkCommand::WhitelistResponse));
    CHECK(!isAnswer(NetworkCommand::RegisterRequest));
    CHECK(!isAnswer(NetworkCommand::WhitelistRequest));

    // DiscoveryRequest: command (1) + id (4, little-endian). No payload.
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
    CHECK_EQ(registration.size(), size_t{5 + 64});
    CHECK_EQ(registration[0], uint8_t{2});
    CHECK_EQ(readId(registration), 0xA1B2C3D4u);
    for (size_t i = 0; i < 64; ++i)
    {
        CHECK_EQ(registration[5 + i], static_cast<uint8_t>(i));
    }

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

    // RegisterResponse: command (4) + id (4). Channel/source are not encoded.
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

    // Unknown command values (0 and 0xFF) are rejected too.
    CHECK(NetworkCommandBuilder::request(static_cast<NetworkCommand>(0), 1).empty());
    CHECK(NetworkCommandBuilder::answer(static_cast<NetworkCommand>(0), 1, 7, ChannelSource::Default).empty());
    CHECK(NetworkCommandBuilder::request(static_cast<NetworkCommand>(0xFF), 1).empty());
    CHECK(NetworkCommandBuilder::answer(static_cast<NetworkCommand>(0xFF), 1, 7, ChannelSource::Default).empty());

    // WhitelistRequest: command (5) + id (4); no payload/signature.
    auto whitelistRequest = NetworkCommandBuilder::request(NetworkCommand::WhitelistRequest, 0x55667788u);
    CHECK_EQ(whitelistRequest.size(), size_t{5});
    CHECK_EQ(whitelistRequest[0], uint8_t{5});
    CHECK_EQ(readId(whitelistRequest), 0x55667788u);

    // WhitelistResponse: cmd(6) + id(4) + up to 20 non-zero MACs (8 bytes each).
    uint64_t entries[NetworkCommandBuilder::mWhitelistBatchEntries]{};
    entries[0] = 0x1122334455667788ULL;
    entries[1] = 0xAABBCCDDEEFF0011ULL;
    auto whitelistReply = NetworkCommandBuilder::whitelistResponse(0x0A0B0C0Du, entries);
    CHECK_EQ(whitelistReply.size(), size_t{5 + 2 * 8});
    CHECK_EQ(whitelistReply[0], uint8_t{6});
    CHECK_EQ(readId(whitelistReply), 0x0A0B0C0Du);
    uint64_t entry0 = 0;
    uint64_t entry1 = 0;
    std::memcpy(&entry0, whitelistReply.data() + 5, sizeof(entry0));
    std::memcpy(&entry1, whitelistReply.data() + 13, sizeof(entry1));
    CHECK_EQ(entry0, 0x1122334455667788ULL);
    CHECK_EQ(entry1, 0xAABBCCDDEEFF0011ULL);

    // Zero entries are skipped; a full batch carries all 20 MACs.
    uint64_t sparse[NetworkCommandBuilder::mWhitelistBatchEntries]{};
    sparse[0] = 0x0102030405060708ULL;
    sparse[7] = 0x1112131415161718ULL;
    auto sparseReply = NetworkCommandBuilder::whitelistResponse(7, sparse);
    CHECK_EQ(sparseReply.size(), size_t{5 + 2 * 8});
    CHECK_EQ(readId(sparseReply), 7u);

    uint64_t full[NetworkCommandBuilder::mWhitelistBatchEntries]{};
    for (size_t i = 0; i < NetworkCommandBuilder::mWhitelistBatchEntries; ++i)
    {
        full[i] = i + 1;
    }
    auto fullReply = NetworkCommandBuilder::whitelistResponse(9, full);
    CHECK_EQ(fullReply.size(), size_t{5 + 20 * 8});
    uint64_t lastEntry = 0;
    std::memcpy(&lastEntry, fullReply.data() + 5 + 19 * 8, sizeof(lastEntry));
    CHECK_EQ(lastEntry, uint64_t{20});

    // id == 0 and an all-zero list produce no frame.
    uint64_t empty[NetworkCommandBuilder::mWhitelistBatchEntries]{};
    CHECK(NetworkCommandBuilder::whitelistResponse(0, entries).empty());
    CHECK(NetworkCommandBuilder::whitelistResponse(1, empty).empty());
}
