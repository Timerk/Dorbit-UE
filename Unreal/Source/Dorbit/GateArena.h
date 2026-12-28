#pragma once

#include "GalaxyGates.h"

namespace DorbitFlight::GalaxyGates
{
// alien.gd, alien_attacks.gd and cargo_resources.gd at 8f50b76e.
// All arena contacts have 2400 m detection, 5000 m leash, pursuit at
// normal speed, and no autonomous respawn. Units below are cm and ticks.
constexpr double Detection = 240000., Leash = 500000.;
enum class Attack { Laser, Lance, Charge, Fan };
struct Enemy
{
    const char* model;
    double scale, hull, shield, damage;
    int interval, reward;
    double range, speed;
    Attack attack;
    int windUp, cooldown;
    double reach, projectileSpeed, radius, multiplier;
    int bolts, shots;
    Cargo minimum, maximum;
};

inline constexpr Enemy Enemies[][3] = {
    {
        {"Shardling", 1, 4000, 2000, 2200, 51, 1500, 22000, 3000,
            Attack::Laser, 0, 0, 0, 0, 0, 0, 1, 1, {0,0,0,4,2,1}, {0,0,0,8,4,2}},
        {"Spireguard", 2, 16000, 8000, 7500, 48, 7000, 25000, 1700,
            Attack::Lance, 60, 360, 34500, 34000, 700, 5, 1, 1, {0,0,0,0,8,3,4}, {0,0,0,0,12,5,6}},
        {"Mothership", 4, 200000, 100000, 18000, 33, 120000, 27000, 500,
            Attack::Lance, 66, 360, 36000, 34000, 900, 4, 1, 2, {0,0,0,0,0,20,30,15}, {0,0,0,0,0,30,40,20}}
    },
    {
        {"Husk", 1.3, 8000, 4000, 4000, 48, 3000, 23000, 3400,
            Attack::Charge, 48, 360, 32000, 20000, 800, 6, 1, 1, {0,0,0,0,6,2,2}, {0,0,0,0,10,4,4}},
        {"Bulwark", 2.4, 36000, 18000, 14000, 51, 15000, 26000, 1500,
            Attack::Fan, 72, 360, 34500, 25000, 800, 5, 3, 1, {0,0,0,0,0,6,10,4}, {0,0,0,0,0,10,14,6}},
        {"Siegebreaker", 9, 500000, 250000, 30000, 30, 300000, 27000, 300,
            Attack::Fan, 84, 360, 37000, 26000, 1000, 4.5, 5, 1, {0,0,0,0,0,30,40,25}, {0,0,0,0,0,40,50,35}}
    },
    {
        {"Wisp", 1.1, 14000, 9000, 7000, 42, 6000, 24000, 4000,
            Attack::Charge, 48, 360, 32000, 21000, 800, 6, 1, 1, {0,0,0,0,0,4,4,1}, {0,0,0,0,0,6,8,3}},
        {"Veilcaster", 2.6, 70000, 40000, 24000, 51, 30000, 27000, 1400,
            Attack::Lance, 60, 360, 35000, 34000, 800, 3, 1, 2, {0,0,0,0,0,10,14,8}, {0,0,0,0,0,14,20,12}},
        {"Ascendant", 11, 1000000, 500000, 50000, 30, 600000, 27000, 200,
            Attack::Lance, 66, 360, 37000, 35000, 900, 4, 1, 3, {0,0,0,0,0,40,60,40}, {0,0,0,0,0,60,80,50}}
    }
};

// Stable zero-based pool slots. The last slot is always the boss.
constexpr const Enemy* enemy(Id map, unsigned slot)
{
    const auto* gate = find(map);
    if (!gate || slot >= gate->size()) return nullptr;
    return &Enemies[map - Vashar][slot < gate->pool.runners ? 0 : slot + 1 == gate->size() ? 2 : 1];
}

inline bool clear(Field field, Vector point, double margin)
{
    for (int i = 0; i < field.count; ++i)
    {
        const auto& rock = field.shapes[i];
        const auto delta = point - rock.position;
        const Vector closest{clamp(delta.x, rock.extent.x), clamp(delta.y, rock.extent.y), clamp(delta.z, rock.extent.z)};
        const double radius = margin + rock.radius;
        if ((delta - closest).squared() < radius * radius) return false;
    }
    return true;
}

template<class Roll>
inline Vector wavePoint(bool boss, Field rocks, Roll& roll)
{
    const Vector center = boss ? Vector{49500, 0, 6000} : Vector{29500, 0, 0};
    auto point = center;
    for (int attempt = 0; attempt < 48; ++attempt)
    {
        if (!boss || attempt)
        {
            const double y = (unit(roll) * 2 - 1) * 32000;
            const double z = (unit(roll) * 2 - 1) * 12000;
            const double x = (1 - unit(roll) * 2) * 17000;
            point = center + Vector{x,y,z} * (boss ? .25 : 1.);
        }
        if (clear(rocks, point, boss ? 4000. : 1500.)) break;
    }
    return point; // Same bounded fallback as gate_run.gd.
}

struct Arena
{
    Field rocks{};
    std::array<Vector, MaxEnemies> positions{}; // current positions, including the boss
    Vector right{0,1,0}, up{0,0,1}; // current boss basis
};

// alien_tactics.gd boss(). The caller resolves the normal laser cooldown,
// cover and hits. Use the long-range special only beyond the laser range.
struct Boss
{
    unsigned phase = 0, volley = 0, clock = 0;
    Vector bearing{}, axis{}, aim{};
    bool canFire = false;

    const char* warning(Id map) const
    {
        if (!phase || !find(map)) return "";
        if (phase == 1) return map == Sylith ? "Change course after it leads you." : "Strafe after it lines up.";
        if (phase == 2)
        {
            if (map == Korrath) return "Split salvo. Reverse your strafe.";
            if (map == Sylith) return "High and low pulses. Move sideways.";
            return "Sweeping fire. Climb or dive.";
        }
        if (map == Korrath) return "Rapid closing salvos. Break away.";
        if (map == Sylith) return "Pulses alternate axes. Reverse course.";
        return "Vertical sweeps. Strafe sideways.";
    }

    static Vector normalized(Vector v)
    {
        const auto length = std::sqrt(v.squared());
        return length > 0 ? v * (1. / length) : Vector{};
    }

    // Call once per engaged simulation tick. A phase change restarts wind-up.
    // The volley remains committed through a target change or shield recharge.
    Vector steer(Id map, double hull, double shield, Vector offset, Vector velocity,
            double commandHull = 0.)
    {
        canFire = false;
        const auto* gate = find(map);
        if ((!gate && !commandHull) || !(hull > 0)) return {};
        // The Harbinger uses the same sweep pattern as the Mothership.
        const auto* spec = gate ? enemy(map, gate->size() - 1) : nullptr;
        const double range = spec ? spec->range : 28000.;
        const double maximum = spec ? spec->hull : commandHull;
        ++clock;
        const double distance = std::sqrt(offset.squared());
        if (distance < 10.) return {0,1000,0};
        const auto forward = normalized(offset);
        const auto right = normalized(std::abs(forward.z) > .97 ?
            Vector{forward.z,0,-forward.x} : Vector{-forward.y,forward.x,0});
        const Vector up{forward.y * right.z - forward.z * right.y, forward.z * right.x - forward.x * right.z,
            forward.x * right.y - forward.y * right.x};
        const auto advance = forward * std::fmax(0., distance - range * .72);
        aim = forward;
        if (distance > range + 2000.)
        {
            bearing = {};
            return advance;
        }
        const unsigned stage = hull <= maximum * .4 ? 3 : shield <= 0 ? 2 : 1;
        const bool siege = map == Korrath, choir = map == Sylith;
        const unsigned windUp = siege ? 96 : 69;
        const unsigned duration = siege ? 192 : choir ? 99 : 138;
        const unsigned recovery = phase < 3 ? 96 : 51;
        if (!bearing.squared() || phase < stage || clock >= windUp + duration + recovery)
        {
            phase = (std::max)(phase, stage);
            clock = 0;
            ++volley;
            const double prediction = choir && (phase == 1 || !(volley % 2)) ? 1.25 :
                siege && phase > 1 ? 1.5 : 0.;
            bearing = normalized(offset + velocity.limited(5500.) * prediction);
            axis = choir ? up : right;
            if (phase == 3 && !siege) axis = choir && !(volley % 2) ? right : up;
        }
        const double active = double(clock) - windUp;
        const double side = volley % 2 ? -1. : 1.;
        aim = bearing;
        if (phase >= 2)
        {
            const double sweep = clamp(2 * active / duration - 1., 1.);
            double shift = sweep * .34;
            if (siege) shift = phase == 3 ? (1. - std::abs(sweep)) * .22 : sweep > 0 ? .22 : 0.;
            if (choir) shift = (sweep > 0 ? 1 : sweep < 0 ? -1 : 0) * .18;
            aim = normalized(bearing + axis * (side * shift));
        }
        if (distance > range) return advance;
        canFire = active >= 0. && active < duration && aim.dot(forward) >= std::cos(13. * Radians);
        if (siege) return active >= duration ? advance : Vector{};
        return advance + (choir ? up : right) * (side * 4500.);
    }
};
}
