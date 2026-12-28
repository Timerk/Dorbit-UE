#pragma once

#include "SectorRoutes.h"
#include "StationRules.h"
#include "SentinelRules.h"

namespace DorbitFlight
{
inline void arriveAt(Ship& ship, SentinelPilot& pilot, std::uint32_t destination, Vector position)
{
    using namespace SectorRoutes;
    ship.map = destination;
    ship.jumpCooldown = StabilizingTicks;
    place(ship, position);
    ship.life = ++pilot.life;
    pilot.exposure = 0;
    pilot.contributed = 0;
    pilot.arenaContributed = 0;
    pilot.position = ship.position();
    pilot.rockets.unload();
    pilot.rockets.pendingCount = 0;
    pilot.volley = Volley::Idle;
    pilot.launched = false;
}

inline void arrive(Ship& ship, SentinelPilot& pilot, int slot, const SectorRoutes::Gate& entry)
{
    arriveAt(ship, pilot, entry.source, SectorRoutes::arrival(entry, slot));
}

// The caller authenticates the pilot, enforces request ordering and checks
// the life on this command. A client supplies only the destination ID.
inline StationResult transfer(Ship& ship, SentinelPilot& pilot, int slot, std::uint32_t destination,
    const Expedition::Stages& stages = {})
{
    using namespace SectorRoutes;
    if (ship.rescue || pilot.respawn) return StationResult::Dead;
    if (ship.docked) return StationResult::Docked;
    if (slot < 0 || slot >= Capacity) return StationResult::Invalid;
    Vector position{};
    if (destination == ship.map)
    {
        if (Expedition::index(ship.map) < 0) return StationResult::Invalid;
        if (stages[ship.map] == 3) return StationResult::RelayJammed;
        if (stages[ship.map] != 2) return StationResult::RelayOffline;
        if (ship.jumpCooldown) return StationResult::Stabilizing;
        if (ship.locked || pilot.shieldDelay > 60) return StationResult::CombatLock;
        const int from = Expedition::endpoint(ship);
        if (from < 0) return StationResult::RelayRange;
        position = Expedition::location(ship.map, from == Expedition::Hub ? Expedition::Beacon : Expedition::Hub)
            + Vector{0., (slot % 5 - 2) * 700., (slot / 5) * 700.};
    }
    else
    {
        const auto* departure = SectorRoutes::link(ship.map, destination);
        const auto* entry = SectorRoutes::link(destination, ship.map);
        if (!departure || !entry) return StationResult::Invalid;
        if (nearby(ship.map, ship.position()) != departure) return StationResult::OutOfRange;
        if (ship.jumpCooldown) return StationResult::Stabilizing;
        position = arrival(*entry, slot);
    }

    arriveAt(ship, pilot, destination, position);
    return StationResult::Ok;
}
}
