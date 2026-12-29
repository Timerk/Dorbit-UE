#pragma once

#include "GateSession.h"

#include "Encounter.h"
#include "StationRules.h"
#include <ctime>

namespace DorbitFlight
{
// Rebuild the private inventory from the wire for the HUD and the same
// cross-hull ownership and capacity checks used on saved records.
inline StationProfile ownerProfile(const EncounterView& view)
{
    StationProfile p;
    p.yard = view.yard;
    p.campaign = view.campaign.state;
    p.jobs = view.jobs.state;
    p.gates = view.gate.progress;
    p.expedition = view.expedition.state;
    p.engineering = view.engineering;
    p.utilities = view.utilities;
    p.premium = view.premium;
    p.controllers = view.controllers;
    p.credits = view.credits;
    p.ammo = std::uint32_t(view.rounds);
    p.owned = view.owned;
    p.revision = view.revision;
    p.cargo = view.hold;
    p.hunt = view.hunt;
    p.hunts = view.hunts;
    p.points = view.points;
    p.arms = {view.pulse, view.rockets, view.racks, view.capacity == 3 ? 1u : view.capacity == 5 ? 2u : 0u};
    p.foundry = view.foundry;
    p.skills = view.skills;
    p.kit = view.kit;
    p.generators = view.generators;
    p.bay = view.bay;
    p.shipment = view.shipment;
    p.boosts = view.boosts;
    const auto fit = shipLoadout(p, p.yard.active);
    p.fitted = std::uint32_t(std::count(fit.lasers.begin(), fit.lasers.end(), 1u));
    return p;
}

inline bool validOwner(const EncounterView& view, const Ship& ship)
{
    const auto p = ownerProfile(view);
    if (!view.campaign.valid() ||
        (view.campaign.intercept && Campaign::Steps[view.campaign.intercept - 1].map != int(ship.map)) ||
        !view.jobs.valid() || !view.gate.valid(ship.map, ship.rescue != 0) ||
        !view.expedition.valid(p.campaign) || (view.expedition.ticks &&
            (Expedition::index(ship.map) < 0 || ship.rescue || ship.docked)) ||
        !p.valid() || view.capacity != std::uint32_t(p.arms.capacity()) ||
        view.stored != storedLaser(p, 1) || view.cargo != int(cargoUnits(p.cargo))) return false;
    const auto stats = shipStats(p);
    const auto equipped = p.boosts.stats(stats.generators);
    return ship.model == p.yard.active && ship.speed == equipped.speedCm() && view.lasers == int(stats.lasers) &&
        view.pilotShield >= 0 && view.pilotShield <= float(equipped.shield) &&
        view.pilotHull >= 0 && view.pilotHull <= float(stats.hull);
}

// Only isolated test authorities and scripted guests use the funded start.
enum class PilotStart { Standard, Automation };

// A profile is owned by one authority slot. Tokens select a file on the
// server. Neither balances nor fittings are ever accepted from a client.
struct PilotAccount
{
    StationProfile profile;
    // Unspent production is deterministic from the last saved UTC boundary.
    // Keep an in-memory projection and checkpoint it with the next real save.
    Foundry production;
    Campaign::Scan scan{};
    RollCall::Attempt attempt{};
    Expedition::Scan survey{};
    Expedition::Network* shared = nullptr;
    std::uint32_t flightTick = 0, supplyTicks = 0;

    Expedition::Stages stages() const
    {
        if (shared) return shared->stages();
        Expedition::Network solo;
        solo.update(profile.campaign, profile.expedition);
        return solo.stages();
    }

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

    bool open(std::string file, ProfileKind source, PilotStart start = PilotStart::Standard)
    {
        path = std::move(file);
        kind = source;
        profile = {};
        if (start == PilotStart::Automation) profile.credits = 18000;
        if (path.empty()) return true;
        ProfileFile store{path.c_str(), kind};
        result = store.load(profile);
        if (result == StationResult::Missing) result = store.create(profile);
        if (result != StationResult::Ok) return false;
        production = profile.foundry;
        auto next = profile;
        if (Hunts::settle(next))
        {
            result = store.commit(profile, next);
            if (result != StationResult::Ok) return false;
        }
        return true;
    }

    void equip(SentinelPilot& pilot, bool spawn = false) const
    {
        pilot.credits = profile.credits;
        pilot.rounds = int(profile.ammo);
        const auto stats = shipStats(profile);
        pilot.model = profile.yard.active;
        pilot.expandedHold = profile.utilities.hulls[pilot.model].fitted & Utilities::Hold;
        pilot.lasers = int(stats.lasers);
        pilot.laserSlots = shipLoadout(profile, pilot.model).lasers;
        pilot.laserGrades = profile.engineering.fitted[pilot.model].lasers;
        pilot.boosts = profile.boosts;
        pilot.fittedDamage = stats.damage;
        pilot.multiplier = 1;
        pilot.cargo = profile.cargo;
        pilot.hunt = profile.hunt;
        pilot.hunts = profile.hunts;
        pilot.campaign = profile.campaign;
        pilot.jobs = profile.jobs;
        pilot.gates = profile.gates;
        pilot.expedition = profile.expedition;
        pilot.points = profile.points;
        pilot.pulse = profile.arms.pulse;
        pilot.rockets.ammo = profile.arms.rockets;
        pilot.rockets.equip(profile.arms.capacity());
        pilot.skills = profile.skills;
        pilot.baseStats = stats.generators;
        pilot.generators = pilot.boosts.stats(pilot.baseStats);
        if (spawn || pilot.kit.model != profile.kit.model) pilot.requested = pilot.repairing = false;
        pilot.kit = profile.kit;
        pilot.rockets.accuracyBonus = .01 * pilot.skills.bonus(Skill::Guidance);
        pilot.rockets.damageBonus = .01 * pilot.skills.bonus(Skill::Warheads);
        pilot.hull = spawn ? pilot.maximumHull() : std::fmin(pilot.hull, pilot.maximumHull());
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
        const auto previous = profile.expedition;
        if (path.empty()) profile = next;
        else if (ProfileFile{path.c_str(), kind}.commit(profile, next) != StationResult::Ok) return false;
        if (shared) shared->update(profile.campaign, profile.expedition, previous);
        production = profile.foundry;
        return true;
    }

    // After physics and combat, before settlement. Neither prediction nor
    // reconnects replay these events. A partial scan lives only in this session.
    void progress(const Ship& ship, SentinelPilot& pilot, std::uint32_t tick)
    {
        // Check the live slots every tick before the server tests for
        // inventory changes. Spending can make room between kills.
        Hunts::settle(pilot);
        flightTick = tick;
        Campaign::Ledger book{pilot.campaign, pilot.credits, pilot.points, pilot.cargo, production};
        book.collect(pilot.salvaged);
        for (std::uint32_t i = 0; i < pilot.defeatedCount; ++i)
            book.kill(int(pilot.combatMap), ContactCatalog[std::uint32_t(pilot.defeated[i])].model);
        pilot.defeatedCount = pilot.salvaged = 0;
        book.tick(scan, int(ship.map), ship, flightTick, pilot.reload * TickSeconds);
        book.contract(Hunts::count(pilot) != 0);
        attempt.sample(pilot.jobs, ship, tick);
        survey.sample(pilot.expedition, ship, tick, pilot.reload > 0, stages(),
            pilot.credits, pilot.points, production);
    }

    void progress(const Ship& ship, SentinelPilot& pilot)
    {
        progress(ship, pilot, flightTick + 1);
    }

    bool inventoryChanged(const SentinelPilot& pilot) const
    {
        return pilot.credits != profile.credits || pilot.cargo != profile.cargo ||
            std::memcmp(&pilot.hunt, &profile.hunt, sizeof(pilot.hunt)) ||
            std::memcmp(&pilot.hunts, &profile.hunts, sizeof(pilot.hunts)) ||
            pilot.points != profile.points || pilot.campaign != profile.campaign ||
            pilot.jobs != profile.jobs || pilot.gates != profile.gates || pilot.victory ||
            pilot.expedition != profile.expedition;
    }

    // Match offline_store.gd's one-second ammo batch. Rewards, station
    // actions and normal shutdown flush immediately. Server debits must be
    // durable before a reconnect can observe a different balance.
    bool ammunitionChanged(const SentinelPilot& pilot) const
    {
        return pilot.rounds != int(profile.ammo) || pilot.pulse != profile.arms.pulse ||
            pilot.rockets.ammo != profile.arms.rockets;
    }

    bool settle(SentinelPilot& pilot, bool flush = false)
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
        auto next = combatCheckpoint(pilot);
        if (!pilot.victory) return save(next);
        if (!GalaxyGates::award(next, pilot.victory, pilot.wonItem) || !save(next)) return false;
        finishVictory(pilot);
        return true;
    }

    StationProfile combatCheckpoint(const SentinelPilot& pilot) const
    {
        auto next = checkpoint();
        next.credits = pilot.credits;
        next.ammo = std::uint32_t(pilot.rounds);
        next.arms.pulse = pilot.pulse;
        next.arms.rockets = pilot.rockets.ammo;
        next.boosts = pilot.boosts;
        next.cargo = pilot.cargo;
        next.hunt = pilot.hunt;
        next.hunts = pilot.hunts;
        next.points = pilot.points;
        next.campaign = pilot.campaign;
        next.jobs = pilot.jobs;
        next.expedition = pilot.expedition;
        next.gates = pilot.gates;
        return next;
    }

    void finishVictory(SentinelPilot& pilot) const
    {
        pilot.credits = profile.credits;
        pilot.points = profile.points;
        pilot.pulse = profile.arms.pulse;
        pilot.victory = 0;
        pilot.wonItem = false;
    }

    bool request(const Input& input, Ship& ship, SentinelPilot& pilot, int slot, std::uint32_t utc = now(),
        GalaxyGates::Session* gates = nullptr)
    {
        if (!station(input, ship, pilot, slot, utc, gates)) return false;
        // Run after commands (including shutdown of either controller) and
        // before movement and fire. A docked pilot can be due on launch.
        if (supplyTicks < 60) ++supplyTicks;
        if (supplyTicks < 60 || ship.docked || ship.rescue || pilot.respawn || pilot.hull <= 0.) return true;
        supplyTicks = 0;
        if (!profile.utilities.hulls[profile.yard.active].enabled) return true;
        auto next = checkpoint();
        next.boosts = pilot.boosts;
        next.ammo = std::uint32_t(pilot.rounds);
        next.arms.pulse = pilot.pulse;
        if (!Utilities::supply(next)) return true;

        // Flush buffered guest shots and partial timer seconds only when
        // actually spending. Rebuild from the committed balance afterwards.
        if (!settle(pilot, true)) return false;
        next = checkpoint();
        if (!Utilities::supply(next)) return true;
        if (!save(next)) return false;
        pilot.credits = profile.credits;
        pilot.rounds = int(profile.ammo);
        pilot.pulse = profile.arms.pulse;
        pilot.cargo = profile.cargo;
        pilot.boosts = profile.boosts;
        pilot.generators = pilot.boosts.stats(pilot.baseStats);
        ship.speed = pilot.generators.speedCm();
        return true;
    }

    bool station(const Input& input, Ship& ship, SentinelPilot& pilot, int slot, std::uint32_t utc,
        GalaxyGates::Session* gates)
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
                if (!deliverShipment(next) || !save(next)) return false;
                pilot.cargo = profile.cargo;
            }
            else if (bootstrap && !save(checkpoint())) return false;
        }
        if (wait) --wait;
        // The server reviews trades after both pilots have settled this tick.
        if (tradeAction(input.action)) return true;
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
        if (input.action == std::uint32_t(StationAction::Jump))
        {
            const auto destination = input.batches - 1;
            if (gates && gates->relayJammed && !ship.map && !destination)
            {
                result = StationResult::RelayJammed;
                return true;
            }
            result = gates && (GalaxyGates::find(ship.map) || GalaxyGates::find(destination)) ?
                gates->jump(ship, pilot, slot, destination) : transfer(ship, pilot, slot, destination, stages());
            if (result == StationResult::Ok)
            {
                scan = {};
                survey = {};
                attempt = {};
            }
            return true;
        }
        if (input.action >= std::uint32_t(StationAction::GateSignal) && input.action <= std::uint32_t(StationAction::LastGate))
        {
            if (!gates || !input.valid() || slot < 0 || slot >= Capacity || !ship.id || ship.id != pilot.id ||
                gates->keys[slot] == GalaxyGates::Key{}) result = StationResult::Invalid;
            else if (input.transaction && input.transaction <= profile.revision) result = StationResult::Duplicate;
            else if (gates->defending && input.action >= std::uint32_t(StationAction::GateAssemble))
                result = StationResult::GateBusy;
            else
            {
                auto next = checkpoint();
                auto staged = gates->run;
                const bool build = input.action >= std::uint32_t(StationAction::GateAssemble);
                const auto map = GalaxyGates::Vashar + input.action -
                    std::uint32_t(build ? StationAction::GateAssemble : StationAction::GateSignal);
                result = GalaxyGates::stationResult(staged.request(
                    build ? GalaxyGates::Action::Assemble : GalaxyGates::Action::Accept,
                    map, ship.id, visit.alive && !ship.rescue, input.transaction, next.revision, next.gates));
                if (result == StationResult::Ok)
                {
                    if (!save(next)) return false;
                    pilot.gates = profile.gates;
                    gates->run = std::move(staged);
                }
            }
            return true;
        }
        if (input.action == Repair)
        {
            if (!visit.alive) result = StationResult::Dead;
            else if (visit.docked) result = StationResult::Docked;
            else if (pilot.kit.model && (ship.map || (ship.position() - Outpost01).squared() > OutpostRadius * OutpostRadius))
            {
                if (pilot.hull >= pilot.maximumHull()) result = StationResult::Repaired;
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
                next.credits -= repairCost(pilot.hull, next.credits, pilot.maximumHull());
                Hunts::settle(next);
                ++next.revision;
                if (!save(next)) return false;
                equip(pilot);
                pilot.requested = pilot.repairing = false;
                pilot.hull = pilot.maximumHull();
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
        const bool returning = input.action == std::uint32_t(StationAction::ReturnToStation);
        if (returning || input.action == Dock || input.action == Launch)
        {
            if (returning)
            {
                // Dorbit flight_session.gd dock_request is an explicit retreat,
                // including during combat. Ordinary docking still requires a
                // stopped ship at the outpost. Never bypass a rescue timer.
                if (!input.valid() || slot < 0 || slot >= Capacity || !ship.id || ship.id != pilot.id ||
                    ship.life != pilot.life || pilot.escort || ship.docked || input.fire ||
                    (ship.rescue != std::uint32_t(pilot.respawn)))
                {
                    result = StationResult::Invalid;
                    return true;
                }
                if (GalaxyGates::find(ship.map))
                {
                    if (!gates || gates->keys[slot] == GalaxyGates::Key{} ||
                        gates->run.status(gates->keys[slot]).map != ship.map ||
                        !gates->run.depart(gates->keys[slot], ship.rescue != 0))
                    {
                        result = StationResult::Invalid;
                        return true;
                    }
                }
                else if (!SectorRoutes::find(ship.map))
                {
                    result = StationResult::Invalid;
                    return true;
                }
                // Queued commands carry the old life. A projectile that
                // already spent its ammunition cannot hit a home-sector ID.
                pilot.rockets.unload();
                pilot.rockets.pendingCount = 0;
                pilot.arenaContributed = 0;
                pilot.intercept = 0;
                pilot.warningTicks = 0;
                scan = {};
                survey = {};
                attempt = {};
            }
            else if (!(input.action == Dock ? visit.canDock(ship) : visit.canLaunch()))
            {
                result = StationResult::OutOfService;
                return true;
            }
            const auto energy = ship.energy;
            const auto cooldown = ship.cooldown;
            const auto locked = ship.locked;
            const auto jumpCooldown = ship.jumpCooldown;
            ship = Ship{ship.id};
            ship.y = slot % 2 * 480.f;
            ship.z = slot / 2 * 800.f;
            ship.docked = returning || input.action == Dock;
            ship.rescue = pilot.respawn;
            ship.jumpCooldown = jumpCooldown;
            ship.model = pilot.model;
            ship.speed = pilot.generators.speedCm();
            ship.energy = energy;
            ship.cooldown = cooldown;
            ship.locked = locked;
            ship.life = ++pilot.life;
            pilot.requested = pilot.repairing = false;
            pilot.contributed = 0;
            result = StationResult::Ok;
            return true;
        }
        const bool usesFoundry = input.action == std::uint32_t(StationAction::Engineer) ||
            input.action == std::uint32_t(StationAction::SkipGroundwork) ||
            (input.action >= std::uint32_t(StationAction::Build) &&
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
        const bool switched = next.yard.active != profile.yard.active;
        const bool changedFitting = switched || next.yard.lasers != profile.yard.lasers ||
            next.yard.generators != profile.yard.generators || next.bay.slots != profile.bay.slots || next.arms.fitted != profile.arms.fitted ||
            next.kit.model != profile.kit.model || next.kit.controller != profile.kit.controller ||
            next.generators.slots != profile.generators.slots;
        if (next.campaign != profile.campaign) scan = {};
        if (next.jobs.tracked != profile.jobs.tracked) attempt = {};
        if (!save(next)) return false;
        if (changedFitting) pilot.requested = pilot.repairing = false;
        equip(pilot);
        ship.speed = pilot.generators.speedCm();
        if (switched)
        {
            // Invalidate queued commands for the previous ship. Preserve
            // absolute charge, damage clocks, energy and weapon cooldowns.
            ship.life = ++pilot.life;
            ship.model = pilot.model;
            ship.vx = ship.vy = ship.vz = 0;
            ship.boost = ship.cruising = ship.braking = ship.burst = 0;
            pilot.rockets.unload();
        }
        return true;
    }

    void describe(EncounterView& view) const
    {
        view.gate.progress = profile.gates;
        view.owned = profile.owned;
        view.engineering = profile.engineering;
        view.utilities = profile.utilities;
        view.premium = profile.premium;
        view.controllers = profile.controllers;
        view.yard = profile.yard;
        view.stored = storedLaser(profile, 1);
        view.campaign = {profile.campaign, flightTick, scan.ticks, scan.channel, view.campaign.intercept};
        view.jobs = {profile.jobs, attempt.activity};
        view.expedition = {profile.expedition, stages(), std::int8_t(survey.slot), std::uint8_t(survey.ticks)};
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
