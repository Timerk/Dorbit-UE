#pragma once

#include "SectorRoutes.h"

#include "GateRun.h"
#include "SentinelRules.h"
#include "LaserBay.h"
#include "Shipment.h"
#include "FoundryRules.h"
#include <tuple>

namespace DorbitFlight
{
// Visibility through the same axis-aligned station boxes and rock spheres as flight.
inline bool clearSegment(Field field, Vector start, Vector end)
{
    const Vector travel = end - start;
    for (int i = 0; i < field.count; ++i)
    {
        const auto& c = field.shapes[i];
        const Vector delta = start - c.position;
        if (c.radius > 0.)
        {
            const double t = travel.squared() ? std::fmax(0., std::fmin(1., -delta.dot(travel) / travel.squared())) : 0.;
            if ((delta + travel * t).squared() <= c.radius * c.radius) return false;
            continue;
        }
        double enter = 0., leave = 1.;
        auto overlaps = [&](double position, double direction, double extent)
        {
            if (direction == 0.) return std::abs(position) <= extent;
            const double a = (-extent - position) / direction;
            const double b = (extent - position) / direction;
            enter = std::fmax(enter, std::fmin(a, b));
            leave = std::fmin(leave, std::fmax(a, b));
            return enter <= leave;
        };
        if (overlaps(delta.x, travel.x, c.extent.x) && overlaps(delta.y, travel.y, c.extent.y) &&
            overlaps(delta.z, travel.z, c.extent.z)) return false;
    }
    return true;
}

struct Point
{
    float x = 0, y = 0, z = 0;
    Point() = default;
    Point(Vector v) : x(float(v.x)), y(float(v.y)), z(float(v.z)) {}
};

// In roster order. Health, posture and incoming fire are shared. Each owner
// gets their warning, credit share and one drop per source, favoring parts.
struct ContactView
{
    Point position, facing;
    float shield = 0, hull = 0;
    std::uint32_t id = 0;
    Species species = Species::Sentinel;
    std::uint32_t life = 0, respawn = 0, target = 0;
    LancePhase phase = LancePhase::Idle;
    std::uint32_t warning = 0, share = 0, shots = 0, incoming = 0;
    Point bolts[MaxBolts]{}, drop;
    std::uint32_t loot = 0, returning = 0;
    bool available() const { return id && !respawn && !returning; }
};

// Owner-only inventory. Event counters let clients skip intermediate snapshots
// without reapplying a volley or paying a reward on the client.
struct CampaignView
{
    Campaign::State state{};
    std::uint32_t tick = 0; // Authority clock for moving sites.
    std::uint16_t scanning = 0;
    Campaign::Channel channel = Campaign::Channel::Unset;
    std::uint8_t intercept = 0;

    bool valid() const
    {
        if (!state.valid() || intercept > Campaign::Count || intercept > state.step + 1) return false;
        if (intercept)
        {
            const auto& m = Campaign::Steps[intercept - 1];
            if (!m.site.intercept && !(m.type == Campaign::Type::Kill && std::string_view(m.kind) == "Scout"))
                return false;
        }
        if (!scanning) return channel == Campaign::Channel::Unset;
        const auto* m = state.current();
        return m && m->type == Campaign::Type::Scan && scanning < m->required * 60 &&
            (m->site.choice ? channel == Campaign::Channel::Private || channel == Campaign::Channel::Public :
                channel == Campaign::Channel::Unset);
    }
};

inline bool finitePoint(Point p)
{
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}

// Owner-only visual data, in launch order. Hit rolls and damage stay on
// the authority. A partial salvo retains the original fan slots.
struct RocketView
{
    Point position;
    std::uint32_t target = 0, encounter = 0;
    std::uint16_t age = 0;
    std::uint8_t index = 0, count = 0;

    bool valid(std::size_t roster) const
    {
        return target && target <= roster && encounter && age <= 480 &&
            index < count && count <= 5 && finitePoint(position);
    }

    // Another pilot or a later laser can retire the target after this
    // rack's tick. Keep the pending count, but never retarget the effect.
    bool tracks(const std::array<ContactView, MaxContacts>& contacts) const
    {
        if (!valid(contacts.size())) return false;
        const auto& unit = contacts[target - 1];
        return unit.id == target && unit.available() && unit.life == encounter;
    }
};

struct EncounterView
{
    Point target{Vector{7150, -1150, 300}}, drop, bolt;
    float shield = 2000, hull = 4000, pilotShield = 1000, pilotHull = 116000;
    std::uint32_t encounter = 1, life = 0, shots = 0, kills = 0, credits = 0, attacker = 0;
    int respawn = 0, rescue = 0, rounds = 100, share = 0, cargo = 0, loot = 0;
    Volley volley = Volley::Idle;
    LancePhase phase = LancePhase::Idle;
    int warning = 0, incoming = 0, lasers = 4;
    std::uint32_t stored = 0, sale = 0, revision = 0, handled = 0, result = 0;
    std::uint32_t exposure = 0;
    Hunts::Run hunt{};
    std::uint32_t points = 0;
    std::array<std::uint32_t, 3> pulse{};
    RocketAmmo rockets{};
    std::array<std::uint32_t, 2> racks{};
    std::uint32_t singleCooldown = 0, launcherCooldown = 0, capacity = 0, loaded = 0, loading = 0;
    std::uint32_t launcherType = 4, handledPress = 0, hits = 0, missed = 0, inFlight = 0;
    RocketResult rocketResult = RocketResult::Idle;
    Point projectile;
    Foundry foundry{};
    Research skills{};
    RepairKit kit{};
    std::uint32_t repairing = 0;
    Generators generators{};
    LaserBay bay{};
    Shipment shipment{};
    Cargo hold{};
    ResourceBoosts boosts{};

    // Keep the original opening-guard fields above for the tour and pair.
    std::array<ContactView, MaxContacts> contacts{};
    std::uint32_t shotTarget = 0, hitTarget = 0, projectileTarget = 0, projectileLife = 0;
    std::uint32_t owned = 1; // Total Tern I units, including parked fittings.
    Shipyard yard{};
    CampaignView campaign{};
    RollCall::View jobs{};
    GalaxyGates::View gate{};
    Hunts::Slots hunts{};
    TradeView trade{};
    Expedition::View expedition{};
    Engineering::State engineering{};
    Assault::View assault{};
    Utilities::State utilities{};
    std::array<RocketView, std::tuple_size_v<decltype(RocketWeapons::pending)>> projectiles{};
    std::uint32_t premium = 0;
    GalaxyGates::DropView drops{};

    unsigned contactCount(std::uint32_t map) const { return rosterSize(map, contacts[WorldContacts].id != 0); }
};

// Active projectiles belong to this map. Historical shot and hit counters
// can still name the last target on the far side of a jump.
inline bool validRoster(const EncounterView& view, std::uint32_t map)
{
    const auto count = view.contactCount(map);
    if (!count || !view.assault.valid() || view.drops.closed > GalaxyGates::DropView::Exhausted ||
        (view.drops.closed && view.gate.map)) return false;
    unsigned raiders = 0, drones = 0;
    if (view.shotTarget > MaxContacts || view.hitTarget > MaxContacts ||
        (view.shots && !view.shotTarget) || (view.hits && !view.hitTarget) ||
        view.inFlight > view.projectiles.size()) return false;
    for (std::size_t i = 0; i < view.projectiles.size(); ++i)
    {
        const auto& shot = view.projectiles[i];
        if (i < view.inFlight)
        {
            if (!shot.valid(count)) return false;
        }
        else if (shot.target || shot.encounter || shot.age || shot.index || shot.count ||
            shot.position.x != 0.f || shot.position.y != 0.f || shot.position.z != 0.f) return false;
    }
    const RocketView empty{};
    const auto& newest = view.inFlight ? view.projectiles[view.inFlight - 1] : empty;
    if (view.projectileTarget != newest.target || view.projectileLife != newest.encounter ||
        view.projectile.x != newest.position.x || view.projectile.y != newest.position.y ||
        view.projectile.z != newest.position.z) return false;
    const auto* arena = GalaxyGates::find(map);
    for (std::uint32_t i = 0; i < MaxContacts; ++i)
    {
        const auto& unit = view.contacts[i];
        const auto parts = view.drops.parts[i];
        if (parts && (parts > 7 || map < 1 || map > 3 || !unit.loot)) return false;
        if (i >= count)
        {
            if (unit.id || unit.loot || unit.returning || unit.incoming) return false;
            continue;
        }
        const bool fleet = !map && i >= WorldContacts;
        if (fleet)
        {
            using S = Species;
            if (unit.species != S::Scout && unit.species != S::Sentinel && unit.species != S::Heavy &&
                unit.species != S::Harbinger && unit.species != S::ShieldDrone) return false;
            if (!unit.respawn)
            {
                if (view.assault.phase != Assault::Phase::Fighting) return false;
                unsigned start = WorldContacts;
                bool expected = false;
                for (const auto group : Assault::fleet(view.assault.wave, view.assault.pilots))
                {
                    if (i >= start && i < start + group.count && unit.species == group.kind) expected = true;
                    start += group.count;
                }
                if (!expected || (unit.species == S::Harbinger && view.assault.stage == Assault::Stage::None)) return false;
                ++raiders;
                if (unit.species == S::ShieldDrone) ++drones;
            }
        }
        const auto home = fleet ? ContactHome{unit.species, {}} : rosterSlot(map, i);
        const double factor = fleet && unit.species == Species::Harbinger && !unit.respawn ?
            Assault::durability(view.assault.pilots) : 1.;
        if (!arena && i >= ContactCount &&
            (unit.respawn > 1 || bool(unit.respawn) != (unit.hull == 0) ||
             (unit.respawn && (unit.shield || unit.target || unit.warning || unit.incoming || unit.phase != LancePhase::Idle))))
            return false;
        if (arena &&
            (bool(unit.respawn) != (unit.hull == 0) || (!unit.respawn && view.gate.phase != GalaxyGates::Phase::Fighting)))
            return false;
        if (unit.id != i + 1 || unit.species != home.species || !unit.life ||
            !finitePoint(unit.position) || !finitePoint(unit.facing) || !finitePoint(unit.drop) ||
            !(unit.hull >= 0 && unit.hull <= home.stats().hull * factor) ||
            !(unit.shield >= 0 && unit.shield <= home.stats().shield * factor) ||
            unit.respawn > std::uint32_t(home.stats().respawn) || unit.phase > LancePhase::Charging ||
            unit.incoming >= (1u << MaxBolts) || unit.returning > 1 ||
            (unit.returning && (arena || i >= ContactCount || unit.respawn || !unit.hull ||
                unit.target || unit.warning || unit.incoming || unit.phase != LancePhase::Idle)) ||
            unit.warning > std::uint32_t(home.stats().windUp)) return false;
        for (const auto& bolt : unit.bolts) if (!finitePoint(bolt)) return false;
    }
    return map || (raiders == view.assault.left && drones == view.assault.escorts);
}

inline EncounterView observe(const SentinelRules& fight, int slot)
{
    EncounterView view{};
    const auto& enemy = fight.enemies[0];
    const auto& self = fight.pilots[slot];
    view.campaign.intercept = self.intercept;
    view.target = enemy.position;
    view.shield = float(enemy.shield);
    view.hull = float(enemy.hull);
    view.pilotShield = float(self.shield);
    view.pilotHull = float(self.hull);
    view.repairing = self.repairing;
    view.encounter = enemy.life;
    view.life = self.life;
    view.shots = self.shots;
    view.kills = self.kills;
    view.credits = self.credits;
    view.attacker = enemy.target;
    view.respawn = enemy.respawn;
    view.rescue = self.respawn;
    view.rounds = self.rounds;
    view.share = self.share;
    view.cargo = int(cargoUnits(self.cargo));
    view.shotTarget = self.shotTarget;
    view.hitTarget = self.hitTarget;
    for (const auto& unit : fight.enemies)
    {
        auto& current = view.contacts[unit.id - 1];
        current.id = unit.id;
        current.species = unit.home().species;
        current.life = unit.life;
        current.position = unit.position;
        current.facing = unit.facing;
        current.shield = float(unit.shield);
        current.hull = float(unit.hull);
        current.respawn = unit.respawn;
        current.returning = unit.returnTicks != 0;
        current.target = unit.target;
        current.phase = unit.phase;
        current.warning = unit.target == self.id && unit.aiming() ? unit.phaseTicks : 0;
        current.share = self.shares[unit.id - 1];
        current.shots = unit.shots;
        for (std::size_t i = 0; i < MaxBolts; ++i)
        {
            const auto& bolt = unit.bolts[i];
            if (!bolt.remaining) continue;
            current.incoming |= 1u << i;
            current.bolts[i] = bolt.position;
        }
    }
    std::array<double, MaxContacts> nearest{};
    for (const auto& box : fight.boxes)
    {
        if (!box.ticks) continue;
        auto& source = view.contacts[box.source - 1];
        const double distance = (self.position - box.position).squared();
        // A nearer cargo-only box can be impossible to collect with a full
        // hold. Keep part boxes visible, then use distance to break ties.
        const auto mask = GalaxyGates::DropView::mask(box.parts);
        auto& shown = view.drops.parts[box.source - 1];
        if (!source.loot || (mask && !shown) || (bool(mask) == bool(shown) && distance < nearest[box.source - 1]))
        {
            shown = mask;
            nearest[box.source - 1] = distance;
            source.drop = box.position;
            source.loot = std::uint32_t(box.units());
        }
        view.drop = box.position;
        view.loot += int(box.units());
    }
    view.volley = self.volley;
    view.phase = enemy.phase;
    view.warning = enemy.target == self.id ? enemy.phaseTicks : 0;
    view.incoming = enemy.travel > 0 && enemy.phase != LancePhase::WindUp && enemy.phase != LancePhase::Locked;
    view.bolt = enemy.bolts[0].position;
    view.lasers = self.lasers;
    view.exposure = self.exposure;
    view.hunt = self.hunt;
    view.hunts = self.hunts;
    view.points = self.points;
    view.gate.progress = self.gates;
    view.boosts = self.boosts;
    view.pulse = self.pulse;
    const auto& rack = self.rockets;
    view.rockets = rack.ammo;
    view.singleCooldown = rack.singleCooldown;
    view.launcherCooldown = rack.launcherCooldown;
    view.capacity = rack.capacity;
    view.loaded = rack.loaded;
    view.loading = rack.loading;
    view.launcherType = rack.launcherType;
    view.handledPress = self.handledPress;
    view.hits = self.hits;
    view.missed = self.missed;
    view.rocketResult = self.rocketResult;
    view.inFlight = rack.pendingCount;
    if (view.inFlight > view.projectiles.size()) return view;
    for (std::uint32_t i = 0; i < view.inFlight; ++i)
    {
        const auto& shot = rack.pending[i];
        view.projectiles[i] = {shot.position, shot.target, shot.encounter, std::uint16_t(shot.age),
            std::uint8_t(shot.index), std::uint8_t(shot.count)};
    }
    if (view.inFlight)
    {
        const auto& newest = view.projectiles[view.inFlight - 1];
        view.projectile = newest.position;
        view.projectileTarget = newest.target;
        view.projectileLife = newest.encounter;
    }
    return view;
}

struct Snapshot
{
    std::uint32_t version = Version, owner = 0, ack = 0;
    Ship ships[Capacity]{};
    EncounterView encounter{};
};
static_assert(sizeof(Input) == 128 && sizeof(Ship) == 96 && sizeof(ContactView) == 152);
static_assert(offsetof(EncounterView, contacts) == 884 && offsetof(EncounterView, owned) == 3940);
static_assert(offsetof(EncounterView, campaign) == 6628 && offsetof(CampaignView, intercept) == 11);
static_assert(offsetof(EncounterView, jobs) == 6640);
static_assert(offsetof(EncounterView, gate) == 6652);
static_assert(offsetof(EncounterView, hunts) == 6724);
static_assert(offsetof(EncounterView, trade) == 6776);
static_assert(offsetof(EncounterView, expedition) == 6920);
static_assert(offsetof(Expedition::State, memories) == 48 && sizeof(Expedition::View) == 64);
static_assert(offsetof(EncounterView, engineering) == 6984 && offsetof(EncounterView, assault) == 8864);
static_assert(offsetof(EncounterView, utilities) == 8884);
static_assert(sizeof(RocketView) == 24 && offsetof(EncounterView, projectiles) == 8948);
static_assert(offsetof(EncounterView, premium) == 9428);
static_assert(offsetof(EncounterView, drops) == 9432);
static_assert(sizeof(EncounterView) == 9456 && sizeof(Snapshot) == 10428);

struct Encounter
{
    SentinelRules fight;
    double phase = 0.;
    bool gallery = false; // Preserve the launch-pad encounter only for the original VFX capture route.
    std::uint32_t map = 0;
    bool sectorSet = false;

    // Bind once at creation. Re-entering a sector must never recreate its enemies.
    bool setSector(std::uint32_t requested)
    {
        if (sectorSet) return requested == map;
        const auto* roster = sectorContacts(requested);
        if (!roster) return false;
        fight.sector = map = requested;
        sectorSet = true;
        for (std::uint32_t i = 0; i < ContactCount; ++i)
            fight.enemies[i] = SentinelState(i + 1, (*roster)[i]);
        for (auto i = ContactCount; i < WorldContacts; ++i)
        {
            auto& unit = fight.enemies.emplace_back(i + 1, rosterSlot(map, i));
            unit.respawn = 1;
            unit.hull = unit.shield = 0.;
        }
        return true;
    }

    // The guest and the server call this once per physics tick. Replay is
    // movement-only: ammunition, kills and cargo cannot be applied twice.
    void advance(Ship (&ships)[Capacity], const Input (&commands)[Capacity], Field field,
        const GalaxyGates::Run* run = nullptr, SentinelPilot* home = nullptr)
    {
        sectorSet = true;
        if (!map && !fight.livePatrols && !fight.enemies[0].respawn)
        {
            phase += .37 * TickSeconds;
            fight.enemies[0].position = {(gallery ? 7150. : 23500.) + 850. * std::sin(phase), -1150. + 1300. * std::sin(phase * .72),
                300. + 580. * std::sin(phase * 1.67)};
        }
        SentinelInput actions[Capacity]{};
        for (int i = 0; i < Capacity; ++i)
        {
            auto& ship = ships[i];
            if (!ship.id) continue;
            const auto& input = commands[i];
            const auto& pilot = fight.pilots[i];
            ship.speed = pilot.generators.speedCm();
            simulate(ship, input, field, 0, pilot.generators.boost * 100.);
            actions[i] = {ship.id, ship.position(), rotate(ship, {1, 0, 0}),
                input.fire && !ship.docked, input.encounter, input.life, ship.docked != 0, ship.cruising || ship.braking,
                !gallery && (SectorRoutes::protectedArea(ship.map, ship.position()) ||
                    (run && run->protects(ship.map, ship.position()))), input.pulse, input.weapon, input.press,
                ship.velocity(), ship.boost != 0, input.target, input.rocketTarget, input.rocketLife};
        }
        fight.step(actions, [field](Vector a, Vector b) { return clearSegment(field, a, b); }, field, gallery, home);
        for (int i = 0; i < Capacity; ++i)
        {
            auto& ship = ships[i];
            if (!ship.id) continue;
            auto& pilot = fight.pilots[i];
            // A contributor can finish rescue on the same tick as a kill.
            // Preserve the encounter ID before returning them to Map One.
            pilot.combatMap = map;
            if (ship.life != pilot.life)
            {
                // Completing rescue cannot launch a pilot who has already
                // withdrawn to the station. A fresh launch order is required.
                const auto docked = ship.docked;
                ship = Ship{ship.id};
                ship.docked = docked;
                ship.life = pilot.life;
                ship.y = i % 2 * 480.f;
                ship.z = i / 2 * 800.f;
            }
            // Expiry follows movement and precedes combat, even while docked or in rescue.
            ship.model = pilot.model;
            ship.speed = pilot.generators.speedCm();
            if (pilot.volley == Volley::Fired || pilot.launched || pilot.shieldDelay == 360) ship.locked = 300;
            // Resolve hits and launches first so a tick of damage can never heal.
            pilot.repairTick(ship.docked != 0, commands[i].fire != 0, ship.locked != 0);
            ship.rescue = pilot.respawn;
            if (ship.rescue) ship.vx = ship.vy = ship.vz = 0;
        }
    }
};
}
