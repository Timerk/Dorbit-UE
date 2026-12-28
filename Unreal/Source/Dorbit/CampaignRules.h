#pragma once

#include "CampaignState.h"
#include "SectorRoutes.h"
#include "FoundryRules.h"
#include <algorithm>

namespace DorbitFlight::Campaign
{
// Ship coordinates are local to the current sector, in the same frame as
// FlightCore's Map One. Do not add the Godot shared-world 15 km map offset.
inline constexpr Vector flightPoint(Point p)
{
    return SectorRoutes::local(p.x, p.y, p.z);
}

struct Target
{
    const Mission* mission = nullptr;
    Vector position{};
    double radius = 0; // centimetres
};

inline Target site(State state, int map, double tick = 0.)
{
    const auto* m = state.current();
    if (!m || map != m->map || !m->site.radius) return {};
    auto point = m->site.path[state.progress];
    if (m->site.drift)
    {
        const double phase = tick * 0.18 * TickSeconds;
        point.x += 108. * std::cos(phase);
        point.y += 108. * std::sin(phase);
    }
    return {m, flightPoint(point), 100. * m->site.radius};
}

inline bool facing(const Ship& ship, Point point, double degrees)
{
    const Vector offset = flightPoint(point) - ship.position();
    return offset.squared() > 0. && rotate(ship, {1, 0, 0}).dot(offset) >=
        std::cos(degrees * Radians) * std::sqrt(offset.squared());
}

inline Channel channel(const Ship& ship)
{
    if (facing(ship, Hubs[LastLight], 20.)) return Channel::Private;
    if (facing(ship, ReturnGate, 20.)) return Channel::Public;
    return Channel::Unset;
}

// The authority and the owner can sample the same target. shotCooldown is
// the laser cooldown, distinct from the Waymark's evasive burst cooldown.
inline bool onSite(const Target& target, int map, const Ship& ship, double shotCooldown)
{
    if (!target.mission || target.mission->map != map || ship.rescue ||
        !((ship.position() - target.position).squared() <= target.radius * target.radius)) return false;
    const auto& s = target.mission->site;
    const double speed = std::sqrt(ship.velocity().squared());
    if (s.speed && !(speed >= 100. * s.speed)) return false;
    if (s.choice && channel(ship) == Channel::Unset) return false;
    if (s.quiet && !(speed <= 300. && shotCooldown <= 0.)) return false;
    return !s.align || facing(ship, Hubs[map], 12.);
}

// For the encounter authority to dispatch the authored wave. It owns live
// slots, per-account deduplication and protection zones, not the pilot save.
inline bool approaching(const Target& target, int map, const Ship& ship, bool protectedZone)
{
    return target.mission && target.mission->map == map && target.mission->site.intercept &&
        !protectedZone && !ship.rescue && !ship.docked &&
        (ship.position() - target.position).squared() <= 15000. * 15000.;
}

// Scout waves are keyed by both step and saved kill count. The encounter
// owns the shared slot, deployment delay and retry after an obstructed spawn.
inline bool scoutHunt(State state, int map, const Ship& ship)
{
    const auto* m = state.current();
    return m && m->type == Type::Kill && std::string_view(m->kind) == "Scout" &&
        map == 0 && !ship.rescue && !ship.docked && !ship.cruising && !protectedOnMapOne(ship.position());
}

inline bool carryingSpores(State state, int map, const Ship& ship)
{
    constexpr int collars = index("pressure_test"), quarantine = index("yellow_flag");
    return map == LastLight && !ship.rescue && state.valid() &&
        (state.step == quarantine || (state.step == collars && state.progress));
}

// Per session only. Clear on disconnect. A lost lock never writes a profile.
struct Scan
{
    std::uint64_t lastTick = 0;
    std::uint16_t ticks = 0;
    std::uint8_t step = 0;
    Channel channel = Channel::Unset;

    double seconds() const { return ticks * TickSeconds; }
};

enum class Result { Ok, Inactive, WrongChapter, OutOfService, NeedCargo, WalletFull, NeedFoundry };

// Bind to the caller's staged profile. Commit progress and all economic
// effects in the same write as the underlying transaction. Events below are
// facts from the authority, never commands or quantities supplied by a client.
struct Ledger
{
    State& state;
    std::uint32_t &credits, &points;
    Cargo& cargo;
    Foundry& foundry;

    bool kill(int map, std::string_view kind)
    {
        const auto* m = state.current();
        return m && m->type == Type::Kill && (m->map < 0 || m->map == map) &&
            kind == m->kind && count(*m, 1);
    }

    bool collect(std::uint32_t freshUnits)
    {
        const auto* m = state.current();
        return m && m->type == Type::Collect && freshUnits && count(*m, freshUnits);
    }

    // Poll active hunts too, since a pilot may accept one before Standing Orders.
    bool contract(bool active)
    {
        const auto* m = state.current();
        return active && m && m->type == Type::Contract && count(*m, 1);
    }

    // Call once after a successful station action, never on a duplicate.
    bool afterStation(StationAction action)
    {
        const auto* m = state.current();
        if (!m) return false;
        using Action = StationAction;
        if (action == Action::AcceptHunt) return contract(true);
        if (m->type == Type::LabShip)
            return (action == Action::Dispatch || action == Action::Express) && count(*m, 1);
        if (m->type == Type::Research)
            return action >= Action::Learn && action < Action::ResetSkills && count(*m, 1);
        if (m->type != Type::LabUpgrade || action < Action::Build || action >= Action::Rush ||
            !foundry.started()) return false;
        const auto module = (std::uint32_t(action) - std::uint32_t(Action::Build)) % FoundryModuleNames.size();
        const std::string_view kind = m->kind;
        using namespace FoundryBalance;
        if (kind == "basic" && module == Basic) return count(*m, 1);
        return kind == "collector" && module >= CinderCollector && module <= LimeCollector && count(*m, 1);
    }

    // A skip names the chapter confirmed by the pilot, even on a retry.
    Result skip(int confirmedChapter)
    {
        if (!state.canSkip()) return Result::Inactive;
        if (confirmedChapter != chapter(state.step)) return Result::WrongChapter;
        const auto reward = remaining(state);
        if (credits > ProfileLimit - reward.credits) return Result::WalletFull;
        if (cargoUnits(reward.lab) && !foundry.started()) return Result::NeedFoundry;
        pay(reward, std::uint8_t(chapterEnd(confirmedChapter)), Channel::Unset);
        return Result::Ok;
    }

    Result deliver(int map, const Ship& ship, double secondsSinceHit)
    {
        const auto* m = state.current();
        if (!m || m->type != Type::Deliver) return Result::Inactive;
        if (map != 0 || ship.rescue || !(secondsSinceHit >= 5.) ||
            !((ship.position() - Outpost01).squared() <= OutpostRadius * OutpostRadius) ||
            !(ship.velocity().squared() <= 800. * 800.)) return Result::OutOfService;
        if (cargo[m->resource] < m->required) return Result::NeedCargo;
        if (credits > ProfileLimit - m->reward.credits) return Result::WalletFull;
        cargo[m->resource] -= m->required;
        pay(m->reward, state.step + 1, Channel::Unset);
        return Result::Ok;
    }

    // Sample after movement at 60 Hz. True means the durable state changed,
    // including individual route checkpoints. No scan time survives a gap.
    bool tick(Scan& scan, int map, const Ship& ship, std::uint64_t serverTick, double shotCooldown)
    {
        const auto target = site(state, map, double(serverTick));
        if (!onSite(target, map, ship, shotCooldown))
        {
            scan = {};
            return false;
        }
        const auto& m = *target.mission;
        if (m.type != Type::Scan)
        {
            scan = {};
            return count(m, 1);
        }
        const auto choice = m.site.choice ? channel(ship) : Channel::Unset;
        if (scan.ticks && scan.step == state.step && scan.channel == choice)
        {
            if (serverTick <= scan.lastTick) return false;
            if (serverTick != scan.lastTick + 1) scan.ticks = 0;
        }
        else scan.ticks = 0;
        scan.lastTick = serverTick;
        scan.step = state.step;
        scan.channel = choice;
        if (++scan.ticks < 60 * m.required) return false;
        pay(m.reward, state.step + 1, choice);
        scan = {};
        return true;
    }

private:
    bool count(const Mission& m, std::uint32_t amount)
    {
        if (amount < m.required - state.progress)
            state.progress = std::uint8_t(state.progress + amount);
        else
            pay(m.reward, state.step + 1, Channel::Unset);
        return true;
    }

    void pay(const Reward& reward, std::uint8_t next, Channel choice)
    {
        credits += std::min(ProfileLimit - credits, reward.credits);
        points += std::min(1000000u - points, reward.research);
        const auto caps = foundry.capacities();
        for (std::size_t i = 0; i < caps.size(); ++i)
            if (foundry.stock[i] < caps[i])
                foundry.stock[i] += std::min(caps[i] - foundry.stock[i], reward.lab[i]);
        state = {next, 0, choice};
    }
};
}
