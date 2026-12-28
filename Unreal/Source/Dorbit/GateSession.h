#pragma once

#include "GateRun.h"
#include "SectorTransfer.h"

namespace DorbitFlight::GalaxyGates
{
inline StationResult stationResult(Result result)
{
    using S = StationResult;
    switch (result)
    {
    case Result::Ok: return S::Ok;
    case Result::Dead: return S::Dead;
    case Result::Stale: return S::OutOfSequence;
    case Result::AlreadyActive: return S::SignalActive;
    case Result::AlreadyDone: return S::SignalDone;
    case Result::Busy: return S::GateBusy;
    case Result::NeedParts: return S::NeedParts;
    case Result::Closed: return S::GateClosed;
    case Result::NoLives: return S::NoLives;
    case Result::Sealed: return S::Sealed;
    case Result::Docked: return S::Docked;
    case Result::Stabilizing: return S::Stabilizing;
    case Result::OutOfRange: return S::OutOfRange;
    default: return S::Invalid;
    }
}

struct Session
{
    Run run;
    bool defending = false, relayJammed = false;
    std::array<Key, Capacity> keys{};

    void bind(int slot, Key key)
    {
        run.depart(keys[slot], false);
        keys[slot] = key;
    }

    StationResult jump(Ship& ship, SentinelPilot& pilot, int slot, Id destination)
    {
        if (slot < 0 || slot >= Capacity || !ship.id || ship.id != pilot.id) return StationResult::Invalid;
        const auto result = run.jump(keys[slot], {ship.map, destination, ship.position(),
            !ship.rescue && !pilot.respawn, ship.docked != 0, ship.jumpCooldown});
        if (result != Result::Ok) return stationResult(result);
        arrive(ship, pilot, slot, {destination, ship.map, destination ? Exit : find(ship.map)->portal});
        return StationResult::Ok;
    }
};
}
