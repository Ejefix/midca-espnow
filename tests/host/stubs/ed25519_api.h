#pragma once
#include <cstddef>
#include <cstdint>

/*
 * Minimal host stub for the ed25519 component: NetworkCommandBuilder only needs
 * ed25519API::signature() to build RegisterRequest frames. The signature is
 * deterministic (byte i == i), so tests can verify the payload exactly.
 */
enum class Ed25519Result : uint8_t
{
    Ok = 0,
    BadArgument,
    SignatureMissing,
    SignatureInvalid
};

namespace ed25519API
{
    constexpr std::size_t mSignatureSize = 64;

    Ed25519Result signature(uint8_t out[mSignatureSize]);
    Ed25519Result verify(uint64_t deviceId, const uint8_t *signature);
} // namespace ed25519API
