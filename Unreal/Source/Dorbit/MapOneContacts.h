#pragma once

#include "GateArena.h"

namespace DorbitFlight
{
// Dorbit 8f50b76e: sector_maps.gd roster order, alien.gd, alien_attacks.gd
// and cargo_resources.gd. Distances in cm, timers in 60 Hz simulation ticks.
enum class Species : std::uint32_t
{
    Sentinel, Scout, Heavy, Skirmisher, Raider, Marauder, Warden, Ravager, Overlord,
    Needle, Grafter, Custodian,
    Shardling, Spireguard, Mothership, Husk, Bulwark, Siegebreaker, Wisp, Veilcaster, Ascendant, Harbinger, ShieldDrone
};
enum class AttackKind { Laser, Lance, Charge, Fan, Burst };

struct ContactStats
{
    const char* model;
    double scale, hull, shield, damage;
    int interval, reward, respawn;
    double range, detection, leash, speed, pursuit;
    int windUp, cooldown;
    double reach, projectileSpeed, radius, multiplier;
    Cargo minimum, maximum;
    AttackKind attack;
    int bolts = 1, shots = 1; // Simultaneous fan width and consecutive shots respectively.
};

// Arena deaths leave a dormant slot (respawn marker 1) until the
// director supplies the next generation. Only patrols count down.
constexpr ContactStats arenaStats(const GalaxyGates::Enemy& e)
{
    using A = GalaxyGates::Attack;
    const auto attack = e.attack == A::Laser ? AttackKind::Laser : e.attack == A::Lance ? AttackKind::Lance :
        e.attack == A::Charge ? AttackKind::Charge : AttackKind::Fan;
    return {e.model, e.scale, e.hull, e.shield, e.damage, e.interval, e.reward, 1, e.range,
        GalaxyGates::Detection, GalaxyGates::Leash, e.speed, e.speed, e.windUp, e.cooldown,
        e.reach, e.projectileSpeed, e.radius, e.multiplier, e.minimum, e.maximum, attack, e.bolts, e.shots};
}

inline constexpr ContactStats ContactCatalog[] = {
    {"Sentinel", 1.15, 4000, 2000, 5000, 45, 1500, 720, 23500, 25000, 34500, 2400, 3800,
        60, 330, 34500, 34000, 700, 5, SentinelMin, SentinelMax, AttackKind::Lance},
    {"Scout", 1., 1000, 500, 1500, 51, 300, 600, 20500, 23000, 31500, 3800, 6000,
        54, 360, 30000, 19500, 700, 10, {6, 2, 1}, {10, 4, 2}, AttackKind::Charge},
    {"Heavy", 1.5, 10000, 5000, 12000, 54, 10000, 1080, 24500, 28500, 31500, 1600, 3200,
        72, 360, 34500, 25000, 800, 5, {18, 12, 8, 6, 4, 1, 2, 1}, {24, 18, 12, 10, 6, 3, 4, 2}, AttackKind::Fan, 3},
    {"Skirmisher", 1., 2500, 1200, 2500, 54, 900, 720, 21000, 24000, 34000, 3800, 6200,
        48, 360, 30000, 20000, 800, 8, {10, 6, 4}, {16, 10, 6}, AttackKind::Charge},
    {"Raider", 1.4, 6500, 3200, 6500, 51, 3500, 900, 23500, 26000, 36000, 3000, 4600,
        54, 360, 34500, 34000, 700, 3.5, {18, 12, 8, 4, 2}, {24, 18, 12, 8, 4}, AttackKind::Lance, 1, 2},
    {"Marauder", 2., 14000, 7000, 14000, 51, 14000, 1020, 24500, 27500, 37500, 3200, 5000,
        60, 390, 32000, 21500, 1100, 6, {0, 0, 0, 12, 8, 2, 4}, {0, 0, 0, 18, 12, 4, 6}, AttackKind::Charge},
    {"Warden", 2.4, 24000, 12000, 18000, 48, 22000, 1200, 25500, 28500, 39000, 2200, 4000,
        66, 360, 34500, 27000, 800, 5, {0, 0, 0, 18, 12, 4, 8, 2}, {0, 0, 0, 24, 18, 6, 12, 4}, AttackKind::Fan, 3},
    {"Ravager", 3.2, 36000, 18000, 24000, 48, 32000, 1320, 26000, 29500, 40000, 3000, 4800,
        54, 360, 32000, 22500, 1400, 6, {0, 0, 0, 0, 18, 6, 12, 4}, {0, 0, 0, 0, 24, 10, 18, 6}, AttackKind::Charge},
    {"Overlord", 3.5, 60000, 30000, 32000, 45, 50000, 1560, 27000, 31000, 41500, 1800, 2800,
        66, 330, 35000, 28000, 800, 4.5, {0, 0, 0, 0, 24, 10, 18, 8}, {0, 0, 0, 0, 32, 14, 24, 12}, AttackKind::Fan, 5},
    {"Needle", 4., 40000, 20000, 20000, 48, 36000, 1440, 26000, 30000, 43000, 4300, 6400,
        0, 0, 0, 0, 0, 0, {0, 0, 0, 0, 18, 8, 14, 5}, {0, 0, 0, 0, 24, 12, 18, 7}, AttackKind::Laser},
    {"Grafter", 4.5, 66000, 42000, 32000, 48, 58000, 1800, 26500, 31000, 42000, 1600, 3200,
        0, 0, 0, 0, 0, 0, {0, 0, 0, 0, 28, 10, 20, 10}, {0, 0, 0, 0, 36, 14, 26, 14}, AttackKind::Laser},
    {"Custodian", 6., 140000, 70000, 38000, 24, 120000, 3600, 27000, 31000, 41500, 1100, 2400,
        120, 168, 0, 0, 0, 0, {0, 0, 0, 0, 32, 18, 36, 20}, {0, 0, 0, 0, 40, 26, 44, 26}, AttackKind::Burst, 1, 3},
    arenaStats(GalaxyGates::Enemies[0][0]), arenaStats(GalaxyGates::Enemies[0][1]), arenaStats(GalaxyGates::Enemies[0][2]),
    arenaStats(GalaxyGates::Enemies[1][0]), arenaStats(GalaxyGates::Enemies[1][1]), arenaStats(GalaxyGates::Enemies[1][2]),
    arenaStats(GalaxyGates::Enemies[2][0]), arenaStats(GalaxyGates::Enemies[2][1]), arenaStats(GalaxyGates::Enemies[2][2]),
    {"Harbinger", 5.5, 70000, 30000, 4500, 54, 10000, 1, 28000, 32000, 500000, 1300, 1300,
        66, 360, 36000, 34000, 900, 4, {0,0,0,0,0,10,18,8}, {0,0,0,0,0,14,24,12}, AttackKind::Lance, 1, 2},
    {"Shield Drone", .9, 1500, 750, 1200, 66, 400, 1, 20000, 22000, 500000, 3400, 3400,
        0, 0, 0, 0, 0, 0, {6,0,2}, {10,0,4}, AttackKind::Laser},
};

struct ContactHome
{
    Species species;
    Vector position;
    constexpr const ContactStats& stats() const { return ContactCatalog[std::uint32_t(species)]; }
};

// The trial uses fixed homes relative to the departure berth. Wire ID is
// the Godot roster index plus one, leaving zero for an empty selection.
using ContactRoster = std::array<ContactHome, ContactCount>;
inline constexpr ContactRoster MapOneContacts{{
    {Species::Sentinel, {23500, -1150, 300}},
    {Species::Scout, {66900, -2600, 6500}},
    {Species::Scout, {74200, 10000, 3300}},
    {Species::Sentinel, {133500, -111000, 28600}},
    {Species::Heavy, {157500, 166000, 36700}}
}};

// Fixed patrols as in the trial. sector.gd chooses random clear homes in
// the core except for slot three (a deep survey site + 125 m on Godot Z).
// Last Light uses the five PATROL centres, keeping the shipping lane open.
constexpr Vector patrolHome(double x, double y, double z)
{
    return {(45. - z) * 100., x * 100., y * 100.};
}

inline constexpr ContactRoster OuterPatrolContacts{{
    {Species::Skirmisher, patrolHome(-140, -40, 470)},
    {Species::Skirmisher, patrolHome(420, 230, 160)},
    {Species::Skirmisher, patrolHome(400, 1230, -2645)},
    {Species::Raider, patrolHome(-380, 240, -410)},
    {Species::Raider, patrolHome(190, -320, -530)}
}};
inline constexpr ContactRoster DebrisFieldsContacts{{
    {Species::Marauder, patrolHome(350, -250, 440)},
    {Species::Marauder, patrolHome(-340, 240, 390)},
    {Species::Marauder, patrolHome(60, 780, -2585)},
    {Species::Warden, patrolHome(-220, -280, -510)},
    {Species::Warden, patrolHome(370, 310, -310)}
}};
inline constexpr ContactRoster FrontierContacts{{
    {Species::Ravager, patrolHome(-400, -320, 320)},
    {Species::Ravager, patrolHome(350, 290, 420)},
    {Species::Ravager, patrolHome(420, -1040, -2625)},
    {Species::Overlord, patrolHome(-330, 300, -440)},
    {Species::Overlord, patrolHome(240, -330, -510)}
}};
inline constexpr ContactRoster LastLightContacts{{
    {Species::Needle, patrolHome(-480, 40, 260)},
    {Species::Needle, patrolHome(480, -40, 140)},
    {Species::Grafter, patrolHome(-790, 0, -1800)},
    {Species::Grafter, patrolHome(790, 0, -1800)},
    {Species::Custodian, patrolHome(0, -740, -1750)}
}};

constexpr const ContactRoster* sectorContacts(std::uint32_t map)
{
    switch (map)
    {
    case 0: return &MapOneContacts;
    case 1: return &OuterPatrolContacts;
    case 2: return &DebrisFieldsContacts;
    case 3: return &FrontierContacts;
    case 7: return &LastLightContacts;
    default: return nullptr; // IDs 4-6 are gate arenas.
    }
}

// The final two world slots are dormant between story deployments.
constexpr unsigned WorldContacts = ContactCount + 2;
// M1 reserves a separate, generation-checked pool for the largest simultaneous wave.
constexpr unsigned FleetContacts = WorldContacts + 12;
static_assert(FleetContacts <= MaxContacts);
constexpr unsigned rosterSize(std::uint32_t map, bool fleet = false)
{
    const auto* gate = GalaxyGates::find(map);
    return gate ? gate->size() : !map && fleet ? FleetContacts : sectorContacts(map) ? WorldContacts : 0;
}

// Call with a validated zero-based index. Spawn positions come from Run.
constexpr ContactHome rosterSlot(std::uint32_t map, unsigned index)
{
    const auto* gate = GalaxyGates::find(map);
    if (!gate)
    {
        if (index < ContactCount) return (*sectorContacts(map))[index];
        const bool first = index == ContactCount;
        using S = Species;
        const auto kind = map == 0 ? (first ? S::Scout : S::Sentinel) :
            map == 7 ? (first ? S::Needle : S::Grafter) :
            ((map == 1 && first) || (map == 2 && !first)) ? S::Skirmisher : S::Raider;
        return {kind, {}};
    }
    const unsigned role = index < gate->pool.runners ? 0 : index + 1 == gate->size() ? 2 : 1;
    return {Species(unsigned(Species::Shardling) + (map - GalaxyGates::Vashar) * 3 + role), {}};
}
}
