#pragma once

#include "FlightCore.h"

namespace DorbitFlight
{
// Dorbit 8f50b76e: sector_maps.gd roster order, alien.gd, alien_attacks.gd
// and cargo_resources.gd. Distances in cm, timers in 60 Hz simulation ticks.
enum class Species : std::uint32_t { Sentinel, Scout, Heavy };

struct ContactStats
{
    const char* model;
    double scale, hull, shield, damage;
    int interval, reward, respawn;
    double range, detection, leash, speed, pursuit;
    int windUp, cooldown;
    double reach, projectileSpeed, radius, multiplier;
    Cargo minimum, maximum;
};

inline constexpr ContactStats ContactCatalog[] = {
    {"Sentinel", 1.15, 4000, 2000, 5000, 45, 1500, 720, 23500, 25000, 34500, 2400, 3800,
        60, 330, 34500, 34000, 700, 5, SentinelMin, SentinelMax},
    {"Scout", 1., 1000, 500, 1500, 51, 300, 600, 20500, 23000, 31500, 3800, 6000,
        54, 360, 30000, 19500, 700, 10, {6, 2, 1}, {10, 4, 2}},
    {"Heavy", 1.5, 10000, 5000, 12000, 54, 10000, 1080, 24500, 28500, 31500, 1600, 3200,
        72, 360, 34500, 25000, 800, 5, {18, 12, 8, 6, 4, 1, 2, 1}, {24, 18, 12, 10, 6, 3, 4, 2}}
};

struct ContactHome
{
    Species species;
    Vector position;
    constexpr const ContactStats& stats() const { return ContactCatalog[std::uint32_t(species)]; }
};

// The trial uses fixed homes relative to the departure berth. Wire ID is
// the Godot roster index plus one, leaving zero for an empty selection.
inline constexpr std::array<ContactHome, ContactCount> MapOneContacts{{
    {Species::Sentinel, {23500, -1150, 300}},
    {Species::Scout, {66900, -2600, 6500}},
    {Species::Scout, {74200, 10000, 3300}},
    {Species::Sentinel, {133500, -111000, 28600}},
    {Species::Heavy, {157500, 166000, 36700}}
}};
}
