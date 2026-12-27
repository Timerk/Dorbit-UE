#pragma once

#include "Encounter.h"
#include "StationRules.h"

namespace DorbitFlight
{
// A profile is owned by one authority slot. Tokens select a file on the
// server. Neither balances nor fittings are ever accepted from a client.
struct PilotAccount
{
    StationProfile profile;
    std::string path;
    ProfileKind kind = ProfileKind::Offline;
    StationResult result = StationResult::Ok;
    std::uint32_t handled = 0;
    int wait = 0, pendingAmmoTicks = 0;

    bool open(std::string file, ProfileKind source)
    {
        path = std::move(file);
        kind = source;
        profile.credits = 18000; // Map One test balance, enough for a second laser and one hunt.
        if (path.empty()) return true;
        ProfileFile store{path.c_str(), kind};
        result = store.load(profile);
        if (result == StationResult::Missing) result = store.create(profile);
        return result == StationResult::Ok;
    }

    void equip(SentinelPilot& pilot) const
    {
        pilot.credits = profile.credits;
        pilot.rounds = int(profile.ammo);
        pilot.lasers = int(profile.fitted);
        pilot.multiplier = 1;
        pilot.cargo = profile.cargo;
        pilot.hunt = profile.hunt;
        pilot.points = profile.points;
        pilot.pulse = profile.arms.pulse;
        pilot.rockets.ammo = profile.arms.rockets;
        pilot.rockets.equip(profile.arms.capacity());
    }

    bool save(StationProfile next)
    {
        if (!next.valid()) return false;
        if (path.empty())
        {
            profile = next;
            return true;
        }
        return ProfileFile{path.c_str(), kind}.commit(profile, next) == StationResult::Ok;
    }

    bool inventoryChanged(const SentinelPilot& pilot) const
    {
        return pilot.credits != profile.credits || pilot.cargo != profile.cargo ||
            pilot.hunt.run != profile.hunt.run || pilot.hunt.progress != profile.hunt.progress ||
            pilot.points != profile.points;
    }

    // Match offline_store.gd's one-second ammo batch. Rewards, station
    // actions and normal shutdown flush immediately. Server debits must be
    // durable before a reconnect can observe a different balance.
    bool ammunitionChanged(const SentinelPilot& pilot) const
    {
        return pilot.rounds != int(profile.ammo) || pilot.pulse != profile.arms.pulse ||
            pilot.rockets.ammo != profile.arms.rockets;
    }

    bool settle(const SentinelPilot& pilot, bool flush = false)
    {
        if (!inventoryChanged(pilot))
        {
            if (!ammunitionChanged(pilot)) return true;
            if (kind == ProfileKind::Offline && !flush && ++pendingAmmoTicks < 60) return true;
        }
        pendingAmmoTicks = 0;
        auto next = profile;
        next.credits = pilot.credits;
        next.ammo = std::uint32_t(pilot.rounds);
        next.arms.pulse = pilot.pulse;
        next.arms.rockets = pilot.rockets.ammo;
        next.cargo = pilot.cargo;
        next.hunt = pilot.hunt;
        next.points = pilot.points;
        return save(next);
    }

    bool request(const Input& input, Ship& ship, SentinelPilot& pilot, int slot)
    {
        if (wait) --wait;
        if (!input.action || input.request <= handled || input.life != ship.life) return true;
        if (!settle(pilot, true)) return false;
        handled = input.request;
        const StationVisit visit{ship.docked != 0, !pilot.respawn, (360 - pilot.shieldDelay) / 60.};
        if (wait)
        {
            result = StationResult::Busy;
            return true;
        }
        wait = 6;
        if (input.action == Repair)
        {
            if (!visit.alive) result = StationResult::Dead;
            else if (visit.docked) result = StationResult::Docked;
            else if (!visit.canService(ship)) result = StationResult::OutOfService;
            else if (!input.transaction || input.transaction > ProfileLimit) result = StationResult::Invalid;
            else if (input.transaction <= profile.revision) result = StationResult::Duplicate;
            else if (input.transaction != profile.revision + 1) result = StationResult::OutOfSequence;
            else
            {
                auto next = profile;
                next.credits -= repairCost(pilot.hull, next.credits);
                next.hunt.settle(next.credits, next.points);
                ++next.revision;
                if (!save(next)) return false;
                equip(pilot);
                pilot.hull = 116000.;
                pilot.shield = 1000.;
                pilot.reload = pilot.shieldDelay = pilot.exposure = 0;
                pilot.rockets.unload();
                ship.energy = 100;
                ship.boost = ship.cruising = ship.braking = ship.locked = ship.burst = ship.cooldown = 0;
                ship.vx = ship.vy = ship.vz = 0;
                result = StationResult::Ok;
            }
            return true;
        }
        if (input.action == Dock || input.action == Launch)
        {
            if (!(input.action == Dock ? visit.canDock(ship) : visit.canLaunch()))
            {
                result = StationResult::OutOfService;
                return true;
            }
            const auto energy = ship.energy;
            const auto cooldown = ship.cooldown;
            const auto locked = ship.locked;
            ship = Ship{ship.id};
            ship.y = slot % 2 * 480.f;
            ship.z = slot / 2 * 800.f;
            ship.docked = input.action == Dock;
            ship.energy = energy;
            ship.cooldown = cooldown;
            ship.locked = locked;
            ship.life = ++pilot.life;
            pilot.contributed = false;
            result = StationResult::Ok;
            return true;
        }
        auto next = profile;
        result = applyStation(next, visit, ship, static_cast<StationAction>(input.action), input.transaction,
            input.batches);
        if (result != StationResult::Ok) return true;
        if (!save(next)) return false;
        equip(pilot);
        return true;
    }

    void describe(EncounterView& view) const
    {
        view.stored = profile.owned - profile.fitted;
        view.racks = profile.arms.owned;
        view.sale = static_cast<std::uint32_t>(cargoValue(profile.cargo));
        view.revision = profile.revision;
        view.handled = handled;
        view.result = static_cast<std::uint32_t>(result);
    }
};
}
