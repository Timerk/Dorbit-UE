#pragma once

#include "Encounter.h"

namespace DorbitFlight::Navigation
{
constexpr double ShipRange = 2000.; // Approach ships to 20 m, including explicit combat locks.

// A temporary steering cue. Never replace the pilot's selection or the
// autopilot's deeper, obstacle-aware re-entry route with this display point.
struct Boundary
{
    double remaining, seconds;
    Vector safe;
    bool warning() const { return remaining <= 12000.; }
    bool outside() const { return remaining < 0.; }
    double percentPerSecond() const { return outside() ? 1. + .5 * seconds : 0.; }
};

inline Boundary boundary(const Ship& ship, std::uint32_t exposure)
{
    const Vector offset = ship.position() - MapOneOrigin;
    const double radius = GalaxyGates::find(ship.map) ? GalaxyGates::ArenaRadius : MapOneRadius;
    const double distance = std::sqrt(offset.squared());
    const Vector safe = distance > radius ? MapOneOrigin + offset * ((radius - 5000.) / distance) : MapOneOrigin;
    return {radius - distance, distance > radius ? exposure * TickSeconds : 0., safe};
}

// A row number, contact slot or pilot ID alone can be reused after a death or jump.
enum class Kind { Place, Story, Job, Hostile, Salvage, Pilot, Sector };

// Hunts and salvage use the contact's life-bound pin, even when the
// objective is valid in any sector. An empty field has no such pin.
inline Kind objectiveKind(bool tracked, const Campaign::Mission* mission)
{
    if (tracked) return Kind::Job;
    if (mission && mission->type == Campaign::Type::Kill) return Kind::Hostile;
    if (mission && mission->type == Campaign::Type::Collect) return Kind::Salvage;
    return Kind::Story;
}

struct Key
{
    Kind kind = Kind::Place;
    std::uint32_t map = 0, id = UINT32_MAX, life = 0;
    bool operator==(const Key& other) const
    {
        return kind == other.kind && map == other.map && id == other.id && life == other.life;
    }
};

template<class Emit>
void contacts(const Ship& self, const EncounterView& view, const Snapshot* network, const Ship* wing, Emit emit)
{
    for (std::uint32_t i = 0; i < view.contactCount(self.map); ++i)
    {
        const auto& unit = view.contacts[i];
        if (unit.id != i + 1 || !unit.life) continue;
        if (unit.available())
            emit(Key{Kind::Hostile, self.map, unit.id, unit.life},
                Vector{unit.position.x, unit.position.y, unit.position.z});
        if (unit.loot)
            emit(Key{Kind::Salvage, self.map, unit.id, unit.life},
                Vector{unit.drop.x, unit.drop.y, unit.drop.z});
    }
    const auto ally = [&](const Ship& ship)
    {
        if (ship.id && ship.id != self.id && !ship.rescue && !ship.docked && ship.map == self.map)
            emit(Key{Kind::Pilot, self.map, ship.id, ship.life}, ship.position());
    };
    if (network)
        for (const auto& ship : network->ships) ally(ship);
    if (wing) ally(*wing);
}

// Inverse of rotate(), with forward pointing up the scope and altitude shown separately.
inline Vector bearing(Vector delta, double yaw, double pitch = 0.)
{
    const double s = std::sin(yaw * Radians), c = std::cos(yaw * Radians);
    const double sp = std::sin(pitch * Radians), cp = std::cos(pitch * Radians);
    const double horizontal = delta.x * c + delta.y * s;
    return {delta.y * c - delta.x * s, -horizontal * cp - delta.z * sp, delta.z * cp - horizontal * sp};
}

// Tilt the local ecliptic to expose height. A positive altitude goes up the screen.
inline Vector project(Vector delta, double yaw, double tilt)
{
    const Vector flat = bearing(delta, yaw);
    const double s = std::sin(tilt * Radians), c = std::cos(tilt * Radians);
    return {flat.x, flat.y * s - flat.z * c, flat.y * c + flat.z * s};
}
}
