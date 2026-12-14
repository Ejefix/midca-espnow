#include "ed25519_api.h"

namespace ed25519API
{
    Ed25519Result signature(uint8_t out[mSignatureSize])
    {
        if (out == nullptr)
        {
            return Ed25519Result::BadArgument;
        }

        for (std::size_t i = 0; i < mSignatureSize; ++i)
        {
            out[i] = static_cast<uint8_t>(i);
        }
        return Ed25519Result::Ok;
    }

    Ed25519Result verify(uint64_t deviceId, const uint8_t *signature)
    {
        if ((deviceId == 0) || (signature == nullptr))
        {
            return Ed25519Result::BadArgument;
        }

        for (std::size_t i = 0; i < mSignatureSize; ++i)
        {
            if (signature[i] != static_cast<uint8_t>(i))
            {
                return Ed25519Result::SignatureInvalid;
            }
        }
        return Ed25519Result::Ok;
    }
} // namespace ed25519API
