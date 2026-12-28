#pragma once

#include "SentinelRules.h"
#include "LaserBay.h"
#include "Shipment.h"
#include "FoundryRules.h"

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

// Owner-only inventory. Event counters let clients skip intermediate snapshots
// without reapplying a volley or paying a reward on the client.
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
    SentinelHunt hunt{};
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
};

inline EncounterView observe(const SentinelRules& fight, int slot)
{
    EncounterView view{};
    const auto& enemy = fight.enemy;
    const auto& self = fight.pilots[slot];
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
    for (const auto& box : fight.boxes)
    {
        if (!box.ticks) continue;
        view.drop = box.position;
        view.loot += int(cargoUnits(box.cargo));
    }
    view.volley = self.volley;
    view.phase = enemy.phase;
    view.warning = enemy.target == self.id ? enemy.phaseTicks : 0;
    view.incoming = enemy.travel > 0 && enemy.phase != LancePhase::WindUp && enemy.phase != LancePhase::Locked;
    view.bolt = enemy.bolt;
    view.lasers = self.lasers;
    view.exposure = self.exposure;
    view.hunt = self.hunt;
    view.points = self.points;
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
    if (rack.pendingCount) view.projectile = rack.pending[rack.pendingCount - 1].position;
    return view;
}

struct Snapshot
{
    std::uint32_t version = Version, owner = 0, ack = 0;
    Ship ships[Capacity]{};
    EncounterView encounter{};
};
static_assert(sizeof(Input) == 116 && sizeof(Ship) == 84 && sizeof(EncounterView) == 836 && sizeof(Snapshot) == 1688);

struct Encounter
{
    SentinelRules fight;
    double phase = 0.;
    bool gallery = false; // Preserve the launch-pad encounter only for the original VFX capture route.

    // The guest and the server call this once per physics tick. Replay is
    // movement-only: ammunition, kills and cargo cannot be applied twice.
    void advance(Ship (&ships)[Capacity], const Input (&commands)[Capacity], Field field)
    {
        if (!fight.enemy.respawn)
        {
            phase += .37 * TickSeconds;
            fight.enemy.position = {(gallery ? 7150. : 23500.) + 850. * std::sin(phase), -1150. + 1300. * std::sin(phase * .72),
                300. + 580. * std::sin(phase * 1.67)};
        }
        SentinelInput actions[Capacity]{};
        for (int i = 0; i < Capacity; ++i)
        {
            auto& ship = ships[i];
            if (!ship.id) continue;
            const auto& input = commands[i];
            ship.speed = std::uint32_t(fight.pilots[i].generators.speed * 100.);
            simulate(ship, input, field);
            actions[i] = {ship.id, ship.position(), rotate(ship, {1, 0, 0}),
                input.fire && !ship.docked, input.encounter, input.life, ship.docked != 0, ship.cruising || ship.braking,
                !gallery && protectedOnMapOne(ship.position()), input.pulse, input.weapon, input.press,
                ship.velocity(), ship.boost != 0};
        }
        fight.step(actions, [field](Vector a, Vector b) { return clearSegment(field, a, b); });
        for (int i = 0; i < Capacity; ++i)
        {
            auto& ship = ships[i];
            if (!ship.id) continue;
            auto& pilot = fight.pilots[i];
            if (ship.life != pilot.life)
            {
                ship = Ship{ship.id};
                ship.life = pilot.life;
                ship.speed = std::uint32_t(pilot.generators.speed * 100.);
                ship.y = i % 2 * 480.f;
                ship.z = i / 2 * 800.f;
            }
            if (pilot.volley == Volley::Fired || pilot.launched || pilot.shieldDelay == 360) ship.locked = 300;
            // Resolve hits and launches first so a tick of damage can never heal.
            pilot.repairTick(ship.docked != 0, commands[i].fire != 0, ship.locked != 0);
            ship.rescue = pilot.respawn;
            if (ship.rescue) ship.vx = ship.vy = ship.vz = 0;
        }
    }
};
}
