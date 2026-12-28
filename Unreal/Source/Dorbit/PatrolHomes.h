#pragma once

#include "Encounter.h"

namespace DorbitFlight
{
// Patrols and story intercepts use the same 35 m clearance around solid
// geometry. A live patrol home ignores temporary assault formations.
inline bool clearPatrolHome(const SentinelRules& fight, const Ship* ships, Field field,
    const SentinelState& unit, Vector point)
{
    const auto& stats = unit.stats();
    const auto within = [point](Vector center, double radius)
    {
        return (point - center).squared() < radius * radius;
    };
    if (!within(MapOneOrigin, MapOneRadius - stats.leash - 3500.)) return false;
    const double gateRange = stats.detection + GateRadius + 3500.;
    if (!fight.sector)
    {
        if (within(Outpost01, stats.detection + OutpostRadius + 1500.)) return false;
        for (const auto& gate : GalaxyGates::Catalog)
            if (within(gate.portal, gateRange)) return false;
    }
    if (SectorRoutes::nearby(fight.sector, point, gateRange)) return false;
    for (int i = 0; i < Capacity; ++i)
        if (ships && ships[i].id && within(ships[i].position(), 4000.)) return false;
    for (const auto& other : fight.enemies)
        if (&other != &unit && (other.id <= ContactCount || !other.respawn) &&
            (!other.raider || unit.id > ContactCount) && within(other.home().position, 18000.)) return false;
    for (int i = 0; i < field.count; ++i)
    {
        const auto& shape = field.shapes[i];
        if (shape.radius > 0.)
        {
            if (within(shape.position, shape.radius + 3500.)) return false;
        }
        else
        {
            const auto d = point - shape.position;
            if (std::abs(d.x) < shape.extent.x + 3500. && std::abs(d.y) < shape.extent.y + 3500. &&
                std::abs(d.z) < shape.extent.z + 3500.) return false;
        }
    }
    return true;
}

// sector.gd at 8f50b76e. Keep roster IDs and species stable. Only the
// authority chooses a new home at startup and when a dead patrol returns.
inline void relocatePatrol(SentinelRules& fight, SentinelState& unit, Field field,
    const Ship* ships, std::mt19937& random)
{
    Vector center = MapOneOrigin;
    double radius = 120000. - unit.stats().leash - 3500.;
    if (fight.sector == SectorRoutes::LastLight)
    {
        center = LastLightContacts[unit.id - 1].position;
        radius = 5400.;
    }
    else if (unit.id == 3)
    {
        center = Expedition::location(fight.sector, 2 + int(random() & 1u)) - Vector{12500., 0., 0.};
        radius = 7000.;
    }
    const auto offset = [&]() { return radius * (2. * random() / std::mt19937::max() - 1.); };
    for (int attempt = 0; attempt < 256; ++attempt)
    {
        const Vector delta{offset(), offset(), offset()};
        if (delta.squared() > radius * radius) continue;
        const auto point = center + delta;
        if (!clearPatrolHome(fight, ships, field, unit, point)) continue;
        unit.base.position = point;
        return;
    }
    // A blocked search keeps its previous home, as in the reference.
}
}
