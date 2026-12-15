#include "test_support.h"

#include "ed25519_api.h"
#include "esp_mac.h"
#include "espnow_api.h"
#include "espnow_result.h"
#include "manager_channel_scan.h"

#include <cstring>

void testConfig()
{
    // Recommended worker-task stacks and the whitelist limit.
    CHECK_EQ(espnowAPI::scanTaskStack, uint32_t{2048});
    CHECK_EQ(espnowAPI::registerTaskStack, uint32_t{2048});
    CHECK_EQ(espnowAPI::channelTaskStack, uint32_t{2048});
    CHECK_EQ(espnowAPI::max_whitelist, uint32_t{1000});

    CHECK(std::strcmp(espNowInitResultText(EspNowInitResult::Ok), "Ok") == 0);
    CHECK(std::strcmp(espNowInitResultText(EspNowInitResult::WhitelistSizeError), "WhitelistSizeError") == 0);
    CHECK(std::strcmp(espNowInitResultText(EspNowInitResult::StorageFailed), "StorageFailed") == 0);
    CHECK(std::strcmp(espNowInitResultText(EspNowInitResult::InitError), "InitError") == 0);
}

void testChannelScan()
{
    ManagerChannelScan scan;

    CHECK(!scan.isScan());
    CHECK(!scan.get_channel().second);

    scan.setScanAllowed(true);
    CHECK(scan.isScan());
    scan.setScanAllowed(false);
    CHECK(!scan.isScan());
    scan.setScanAllowed(true);

    manager_channel_scan entry{};
    entry.id = 1;
    entry.channel = 3;
    entry.wifi = false;
    scan.add(entry);
    CHECK(!scan.get_channel().second); // non-AP candidates are not selected

    manager_channel_scan ap1{};
    ap1.id = 2;
    ap1.channel = 7;
    ap1.wifi = true;
    scan.add(ap1);
    CHECK(scan.get_channel().second);
    CHECK_EQ(scan.get_channel().first, uint8_t{7});

    // Duplicate ID is ignored; the first AP entry wins.
    manager_channel_scan ap1dup{};
    ap1dup.id = 2;
    ap1dup.channel = 9;
    ap1dup.wifi = true;
    scan.add(ap1dup);

    manager_channel_scan ap2{};
    ap2.id = 3;
    ap2.channel = 11;
    ap2.wifi = true;
    scan.add(ap2);
    CHECK_EQ(scan.get_channel().first, uint8_t{7});

    scan.clear();
    CHECK(!scan.get_channel().second);
}

void testSignature()
{
    uint8_t mac[6]{};
    CHECK_EQ(esp_read_mac(mac, ESP_MAC_WIFI_STA), ESP_OK);

    uint64_t deviceId = 0;
    std::memcpy(&deviceId, mac, sizeof(mac));

    uint8_t signature[ed25519API::mSignatureSize]{};
    CHECK_EQ(static_cast<int>(ed25519API::signature(signature)), static_cast<int>(Ed25519Result::Ok));
    CHECK_EQ(static_cast<int>(ed25519API::verify(deviceId, signature)), static_cast<int>(Ed25519Result::Ok));

    // A different deviceId must be rejected.
    CHECK(ed25519API::verify(deviceId + 1u, signature) != Ed25519Result::Ok);

    // A corrupted signature must be rejected.
    uint8_t broken[ed25519API::mSignatureSize]{};
    std::memcpy(broken, signature, sizeof(broken));
    broken[0] ^= 0xFFu;
    CHECK(ed25519API::verify(deviceId, broken) != Ed25519Result::Ok);
}
