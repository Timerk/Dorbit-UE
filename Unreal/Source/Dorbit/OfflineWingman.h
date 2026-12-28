#pragma once

#include "SectorWorld.h"

namespace DorbitFlight
{
// offline_wingman.gd and wingman_brain.gd at 8f50b76e. Local axes in cm:
// forward, right, up. Only yaw rotates the formation, even on a steep climb.
struct WingmanBrain
{
    inline static constexpr Vector Slots[] = {
        {2500, 3500, 300}, {2500, -3500, 300}, {-4500, 0, 400},
        {0, 0, 3000}, {0, 0, -3000}, {-3000, 6000, 0}, {-3000, -6000, 0}
    };

    static Vector wing(const Ship& leader, Vector offset = Slots[0])
    {
        Ship level;
        level.yaw = leader.yaw;
        return leader.position() + rotate(level, offset);
    }

    std::uint32_t target = 0, life = 0;
    double pace = 0.;
    int stuck = 0, escape = 0;

    const SentinelState* choose(const SentinelRules& fight, Vector leader, Vector here) const
    {
        if (target)
        {
            const auto& current = fight.enemies[target - 1];
            if (current.available() && !current.barrier && current.life == life && (current.position - leader).squared() <= 50000. * 50000.)
                return &current;
        }
        const auto nearest = [&](Vector point, double radius)
        {
            const SentinelState* choice = nullptr;
            double best = radius * radius;
            for (const auto& enemy : fight.enemies)
            {
                const double distance = (enemy.position - point).squared();
                if (!enemy.available() || enemy.barrier || distance > best) continue;
                best = distance;
                choice = &enemy;
            }
            return choice;
        };
        if (const auto* threat = nearest(leader, 40000.)) return threat;
        return nearest(here, 31000.); // Defend against a pursuer away from the pilot.
    }

    Input think(const Ship& ship, const Ship& leader, const SentinelRules& fight)
    {
        Input cmd;
        cmd.life = ship.life;
        cmd.yaw = ship.yaw;
        cmd.pitch = ship.pitch;
        if (leader.rescue)
        {
            *this = {};
            return cmd;
        }
        pace += (std::sqrt(leader.velocity().squared()) - pace) * (1. - std::exp(-4. * TickSeconds));
        const auto* enemy = choose(fight, leader.position(), ship.position());
        target = enemy ? enemy->id : 0;
        life = enemy ? enemy->life : 0;
        const auto delta = (enemy ? enemy->position : wing(leader)) - ship.position();
        const double distance = std::sqrt(delta.squared()), speed = std::sqrt(ship.velocity().squared());
        double yaw = leader.yaw, pitch = 0.;
        if (enemy || distance > 6000.)
        {
            yaw = std::atan2(delta.y, delta.x) / Radians;
            pitch = clamp(std::atan2(delta.z, std::hypot(delta.x, delta.y)), 1.2) / Radians;
        }
        const double turn = 1. - std::exp(-TickSeconds / .065);
        cmd.yaw = float(std::remainder(ship.yaw + turn * clamp(std::remainder(yaw - ship.yaw, 360.), 1. / Radians), 360.));
        cmd.pitch = float(ship.pitch + turn * (pitch - ship.pitch));
        if (enemy)
        {
            cmd.target = target;
            cmd.encounter = life;
            cmd.fire = 1;
            if (distance > 23000.) cmd.forward = 1;
            else if (distance < 12000.) cmd.forward = -1;
            else cmd.right = 1;
            cmd.boost = distance > 46000.;
        }
        else if (distance <= 6000.)
            cmd.forward = pace > 300. && speed < pace + 400.;
        else
        {
            const double wanted = pace + (distance - 2000.) * .5;
            cmd.forward = speed < wanted;
            cmd.boost = cmd.forward && distance > 8000. && wanted > ship.speed;
        }
        if (escape)
        {
            --escape;
            cmd.forward = -1;
            cmd.up = 1;
            cmd.right = cmd.boost = 0;
        }
        else if (cmd.forward > 0 && speed < 400.)
        {
            if (++stuck == 60)
            {
                stuck = 0;
                escape = 90;
            }
        }
        else stuck = 0;
        return cmd;
    }
};

// Only the guest owns one of these. No slot reservation, AI input or setting
// exists on the server. Use the same authority step as connected ships.
class OfflineWingman
{
public:
    static constexpr int Slot = 1;
    static constexpr std::uint32_t Id = 2;
    bool enabled = true;
    Ship ship{};
    Vector previous{};
    int relaunch = 0;
    std::uint32_t shots = 0, shotTarget = 0;
    int receiptTicks = 0, reward = 0;

    bool flying() const { return ship.id != 0; }

    void advance(SectorWorld& world, Ship (&ships)[Capacity], Input (&commands)[Capacity], Field mapOne)
    {
        const auto& leader = ships[0];
        bool arrived = false;
        if (receiptTicks) --receiptTicks;
        if (!enabled || !leader.id)
        {
            withdraw(world);
            if (parked.id) refit();
            receiptTicks = 0;
        }
        else if (relaunch)
        {
            if (!--relaunch) refit();
        }
        else if (leader.docked || !SectorRoutes::find(leader.map)) withdraw(world);
        else
        {
            // Before simulation the full cooldown also identifies an arrival
            // through a relay, where the encounter and map ID stay the same.
            if (flying() && (ship.map != leader.map || leader.jumpCooldown == SectorRoutes::StabilizingTicks))
                withdraw(world);
            if (!flying() && !leader.rescue)
            {
                world.locate(0, leader.map);
                arrived = join(world, leader, mapOne);
            }
        }

        previous = ship.position();
        ships[Slot] = ship;
        // Launch and gate arrival take one tick. Keep the chosen clear slot and
        // heading until the next tick, even when the preferred wing is blocked.
        commands[Slot] = flying() && !arrived ? brain.think(ship, leader, world.fight(0)) : Input{};
        if (arrived) commands[Slot].yaw = ship.yaw;
        world.advance(ships, commands, mapOne);
        if (!flying()) return;

        ship = ships[Slot];
        const auto& pilot = world.pilot(Slot);
        if (pilot.volley == Volley::Fired)
        {
            ++shots;
            shotTarget = pilot.shotTarget;
            if (world.fight(Slot).enemies[shotTarget - 1].respawn)
            {
                reward = world.fight(Slot).pilots[0].shares[shotTarget - 1];
                receiptTicks = 5 * 60;
            }
        }
        if (pilot.respawn)
        {
            withdraw(world);
            relaunch = 8 * 60;
        }
        else if (ship.map != leader.map) withdraw(world); // Rescue moved the guest back home.
        else
        {
            const bool trailing = !leader.rescue && !brain.target &&
                (ship.position() - leader.position()).squared() > 40000. * 40000.;
            behind = trailing ? behind + 1 : 0;
            if (behind >= 6 * 60 && !join(world, leader, mapOne)) behind = 5 * 60;
        }
        ships[Slot] = ship;
    }

private:
    WingmanBrain brain;
    SentinelPilot parked{};
    float energy = 100.f;
    int behind = 0;

    void refit()
    {
        parked = {};
        energy = 100.f;
        relaunch = 0;
    }

    void withdraw(SectorWorld& world)
    {
        if (!flying()) return;
        auto& fight = world.fight(Slot);
        for (auto& enemy : fight.enemies)
        {
            if (enemy.escortAttacker == Id) enemy.escortAttacker = 0;
            if (enemy.lastAttacker == Id)
            {
                enemy.lastAttacker = 0;
                enemy.memory = 0;
            }
        }
        parked = world.pilot(Slot);
        energy = ship.energy;
        world.bind(Slot, 0);
        ship = {};
        brain = {};
        behind = 0;
    }

    static bool clearSlot(Vector point, Field field, const SentinelRules& fight)
    {
        constexpr double clearance = 400.;
        for (int i = 0; i < field.count; ++i)
        {
            const auto& shape = field.shapes[i];
            const Vector delta = point - shape.position;
            const Vector nearest{clamp(delta.x, shape.extent.x), clamp(delta.y, shape.extent.y),
                clamp(delta.z, shape.extent.z)};
            const double radius = clearance + shape.radius;
            if ((delta - nearest).squared() <= radius * radius) return false;
        }
        for (const auto& enemy : fight.enemies)
        {
            constexpr double radius = clearance + 220.; // ship.gd collision sphere, independent of model scale.
            if (!enemy.respawn && (enemy.position - point).squared() <= radius * radius) return false;
        }
        return true;
    }

    bool join(SectorWorld& world, const Ship& leader, Field mapOne)
    {
        const auto field = sectorField(leader.map, mapOne);
        for (const auto offset : WingmanBrain::Slots)
        {
            const auto point = WingmanBrain::wing(leader, offset);
            if (!clearSlot(point, field, world.fight(0))) continue;
            if (!flying())
            {
                if (!parked.id)
                {
                    parked.id = Id;
                    parked.escort = true;
                    parked.lasers = parked.multiplier = 1;
                    parked.rounds = 10000;
                    parked.generators.speed = 47.; // Keep the starter boost at 83 m/s.
                }
                world.pilot(Slot) = parked;
                ship = Ship{Id};
                ship.energy = energy;
            }
            world.pilot(Slot).exposure = 0;
            SectorRoutes::place(ship, point);
            ship.map = leader.map;
            ship.yaw = leader.yaw;
            ship.pitch = 0;
            previous = ship.position(); // Never interpolate across a gate or regroup.
            brain = {};
            behind = 0;
            return true;
        }
        return false;
    }
};
}
