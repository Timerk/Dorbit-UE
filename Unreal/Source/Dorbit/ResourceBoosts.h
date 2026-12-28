#pragma once

#include "Cargo.h"
#include "FoundryBalance.h"
#include "Generators.h"

namespace DorbitFlight
{
// resource_boosts.gd at 8f50b76e. One reserve per group on the active hull.
// Timed reserves store seconds rounded up and the elapsed ticks in that
// second. This preserves the full two-billion-second range at 60 Hz.
enum BoostGroup : std::uint32_t { LaserBoost, RocketBoost, ShieldBoost, EngineBoost, BoostCount };
constexpr std::uint32_t boostUnits(std::size_t group) { return group < ShieldBoost ? 10 : 600; }

constexpr std::uint32_t boostPercent(std::size_t group, std::size_t resource)
{
    using namespace FoundryBalance;
    if (group >= BoostCount) return 0;
    switch (resource)
    {
    case Emberglass: return group < ShieldBoost ? 15 : 0;
    case Jadesteel: return group >= ShieldBoost ? 10 : 0;
    case Sunsteel: return group < ShieldBoost ? 30 : 20;
    case Violetite: return group < ShieldBoost ? 60 : group == ShieldBoost ? 40 : 0;
    default: return 0;
    }
}

struct BoostReserve
{
    std::uint32_t resource = 0, remaining = 0, elapsed = 0;

    bool valid(std::size_t group) const
    {
        if (!remaining) return !resource && !elapsed;
        return remaining <= ProfileLimit && boostPercent(group, resource) &&
            (group < ShieldBoost ? !elapsed : elapsed < 60);
    }

    bool operator==(const BoostReserve& other) const
    {
        return resource == other.resource && remaining == other.remaining && elapsed == other.elapsed;
    }

    void consume(std::uint32_t shots)
    {
        if (shots >= remaining) *this = {};
        else remaining -= shots;
    }

    bool tick()
    {
        if (!remaining || ++elapsed < 60) return false;
        elapsed = 0;
        if (--remaining) return false;
        resource = 0;
        return true;
    }
};

struct ResourceBoosts
{
    std::array<BoostReserve, BoostCount> groups{};

    bool valid(std::uint32_t revision) const
    {
        std::uint32_t active = 0;
        for (std::size_t i = 0; i < groups.size(); ++i)
        {
            if (!groups[i].valid(i)) return false;
            if (groups[i].remaining) ++active;
        }
        return active <= revision;
    }

    // Reserve increases require a station order or a verified utility refill.
    bool spentFrom(const ResourceBoosts& previous) const
    {
        for (std::size_t i = 0; i < groups.size(); ++i)
        {
            const auto& before = previous.groups[i];
            const auto& after = groups[i];
            if (after.remaining && (after.resource != before.resource || after.remaining > before.remaining ||
                (after.remaining == before.remaining && after.elapsed < before.elapsed))) return false;
        }
        return true;
    }

    double bonus(BoostGroup group) const { return boostPercent(group, groups[group].resource) / 100.; }

    GeneratorStats stats(GeneratorStats base) const
    {
        base.shield *= 1. + bonus(ShieldBoost);
        base.speed *= 1. + bonus(EngineBoost);
        base.boost *= 1. + bonus(EngineBoost);
        return base;
    }
};
static_assert(sizeof(ResourceBoosts) == 48);
}
