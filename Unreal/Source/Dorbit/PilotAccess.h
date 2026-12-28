#pragma once

#include "FlightCore.h"
#include <array>
#include <string_view>

namespace DorbitFlight::PilotAccess
{
// Fixed little-endian records, separate from the private test Input protocol.
using Digest = std::array<unsigned char, 32>;
constexpr int TimeoutSeconds = 5;

struct Challenge
{
    std::uint32_t magic = 0x31434c50, version = Version; // PLC1
    Digest nonce{};
};

struct Response
{
    std::uint32_t magic = 0x31524c50, version = Version; // PLR1
    char id[32]{}; // ASCII, zero padded
    Digest proof{};
};
static_assert(sizeof(Challenge) == 40 && sizeof(Response) == 72);

inline bool validId(std::string_view id)
{
    return !id.empty() && id.size() <= 32 &&
        id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") == id.npos;
}

inline bool validHex(std::string_view value)
{
    return value.size() == 64 && value.find_first_not_of("0123456789abcdef") == value.npos;
}

struct Credential
{
    char id[32]{};
    Digest verifier{};
};
}
