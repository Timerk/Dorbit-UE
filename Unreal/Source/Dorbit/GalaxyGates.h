#pragma once

#include "FlightCore.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <string_view>
#include <type_traits>

namespace DorbitFlight::GalaxyGates
{
// galaxy_gates.gd, sector_maps.gd and session_combat.gd at 8f50b76e.
// Public IDs are arena map IDs. Only fixed-size Progress belongs in a save.
using Id = std::uint32_t;
constexpr Id Vashar = 4, Korrath = 5, Sylith = 6;
constexpr unsigned MaxParts = 999, Lives = 3, EscortCount = 2, MaxEnemies = MaxContacts;
constexpr Vector Exit{-65500, 0, 0}; // (0, 0, 700) from the sector origin, in local cm
constexpr double ArenaRadius = 120000., JumpRadius = 5000.;

enum class Item : std::uint32_t { Nothing, TernV, WardIV };
struct Signal
{
    const char* title;
    Id map;
    unsigned required, cache, credits, research;
};
struct Reward
{
    unsigned credits, research, pulseIV;
    Item item;
    unsigned percent;
};
struct Wave
{
    unsigned runners, guards, boss;
};
struct Definition
{
    Id map;
    const char *key, *name, *arena;
    Vector portal;
    unsigned cost;
    Signal signal;
    Reward reward;
    Wave pool;
    unsigned waves;
    Wave base[9];

    // Wave numbers are one-based as on the HUD. Scale once at wave start.
    constexpr Wave counts(unsigned wave, unsigned pilots) const
    {
        if (!wave || wave > waves) return {};
        const auto n = base[wave - 1];
        const unsigned extra = pilots > 4 ? 3 : pilots ? pilots - 1 : 0;
        const auto scaled = [extra](unsigned count, unsigned limit) {
            return (std::min)(limit, count + count * extra / 2);
        };
        return {scaled(n.runners, pool.runners - (n.boss ? EscortCount : 0)),
            scaled(n.guards, pool.guards), n.boss};
    }

    constexpr unsigned size() const { return pool.runners + pool.guards + 1; }
};

inline constexpr Definition Catalog[] = {
    {Vashar, "vashar", "Vashar Gate", "Vashar Rift", {34500, 32000, 4000}, 20,
        {"Signal Anomaly", 1, 8, 4, 10000, 2}, {150000, 6, 15000, Item::TernV, 20},
        {8,4,1}, 7, {{3,0,0},{5,0,0},{4,1,0},{5,2,0},{6,2,0},{5,3,0},{4,2,1}}},
    {Korrath, "korrath", "Korrath Gate", "Korrath Bastion", {37500, -34000, -3000}, 24,
        {"Siege Manifest", 2, 10, 5, 25000, 3}, {300000, 10, 25000, Item::WardIV, 20},
        {10,5,1}, 8, {{4,0,0},{6,0,0},{4,1,0},{6,2,0},{0,3,0},{8,2,0},{6,3,0},{4,2,1}}},
    {Sylith, "sylith", "Sylith Gate", "Sylith Hollow", {-35500, 25000, -5000}, 28,
        {"Relay Intercept", 3, 12, 6, 50000, 4}, {500000, 15, 40000, Item::TernV, 35},
        {14,5,1}, 9, {{5,0,0},{8,0,0},{5,1,0},{8,2,0},{0,3,0},{8,2,0},{8,3,0},{8,4,0},{6,2,1}}}
};
constexpr const Definition* find(Id map)
{
    return map >= Vashar && map <= Sylith ? &Catalog[map - Vashar] : nullptr;
}

enum class SignalState : std::uint32_t { Available, Active, Done };
struct Stock
{
    std::uint32_t parts = 0;
    SignalState signal = SignalState::Available;
    std::uint32_t progress = 0;

    constexpr bool valid(const Definition& gate) const
    {
        return parts <= MaxParts && signal <= SignalState::Done &&
            (signal == SignalState::Active ? progress < gate.signal.required : !progress);
    }
};
struct Progress
{
    std::array<Stock, 3> gates{};

    bool operator!=(const Progress& other) const
    {
        return std::memcmp(this, &other, sizeof(Progress)) != 0;
    }

    constexpr bool valid() const
    {
        for (unsigned i = 0; i < gates.size(); ++i)
            if (!gates[i].valid(Catalog[i])) return false;
        return true;
    }

    // The surrounding StationStorage record supplies version, kind and checksum.
    // Older versions initialize this extension to {} after validating the old record.
    bool decode(const void* data, std::size_t length)
    {
        if (!data || length != sizeof(Progress)) return false;
        Progress staged;
        std::memcpy(&staged, data, length);
        if (!staged.valid()) return false;
        *this = staged;
        return true;
    }

    // OR this across this kill's contributors only. One guaranteed part
    // per kill, independent of how many contributors have the operation.
    constexpr bool guarantees(Id map) const
    {
        for (unsigned i = 0; i < gates.size(); ++i)
            if (Catalog[i].signal.map == map && gates[i].signal == SignalState::Active) return true;
        return false;
    }
};
static_assert(sizeof(Progress) == 36 && std::is_trivially_copyable<Progress>::value);

using Parts = std::array<std::uint32_t, 3>;
constexpr Parts chances(std::string_view kind)
{
    if (kind == "Skirmisher") return {8,0,0};
    if (kind == "Raider") return {12,0,0};
    if (kind == "Marauder") return {12,8,0};
    if (kind == "Warden") return {16,12,0};
    if (kind == "Ravager") return {16,12,10};
    if (kind == "Overlord") return {20,16,14};
    return {};
}

// Roll supplies independent uint32 draws, e.g. the encounter's mt19937.
template<class Roll>
constexpr double unit(Roll& roll) { return double(std::uint32_t(roll())) / 4294967296.; }

template<class Roll>
constexpr Parts rollParts(Id map, std::string_view kind, bool guaranteed, Roll&& roll)
{
    Parts result{};
    if (map < 1 || map > 3) return result;
    const auto odds = chances(kind);
    for (unsigned i = 0; i < result.size(); ++i)
    {
        if (guaranteed && map == Catalog[i].signal.map) ++result[i];
        if (unit(roll) < odds[i] / 100.) ++result[i];
    }
    return result;
}

// Snapshot eligible ships once per collection pass. Use the same collectors
// across boxes so earlier assignments reserve room, then settle once per pilot.
struct Collector
{
    std::uint32_t peer = 0;
    Id map = 0;
    Vector position{};
    Progress saved{};
    Parts pending{};
    bool alive = true, docked = false;
};
using Collectors = std::array<Collector, Capacity>;

inline void assign(Parts& box, Id map, Vector point, Collectors& pilots)
{
    if (map < 1 || map > 3) return;
    for (unsigned i = 0; i < box.size(); ++i)
    {
        while (box[i])
        {
            Collector* best = nullptr;
            bool priority = false;
            double nearest = 0;
            for (auto& pilot : pilots)
            {
                if (!pilot.peer || pilot.map != map || !pilot.alive || pilot.docked) continue;
                const auto& stock = pilot.saved.gates[i];
                if (stock.parts >= MaxParts || pilot.pending[i] >= MaxParts - stock.parts) continue;
                const double distance = (pilot.position - point).squared();
                if (!(distance <= 1200. * 1200.)) continue;
                const bool active = map == Catalog[i].signal.map && stock.signal == SignalState::Active;
                if (!best || active > priority || (active == priority &&
                    (distance < nearest || (distance == nearest && pilot.peer < best->peer))))
                {
                    best = &pilot;
                    priority = active;
                    nearest = distance;
                }
            }
            if (!best) break;
            const auto room = MaxParts - best->saved.gates[i].parts - best->pending[i];
            const auto take = (std::min)(room, box[i]);
            best->pending[i] += take;
            box[i] -= take;
        }
    }
}

constexpr void pay(std::uint32_t& balance, std::uint32_t& points, unsigned credits, unsigned research)
{
    balance = (std::min)(ProfileLimit, balance + credits);
    points = (std::min)(1000000u, points + research);
}

// Stage together with the cargo and box changes. Parts never use cargo space.
constexpr bool settle(Collector& pilot, std::uint32_t& balance, std::uint32_t& points)
{
    if (!pilot.peer || !pilot.alive || pilot.docked || pilot.map < 1 || pilot.map > 3 || !pilot.saved.valid() ||
        balance > ProfileLimit || points > 1000000) return false;
    for (unsigned i = 0; i < pilot.pending.size(); ++i)
        if (pilot.pending[i] > MaxParts - pilot.saved.gates[i].parts) return false;
    for (unsigned i = 0; i < pilot.pending.size(); ++i)
    {
        auto& stock = pilot.saved.gates[i];
        const auto& operation = Catalog[i].signal;
        stock.parts += pilot.pending[i];
        if (stock.signal != SignalState::Active || operation.map != pilot.map) continue;
        stock.progress += pilot.pending[i];
        if (stock.progress < operation.required) continue;
        stock.signal = SignalState::Done;
        stock.progress = 0;
        stock.parts = (std::min)(MaxParts, stock.parts + operation.cache);
        pay(balance, points, operation.credits, operation.research);
    }
    pilot.pending = {};
    return true;
}

// For one winner, once on the Victory event. The existing profile requires
// a revision for an equipment acquisition, including an unfitted reward.
template<class Profile>
inline bool award(Profile& profile, Id map, bool wonItem)
{
    const auto* gate = find(map);
    if (!gate || !profile.valid() || (wonItem && profile.revision >= ProfileLimit)) return false;
    auto next = profile;
    const auto& reward = gate->reward;
    pay(next.credits, next.points, reward.credits, reward.research);
    auto& shots = next.arms.pulse[2];
    shots = (std::min)(ProfileLimit, shots + reward.pulseIV);
    if (wonItem)
    {
        ++next.revision;
        if (reward.item == Item::TernV) ++next.bay.owned.back();
        else ++next.generators.owned[decltype(next.generators)::WardIV];
    }
    if (!next.valid()) return false;
    profile = next;
    return true;
}
}
