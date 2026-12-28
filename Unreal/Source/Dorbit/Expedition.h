#pragma once

#include "CampaignRules.h"

// expedition_sites.gd and expedition.gd at 8f50b76e. Keep the five ledger
// slots contiguous, while world stages use the actual map IDs (M5 is 7).
namespace DorbitFlight::Expedition
{
constexpr int Hub = 4, Beacon = 5, SampleTicks = 180, Legs = 3;
constexpr double RelayRange = 6500., SampleRange = 4200.;
using Stages = std::array<std::uint8_t, Campaign::LastLight + 1>;
constexpr const char* Status[] = {"Offline", "Rebuilding", "Online", "Jammed"};

struct Sector
{
    const char* name;
    Campaign::Point beacon;
    struct Signal { const char* name; Campaign::Point point; } signals[4];
    Cargo supplies;
};

inline constexpr Sector Sites[] = {
    {"Aegis Array", {330,200,-590}, {
        {"Last boat out", {-1280,340,-1310}}, {"Tooth 19", {-2730,540,220}},
        {"Sunday service", {-1370,-690,2310}}, {"Winter garden", {1510,880,2050}}}, {}},
    {"Kepler Excavation", {-350,240,680}, {
        {"Shift six", {1490,-430,910}}, {"The sieve", {2650,690,-560}},
        {"Room for two", {400,1230,-2770}}, {"Bellstone", {-1790,710,2240}}}, {0,0,0,18,12}},
    {"Ashfall Shipyards", {540,230,470}, {
        {"The tender Iris", {-1490,480,1220}}, {"Cradle 14", {-2440,-800,-890}},
        {"False colours", {60,780,-2710}}, {"Towline", {2510,-860,-1250}}}, {0,0,0,0,0,0,5}},
    {"Meridian Relay", {-530,-230,525}, {
        {"North ear", {1520,530,1130}}, {"Interference", {2710,-630,-320}},
        {"Field splice", {420,-1040,-2750}}, {"The quiet side", {-2120,910,-1610}}}, {0,0,0,0,0,0,0,2}},
    {"The Orchard", {230,165,630}, {
        {"The sick bay", {-1350,310,780}}, {"Water music", {1550,930,-760}},
        {"Letters to Earth", {1910,-610,-2080}}, {"The school bell", {-1590,-590,-2490}}}, {0,0,0,0,0,0,0,4}}
};
constexpr int Count = int(std::size(Sites));
static_assert(Count == int(SectorRoutes::Sectors.size()));
constexpr int index(std::uint32_t map) { return map == Campaign::LastLight ? 4 : map < 4 ? int(map) : -1; }

inline Vector location(std::uint32_t map, int slot)
{
    const auto& sites = Sites[index(map)];
    return Campaign::flightPoint(slot == Hub ? Campaign::Hubs[map] :
        slot == Beacon ? sites.beacon : sites.signals[slot].point);
}

inline const char* name(std::uint32_t map, int slot)
{
    const auto& sites = Sites[index(map)];
    return slot == Hub ? sites.name : slot == Beacon ? "Local beacon" : sites.signals[slot].name;
}

inline int endpoint(const Ship& ship)
{
    if (index(ship.map) >= 0)
        for (int slot : {Hub, Beacon})
            if ((ship.position() - location(ship.map, slot)).squared() <= RelayRange * RelayRange) return slot;
    return -1;
}

struct State
{
    std::uint32_t signals = 0, archive = 0;
    std::array<std::uint32_t, Count> legs{}, repairs{};

    bool operator!=(const State& b) const
    {
        return signals != b.signals || archive != b.archive || legs != b.legs || repairs != b.repairs;
    }
    bool contains(const State& old) const
    {
        if ((old.signals & ~signals) || (old.archive & ~archive)) return false;
        for (int i = 0; i < Count; ++i)
            if (legs[i] < old.legs[i] || repairs[i] < old.repairs[i]) return false;
        return true;
    }
    bool surveyed(int i) const { return ((archive >> (4 * i)) & 15u) == 15u; }
    bool valid() const
    {
        if (signals >> (4 * Count) || (archive & ~signals)) return false;
        for (int i = 0; i < Count; ++i)
            if (legs[i] > ProfileLimit || repairs[i] > ProfileLimit || (legs[i] && !surveyed(i))) return false;
        return true;
    }
    static std::uint32_t bit(int i, int slot) { return 1u << (4 * i + slot); }
    bool located(int i, int slot) const
    {
        return !slot || (archive & bit(i, slot - 1)) || (signals & bit(i, slot));
    }
    int route(std::uint32_t map, int stage) const
    {
        const int i = index(map);
        if (i < 0) return -1;
        if (stage == 3) return repairs[i] < ProfileLimit ? Beacon : -1;
        if (stage != 2 || !surveyed(i) || legs[i] == ProfileLimit) return -1;
        const auto leg = legs[i] % Legs;
        return leg == 2 ? Hub : int((legs[i] / Legs + map + leg * 2) % 4);
    }
    int nearby(const Ship& ship, int stage) const
    {
        const int i = index(ship.map);
        if (i < 0 || ship.rescue || ship.docked) return -1;
        auto within = [&](int slot)
        {
            return (ship.position() - location(ship.map, slot)).squared() <= SampleRange * SampleRange;
        };
        const int target = route(ship.map, stage);
        if (target >= 0 && within(target)) return target;
        for (int slot = 0; slot < 4; ++slot)
            if (!(archive & bit(i, slot)) && within(slot)) return slot;
        return -1;
    }
};

// Add each saved profile once on startup, then only its committed deltas.
// Division happens per pilot. Two pilots with two legs each have no sorties.
struct Network
{
    Stages built{};
    std::array<std::uint64_t, Count> sorties{}, repairs{};

    void update(Campaign::State story, const State& current, const State& previous = {})
    {
        const auto stages = Campaign::construction(story);
        for (int i = 0; i < Count; ++i)
        {
            const auto map = SectorRoutes::Sectors[i].id;
            built[map] = std::max(built[map], stages[map]);
            sorties[i] += current.legs[i] / Legs - previous.legs[i] / Legs;
            repairs[i] += current.repairs[i] - previous.repairs[i];
        }
    }

    Stages stages() const
    {
        auto result = built;
        for (int i = 0; i < Count; ++i)
        {
            auto& stage = result[SectorRoutes::Sectors[i].id];
            if (stage == 2 && sorties[i] / 2 > repairs[i]) stage = 3;
        }
        return result;
    }
};

struct View
{
    State state{};
    Stages stages{};
    std::int8_t slot = -1;
    std::uint8_t ticks = 0;
    std::uint16_t reserved = 0;

    bool valid(Campaign::State owner) const
    {
        if (!owner.valid() || !state.valid() || reserved || ticks >= SampleTicks ||
            (ticks ? slot < 0 || slot > Beacon : slot != -1)) return false;
        // A jam is an overlay on a commissioned hub. After removing it the
        // world must be a reachable campaign prefix at least as far as ours.
        auto restored = stages;
        for (auto& stage : restored) if (stage == 3) stage = 2;
        auto expected = Campaign::construction(owner);
        if (expected == restored) return true;
        for (int i = owner.step; i < Campaign::Count; ++i)
        {
            const auto& step = Campaign::Steps[i];
            if (!step.site.build) continue;
            expected[step.map] = std::uint8_t(step.site.build);
            if (expected == restored) return true;
        }
        return false;
    }
};

inline Campaign::Point source(std::uint32_t map, int slot)
{
    auto point = Sites[index(map)].signals[slot].point;
    point.z -= 108.;
    return point;
}

inline bool canSample(const Ship& ship, int slot, bool firing)
{
    const auto speed = ship.velocity().squared();
    if (slot == 2) return speed <= 300. * 300. && !firing;
    if (!(speed <= 1500. * 1500.)) return false;
    if (slot != 1 && slot != 3) return true;
    return Campaign::facing(ship, source(ship.map, slot), 20.);
}

struct Scan
{
    std::uint32_t life = 0, map = 0, last = 0;
    int slot = -1, ticks = 0;

    // Called after combat, before the same checkpoint that pays the owner.
    void sample(State& state, const Ship& ship, std::uint32_t now, bool firing, const Stages& stages,
        std::uint32_t& credits, std::uint32_t& points, Foundry& foundry)
    {
        const int i = index(ship.map);
        if (i < 0 || ship.rescue || ship.docked) { *this = {}; return; }
        const int stage = stages[ship.map];
        int target = state.nearby(ship, stage);
        if (target >= 0 && !canSample(ship, target, firing)) target = -1;
        if (ticks && life == ship.life && map == ship.map && last == now) return;
        if (life != ship.life || map != ship.map || slot != target || last + 1 != now) ticks = 0;
        life = ship.life;
        map = ship.map;
        last = now;
        slot = target;
        if (slot < 0 || ++ticks < SampleTicks)
        {
            const double range = stages[0] == 2 ? 105000. : 68000.;
            for (int s = 1; s < 4; ++s)
                if (!state.located(i, s) && (ship.position() - location(map, s)).squared() < range * range)
                {
                    state.signals |= State::bit(i, s);
                    break;
                }
            return;
        }

        auto pay = [&](std::uint32_t amount, std::uint32_t research)
        {
            credits += std::min(ProfileLimit - credits, amount * (i + 1));
            points += std::min(1000000u - points, research);
        };
        if (slot < Hub && !(state.archive & State::bit(i, slot)))
        {
            state.signals |= State::bit(i, slot);
            state.archive |= State::bit(i, slot);
            pay(1000, state.surveyed(i) ? 2 : 1);
        }
        else if (slot == Beacon)
        {
            ++state.repairs[i];
            pay(5000, 1);
        }
        else
        {
            ++state.legs[i];
            if (slot == Hub)
            {
                pay(12000, 1);
                const auto caps = foundry.capacities();
                for (std::size_t j = 0; j < caps.size(); ++j)
                    if (foundry.stock[j] < caps[j])
                        foundry.stock[j] += std::min(caps[j] - foundry.stock[j], Sites[i].supplies[j]);
            }
        }
        *this = {};
    }
};
}
