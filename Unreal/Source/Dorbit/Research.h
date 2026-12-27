#pragma once

#include "Cargo.h"
#include "FoundryRules.h"

namespace DorbitFlight
{
// Dorbit 8f50b76e research.gd. Rows unlock left to right. Values
// are cumulative at each rank, in whole percentages or flat hull.
enum class Skill : std::uint32_t
{
    Plating, Capacitors, Repairs, Harmonics, Armor,
    Compression, Salvage, Bounty, Targeting, Guidance, Warheads
};

struct SkillSpec
{
    const char* name;
    const char* effect;
    std::array<std::uint32_t, 6> values;
};
inline constexpr std::array<SkillSpec, 11> SkillCatalog{{
    {"Reinforced Plating", "hull", {0,5000,10000,15000,25000,50000}},
    {"Shield Capacitors", "percent shield", {0,4,8,12,18,25}},
    {"Field Repairs", "percent robot speed", {0,5,10,15,20,30}},
    {"Shield Harmonics", "percent absorption", {0,2,4,6,8,12}},
    {"Composite Armor", "hull", {0,5000,10000,15000,25000,50000}},
    {"Cargo Compression", "percent hold space", {0,4,8,12,16,25}},
    {"Salvage Drones", "percent box contents", {0,2,6,10,15,20}},
    {"Bounty Claims", "percent kill credits", {0,4,8,12,18,25}},
    {"Xeno Targeting", "percent laser damage", {0,2,4,6,8,12}},
    {"Guidance Systems", "percent rocket accuracy", {0,1,2,4,6,10}},
    {"Warhead Tuning", "percent rocket damage", {0,2,4,6,8,15}}
}};

struct SkillCost { std::uint32_t alloy, sun, violet; };
inline constexpr SkillCost ResearchCosts[] = {
    {50,0,0}, {100,10,0}, {0,25,0}, {0,50,2}, {0,80,5}
};

enum class ResearchResult { Ok, Unknown, MaxLevel, Locked, Full, NeedPoint, NeedStock, Empty, Expensive, HoldFull };

struct Research
{
    std::array<std::uint8_t, SkillCatalog.size()> levels{};
    std::uint8_t resets = 0;

    static bool first(std::size_t i) { return !i || i == 5 || i == 8; }
    std::uint32_t spent() const
    {
        std::uint32_t result = 0;
        for (auto v : levels) result += v;
        return result;
    }
    bool valid() const
    {
        if (resets > 64 || spent() > 30) return false;
        for (std::size_t i = 0; i < levels.size(); ++i)
            if (levels[i] > 5 || (levels[i] && !first(i) && levels[i-1] < 5)) return false;
        return true;
    }
    std::uint32_t bonus(Skill skill) const
    {
        const auto i = std::size_t(skill);
        return i < levels.size() && levels[i] <= 5 ? SkillCatalog[i].values[levels[i]] : 0;
    }
    std::uint32_t hold() const { return WaymarkHold * (100 + bonus(Skill::Compression)) / 100; }
    double hull() const { return 116000. + bonus(Skill::Plating) + bonus(Skill::Armor); }
    double shield() const { return 1000. + 10. * bonus(Skill::Capacitors); }
    std::uint32_t price() const { return resets >= 15 ? ProfileLimit : 100000u << resets; }

    ResearchResult learn(std::size_t i, std::uint32_t& points, FoundryStock& stock)
    {
        using R = ResearchResult;
        if (i >= levels.size()) return R::Unknown;
        if (levels[i] >= 5) return R::MaxLevel;
        if (!first(i) && levels[i-1] < 5) return R::Locked;
        if (spent() >= 30) return R::Full;
        if (!points) return R::NeedPoint;
        const auto cost = ResearchCosts[levels[i]];
        if (stock[3] < cost.alloy || stock[4] < cost.alloy || stock[6] < cost.sun || stock[7] < cost.violet)
            return R::NeedStock;
        stock[3] -= cost.alloy;
        stock[4] -= cost.alloy;
        stock[6] -= cost.sun;
        stock[7] -= cost.violet;
        --points;
        ++levels[i];
        return R::Ok;
    }

    ResearchResult reset(std::uint32_t& points, std::uint32_t& wallet, const Cargo& cargo)
    {
        using R = ResearchResult;
        if (!spent()) return R::Empty;
        if (wallet < price()) return R::Expensive;
        if (cargoUnits(cargo) > WaymarkHold) return R::HoldFull;
        wallet -= price();
        points = (std::min)(1000000u, points + spent());
        levels = {};
        if (resets < 64) ++resets;
        return R::Ok;
    }
};
static_assert(sizeof(Research) == 12 && std::is_trivially_copyable<Research>::value);
}
