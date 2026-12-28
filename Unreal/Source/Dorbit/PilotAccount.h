#pragma once

#include "Encounter.h"
#include "StationRules.h"
#include <ctime>

namespace DorbitFlight
{
// A profile is owned by one authority slot. Tokens select a file on the
// server. Neither balances nor fittings are ever accepted from a client.
struct PilotAccount
{
    StationProfile profile;
    // Unspent production is deterministic from the last saved UTC boundary.
    // Keep an in-memory projection and checkpoint it with the next real save.
    Foundry production;

    static std::uint32_t now()
    {
        const auto seconds = std::time(nullptr);
        return seconds > 0 && seconds <= UINT32_MAX ? std::uint32_t(seconds) : 0u;
    }
    std::string path;
    ProfileKind kind = ProfileKind::Offline;
    StationResult result = StationResult::Ok;
    std::uint32_t handled = 0;
    int wait = 0, pendingTicks = 0;

    bool open(std::string file, ProfileKind source)
    {
        path = std::move(file);
        kind = source;
        profile.credits = 18000; // Map One test balance, enough for a second laser and one hunt.
        if (path.empty()) return true;
        ProfileFile store{path.c_str(), kind};
        result = store.load(profile);
        if (result == StationResult::Missing) result = store.create(profile);
        if (result != StationResult::Ok) return false;
        production = profile.foundry;
        return true;
    }

    void equip(SentinelPilot& pilot, bool spawn = false) const
    {
        pilot.credits = profile.credits;
        pilot.rounds = int(profile.ammo);
        pilot.lasers = int(profile.bay.installed());
        pilot.bay = profile.bay;
        pilot.boosts = profile.boosts;
        pilot.fittedDamage = profile.bay.damage(profile.skills.bonus(Skill::Targeting));
        pilot.multiplier = 1;
        pilot.cargo = profile.cargo;
        pilot.hunt = profile.hunt;
        pilot.points = profile.points;
        pilot.pulse = profile.arms.pulse;
        pilot.rockets.ammo = profile.arms.rockets;
        pilot.rockets.equip(profile.arms.capacity());
        pilot.skills = profile.skills;
        pilot.baseStats = profile.generators.stats(profile.skills.bonus(Skill::Capacitors),
            profile.skills.bonus(Skill::Harmonics));
        pilot.generators = pilot.boosts.stats(pilot.baseStats);
        if (spawn || pilot.kit.model != profile.kit.model) pilot.requested = pilot.repairing = false;
        pilot.kit = profile.kit;
        pilot.rockets.accuracyBonus = .01 * pilot.skills.bonus(Skill::Guidance);
        pilot.rockets.damageBonus = .01 * pilot.skills.bonus(Skill::Warheads);
        pilot.hull = spawn ? pilot.skills.hull() : std::fmin(pilot.hull, pilot.skills.hull());
        pilot.shield = spawn ? pilot.generators.shield : std::fmin(pilot.shield, pilot.generators.shield);
    }

    StationProfile checkpoint() const
    {
        auto next = profile;
        next.foundry = production;
        return next;
    }

    bool save(StationProfile next)
    {
        if (!next.valid()) return false;
        if (path.empty()) profile = next;
        else if (ProfileFile{path.c_str(), kind}.commit(profile, next) != StationResult::Ok) return false;
        production = profile.foundry;
        return true;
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
            const bool ammo = ammunitionChanged(pilot);
            const auto& old = profile.boosts.groups;
            const auto& live = pilot.boosts.groups;
            if (!ammo && old == live) return true;
            // Keep time-only changes in memory for up to five seconds on the
            // server. Checkpoint expiry immediately, even during rescue.
            const bool expired = (old[EngineBoost].remaining && !live[EngineBoost].remaining) ||
                (old[ShieldBoost].remaining && !live[ShieldBoost].remaining);
            const int interval = kind == ProfileKind::Offline ? 60 : (ammo ? 1 : 300);
            if (!flush && !expired && ++pendingTicks < interval) return true;
        }
        pendingTicks = 0;
        auto next = checkpoint();
        next.credits = pilot.credits;
        next.ammo = std::uint32_t(pilot.rounds);
        next.arms.pulse = pilot.pulse;
        next.arms.rockets = pilot.rockets.ammo;
        next.boosts = pilot.boosts;
        next.cargo = pilot.cargo;
        next.hunt = pilot.hunt;
        next.points = pilot.points;
        return save(next);
    }

    bool request(const Input& input, Ship& ship, SentinelPilot& pilot, int slot, std::uint32_t utc = now())
    {
        // Only the authority supplies time. Never rewind across a clock adjustment.
        // Bound catch-up independently for each pilot and avoid per-tick disk writes.
        if (utc > production.lastUtc)
        {
            // Preserve a buffered guest ammo debit before crossing a delivery
            // boundary. After it, manifest removal and cargo form one save.
            if (profile.shipment.sequence && utc >= profile.shipment.arrival && !settle(pilot, true))
                return false;
            const bool bootstrap = !production.started();
            if (!production.advance(utc, 64) && !production.valid()) return false;
            if (profile.shipment.sequence && production.lastUtc >= profile.shipment.arrival)
            {
                auto next = checkpoint();
                next.shipment.deliver(next.cargo);
                if (!save(next)) return false;
                pilot.cargo = profile.cargo;
            }
            else if (bootstrap && !save(checkpoint())) return false;
        }
        if (wait) --wait;
        if (!input.action || input.request <= handled || input.life != ship.life) return true;
        handled = input.request;
        const StationVisit visit{ship.docked != 0, !pilot.respawn, (360 - pilot.shieldDelay) / 60.};
        if (wait)
        {
            result = StationResult::Busy;
            return true;
        }
        wait = 6;
        if (!settle(pilot, true)) return false;
        if (input.action == Repair)
        {
            if (!visit.alive) result = StationResult::Dead;
            else if (visit.docked) result = StationResult::Docked;
            else if (pilot.kit.model && (ship.position() - Outpost01).squared() > OutpostRadius * OutpostRadius)
            {
                if (pilot.hull >= pilot.skills.hull()) result = StationResult::Repaired;
                else if (ship.locked || pilot.shieldDelay > 60 || input.fire) result = StationResult::CombatLock;
                else
                {
                    pilot.requested = !pilot.requested;
                    result = pilot.requested ? StationResult::RobotStarted : StationResult::RobotStopped;
                }
            }
            else if (!visit.canService(ship)) result = StationResult::OutOfService;
            else if (!input.transaction || input.transaction > ProfileLimit) result = StationResult::Invalid;
            else if (input.transaction <= profile.revision) result = StationResult::Duplicate;
            else if (input.transaction != profile.revision + 1) result = StationResult::OutOfSequence;
            else
            {
                auto next = checkpoint();
                next.credits -= repairCost(pilot.hull, next.credits, pilot.skills.hull());
                next.hunt.settle(next.credits, next.points);
                ++next.revision;
                if (!save(next)) return false;
                equip(pilot);
                pilot.requested = pilot.repairing = false;
                pilot.hull = pilot.skills.hull();
                pilot.shield = pilot.generators.shield;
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
            pilot.requested = pilot.repairing = false;
            pilot.contributed = 0;
            result = StationResult::Ok;
            return true;
        }
        const bool usesFoundry = (input.action >= std::uint32_t(StationAction::Build) &&
            input.action <= std::uint32_t(StationAction::ResetSkills)) ||
            (input.action >= std::uint32_t(StationAction::Dispatch) &&
             input.action <= std::uint32_t(StationAction::LastRobot));
        if (usesFoundry && production.lastUtc < utc)
        {
            result = StationResult::CatchingUp;
            return true;
        }
        auto next = checkpoint();
        result = applyStation(next, visit, ship, static_cast<StationAction>(input.action), input.transaction,
            input.batches, production.lastUtc, input.manifest);
        if (result != StationResult::Ok) return true;
        const bool changedFitting = next.bay.slots != profile.bay.slots || next.arms.fitted != profile.arms.fitted ||
            next.kit.model != profile.kit.model || next.kit.controller != profile.kit.controller ||
            next.generators.slots != profile.generators.slots;
        if (!save(next)) return false;
        if (changedFitting) pilot.requested = pilot.repairing = false;
        equip(pilot);
        return true;
    }

    void describe(EncounterView& view) const
    {
        view.stored = profile.owned - profile.fitted;
        view.racks = profile.arms.owned;
        view.foundry = production;
        view.skills = profile.skills;
        view.kit = profile.kit;
        view.generators = profile.generators;
        view.bay = profile.bay;
        view.shipment = profile.shipment;
        view.hold = profile.cargo;
        view.sale = static_cast<std::uint32_t>(cargoValue(profile.cargo));
        view.revision = profile.revision;
        view.handled = handled;
        view.result = static_cast<std::uint32_t>(result);
    }
};
}
