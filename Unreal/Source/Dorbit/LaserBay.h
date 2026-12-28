#pragma once

#include "Cargo.h"
#include "ResourceBoosts.h"
#include <type_traits>

namespace DorbitFlight
{
// Slots follow the natural fitting order. Zero is empty, one through five
// are the equipment.gd Tern models. Tern V comes only from gate rewards.
struct LaserSpec
{
    const char* name;
    std::uint32_t price;
    double damage, alienBonus;
};
inline constexpr std::array<LaserSpec, 5> LaserCatalog{{
    {"Tern I", 10000, 65., 0.}, {"Tern II", 40000, 70., 0.},
    {"Tern III", 500000, 140., 0.}, {"Tern IV", 1000000, 175., .15},
    {"Tern V", 0, 200., 0.}
}};

struct LaserBay
{
    // The existing profile prefix holds the Tern I counts.
    std::array<std::uint32_t, 4> owned{};
    std::array<std::uint32_t, WaymarkSlots> slots{1};

    std::uint32_t count(std::uint32_t model) const
    {
        std::uint32_t total = 0;
        for (auto item : slots) if (item == model) ++total;
        return total;
    }
    std::uint32_t installed() const { return WaymarkSlots - count(0); }
    bool valid(std::uint32_t starterTotal, std::uint32_t starterFitted, std::uint32_t revision) const
    {
        if (count(1) != starterFitted || starterFitted > starterTotal) return false;
        // A stored starter may be traded away. Its removal and transfer
        // each cost a revision, just as acquiring an extra unit does.
        std::uint64_t required = starterTotal ? starterTotal - 1 : 1;
        for (std::uint32_t i = 0; i < owned.size(); ++i)
        {
            if (count(i + 2) > owned[i]) return false;
            required += owned[i];
        }
        // Every non-starter slot needed a fit. The first slot originally
        // held the free laser, so replacing it also required removal.
        if (slots[0] != 1) ++required;
        for (std::size_t i = 0; i < slots.size(); ++i)
        {
            if (slots[i] > LaserCatalog.size()) return false;
            if (slots[i] && (i || slots[i] != 1)) ++required;
        }
        return required <= revision;
    }
    template<std::size_t N>
    static double damage(const std::array<std::uint32_t, N>& fitting, std::uint32_t targeting,
        const ResourceBoosts& boosts = {}, const std::array<std::uint8_t, N>& grades = {})
    {
        double total = 0.;
        auto enhanced = boosts.groups[LaserBoost].remaining;
        for (std::size_t i = 0; i < N; ++i)
        {
            const auto item = fitting[i];
            if (!item || item > LaserCatalog.size()) continue;
            const auto& spec = LaserCatalog[item - 1];
            const auto grade = grades[i];
            const double power = grade <= 10 ? .004 * grade : 0.;
            const double hunter = grade > 10 ? .006 * (grade - 10) : 0.;
            const double base = spec.damage * (1. + power) * (1. + spec.alienBonus + hunter + .01 * targeting);
            total += base * (enhanced ? 1. + boosts.bonus(LaserBoost) : 1.);
            if (enhanced) --enhanced;
        }
        return total;
    }
    double damage(std::uint32_t targeting, const ResourceBoosts& boosts = {}) const
    {
        return damage(slots, targeting, boosts);
    }
};
static_assert(sizeof(LaserBay) == 32 && std::is_trivially_copyable<LaserBay>::value);
}
