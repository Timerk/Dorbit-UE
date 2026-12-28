#pragma once

#include "SectorRoutes.h"
#include "StationRules.h"
#include "SentinelRules.h"

namespace DorbitFlight
{
inline void arrive(Ship& ship, SentinelPilot& pilot, int slot, const SectorRoutes::Gate& entry)
{
    using namespace SectorRoutes;
    ship.map = entry.source;
    ship.jumpCooldown = StabilizingTicks;
    place(ship, arrival(entry, slot));
    ship.life = ++pilot.life;
    pilot.exposure = 0;
    pilot.contributed = 0;
    pilot.position = ship.position();
    pilot.rockets.unload();
    pilot.rockets.pendingCount = 0;
    pilot.volley = Volley::Idle;
    pilot.launched = false;
}

// The caller authenticates the pilot, enforces request ordering and checks
// the life on this command. A client supplies only the destination ID.
inline StationResult transfer(Ship& ship, SentinelPilot& pilot, int slot, std::uint32_t destination)
{
    using namespace SectorRoutes;
    if (ship.rescue || pilot.respawn) return StationResult::Dead;
    if (ship.docked) return StationResult::Docked;
    const auto* departure = SectorRoutes::link(ship.map, destination);
    const auto* entry = SectorRoutes::link(destination, ship.map);
    if (!departure || !entry || slot < 0 || slot >= Capacity) return StationResult::Invalid;
    if (nearby(ship.map, ship.position()) != departure) return StationResult::OutOfRange;
    if (ship.jumpCooldown) return StationResult::Stabilizing;

    arrive(ship, pilot, slot, *entry);
    return StationResult::Ok;
}
}
