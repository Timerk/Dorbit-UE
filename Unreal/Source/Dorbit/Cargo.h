#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace DorbitFlight
{
// Dorbit 8f50b76e, cargo_resources.gd. In order: prometium, endurium,
// terbium, prometid, duranium. Sentinel rolls are inclusive per resource.
using Cargo = std::array<std::uint32_t, 5>;
constexpr Cargo SentinelMin{10, 6, 4, 2, 1}, SentinelMax{16, 10, 6, 4, 2};
constexpr Cargo SalePrices{10, 20, 40, 80, 160};
constexpr std::uint32_t WaymarkHold = 400, WaymarkSlots = 4;
constexpr std::uint32_t TernDamage = 65;
constexpr std::uint32_t ProfileLimit = 2000000000; // credits, shots, revision

// hunting_contracts.gd stores the accepted terms even across balance
// changes. The station revision that accepted a run is its per-pilot ID.
struct SentinelHunt
{
    std::uint32_t run = 0, progress = 0, required = 0, reward = 0, research = 0;
    bool valid(std::uint32_t revision) const
    {
        if (!run) return !progress && !required && !reward && !research;
        return run <= revision && required >= 1 && required <= 1000 && progress <= required &&
            reward >= 1 && reward <= ProfileLimit && research <= 1000;
    }
    void settle(std::uint32_t& balance, std::uint32_t& points)
    {
        if (!run || progress != required || balance > ProfileLimit - reward) return;
        balance += reward;
        points += research;
        if (points > 1000000) points = 1000000;
        *this = {};
    }
};

// The authority supplies its own inclusive integer RNG, once per resource.
template<class Roll>
inline Cargo rollSentinel(Roll&& roll)
{
    Cargo box{};
    for (std::size_t i = 0; i < box.size(); ++i)
        box[i] = roll(SentinelMin[i], SentinelMax[i]);
    return box;
}

inline std::uint64_t cargoUnits(const Cargo& cargo)
{
    std::uint64_t units = 0;
    for (auto quantity : cargo) units += quantity;
    return units;
}

inline std::uint64_t cargoValue(const Cargo& cargo)
{
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < cargo.size(); ++i)
        value += std::uint64_t(cargo[i]) * SalePrices[i];
    return value;
}

// A shared box retains excess units. Take the most valuable resources first.
inline std::uint32_t collectCargo(Cargo& hold, Cargo& box, std::uint32_t capacity = WaymarkHold)
{
    const auto used = cargoUnits(hold);
    if (used >= capacity || &hold == &box) return 0;
    const auto room = capacity - std::uint32_t(used);
    auto left = room;
    for (std::size_t i = box.size(); i-- > 0 && left;)
    {
        const auto taken = box[i] < left ? box[i] : left;
        hold[i] += taken;
        box[i] -= taken;
        left -= taken;
    }
    return room - left;
}
}
