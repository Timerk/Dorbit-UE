#pragma once

#include "GalaxyGates.h"
#include "SectorRoutes.h"

namespace DorbitFlight::GalaxyGates
{
// The fixed route graph intentionally excludes these conditional links.
// In the arena the exit remains a visible landmark even when sealed.
inline constexpr SectorRoutes::Gate Portals[] = {
    {0, Vashar, Catalog[0].portal}, {0, Korrath, Catalog[1].portal}, {0, Sylith, Catalog[2].portal},
    {Vashar, 0, Exit}, {Korrath, 0, Exit}, {Sylith, 0, Exit}
};

constexpr const SectorRoutes::Gate* portal(Id location, Id open)
{
    if (find(location)) return &Portals[3 + location - Vashar];
    return !location && find(open) ? &Portals[open - Vashar] : nullptr;
}

inline const SectorRoutes::Gate* departure(const Ship& ship, Id open)
{
    const auto* gate = portal(ship.map, open);
    if (gate && (ship.position() - gate->position).squared() <= JumpRadius * JumpRadius) return gate;
    return SectorRoutes::nearby(ship.map, ship.position());
}

inline const char* locationName(Id map)
{
    if (const auto* gate = find(map)) return gate->arena;
    const auto* sector = SectorRoutes::find(map);
    return sector ? sector->name : "";
}
}
