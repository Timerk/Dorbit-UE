#pragma once

#include "Cargo.h"
#include "RocketWeapons.h"

namespace DorbitFlight
{
// Plain saved inventory, separate from cooldowns and reserved launcher rounds.
// Pulse I stays in the original profile field for old pilot records.
struct Armory
{
    std::array<std::uint32_t, 3> pulse{}; // Pulse II, III and reward-only IV
    RocketAmmo rockets = StarterRockets; // Kite I-IV, Rook S/H
    std::array<std::uint32_t, 2> owned{};
    std::uint32_t fitted = 0;

    static constexpr std::uint32_t BatchPrices[] = {50, 100};
    static constexpr std::uint32_t RackPrices[] = {500000, 1500000};
    bool valid(std::uint32_t revision) const
    {
        for (auto v : pulse) if (v > ProfileLimit) return false;
        for (auto v : rockets) if (v > ProfileLimit) return false;
        return fitted <= 2 && (!fitted || owned[fitted - 1]) &&
            std::uint64_t(owned[0]) + owned[1] + (fitted ? 1u : 0u) <= revision;
    }
    int capacity() const { return fitted == 1 ? 3 : fitted == 2 ? 5 : 0; }
};
}
