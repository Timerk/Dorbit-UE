#pragma once

#include "FlightCore.h"
#include <array>

namespace DorbitFlight::SectorRoutes
{
// sector_maps.gd at 8f50b76e. Keep the network IDs, including the gap
// reserved for gate arenas. Each map has its own local collision field.
constexpr std::uint32_t LastLight = 7, None = UINT32_MAX;
constexpr double JumpRadius = 5000.;
constexpr std::uint32_t StabilizingTicks = 120;
struct Sector
{
    std::uint32_t id;
    const char* name;
};
inline constexpr std::array<Sector, 5> Sectors{{
    {0, "M1 / Outpost 01"}, {1, "M2 / Outer Patrol"}, {2, "M3 / Debris Fields"},
    {3, "M4 / Frontier"}, {LastLight, "M5 / Last Light"}
}};

inline const Sector* find(std::uint32_t id)
{
    for (const auto& sector : Sectors)
        if (sector.id == id) return &sector;
    return nullptr;
}

constexpr Vector local(double x, double y, double z)
{
    return {(45. - z) * 100., x * 100., y * 100.};
}

struct Gate
{
    std::uint32_t source, destination;
    Vector position;
};
inline constexpr std::array<Gate, 10> Gates{{
    {0, 1, OuterPatrolGate},
    {1, 0, local(0, -80, 900)}, {1, 2, local(-780, 180, -350)}, {1, 3, local(780, -180, -350)},
    {2, 1, local(750, -120, 300)}, {2, 3, local(-720, 220, -400)},
    {3, 1, local(-760, 80, 300)}, {3, 2, local(730, -160, -400)}, {3, LastLight, local(0, 0, 950)},
    {LastLight, 3, local(0, 0, 950)}
}};

inline const Gate* link(std::uint32_t source, std::uint32_t destination)
{
    for (const auto& gate : Gates)
        if (gate.source == source && gate.destination == destination) return &gate;
    return nullptr;
}

inline const Gate* nearby(std::uint32_t source, Vector position, double radius = JumpRadius)
{
    for (const auto& gate : Gates)
        if (gate.source == source && (position - gate.position).squared() <= radius * radius) return &gate;
    return nullptr;
}

inline bool protectedArea(std::uint32_t map, Vector position)
{
    return map == 0 ? protectedOnMapOne(position) : nearby(map, position, GateRadius) != nullptr;
}

// Preserve the Godot breadth-first tie order. The returned pointer is to
// the gate in the pilot's current map, even for a multi-leg destination.
inline const Gate* firstHop(std::uint32_t from, std::uint32_t to)
{
    if (from == to || !find(from) || !find(to)) return nullptr;
    std::array<const Gate*, LastLight + 1> first{};
    std::array<std::uint32_t, Sectors.size()> queue{from};
    std::size_t end = 1;
    for (std::size_t i = 0; i < end; ++i)
        for (const auto& gate : Gates)
        {
            if (gate.source != queue[i] || gate.destination == from || first[gate.destination]) continue;
            first[gate.destination] = i ? first[gate.source] : &gate;
            if (gate.destination == to) return first[to];
            queue[end++] = gate.destination;
        }
    return nullptr;
}

// Enter 30 m inside the reciprocal gate, looking toward the sector origin.
// The coordinate conversion changes handedness, so Godot inward x UP
// becomes UP x inward in Unreal. Two rows of five keep all pilots separate.
inline Vector arrival(const Gate& entry, int slot)
{
    const auto delta = MapOneOrigin - entry.position;
    const Vector side{-delta.y, delta.x, 0};
    return entry.position + delta * (3000. / std::sqrt(delta.squared())) +
        side * ((slot % 5 - 2) * 600. / std::sqrt(side.squared())) + Vector{0., 0., (slot / 5) * 600.};
}

inline void place(Ship& ship, Vector position)
{
    const auto delta = MapOneOrigin - position;
    ship.x = float(position.x);
    ship.y = float(position.y);
    ship.z = float(position.z);
    ship.vx = ship.vy = ship.vz = 0;
    ship.yaw = float(std::atan2(delta.y, delta.x) / Radians);
    ship.pitch = float(std::atan2(delta.z, std::hypot(delta.x, delta.y)) / Radians);
    ship.cruising = ship.braking = ship.boost = ship.burst = 0;
}
}
