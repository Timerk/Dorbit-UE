#pragma once

#include "FlightCore.h"
#include <array>
#include <random>

namespace DorbitFlight
{
// Dorbit 8f50b76e, ammunition.gd. Profile order is r-310, plt-2026,
// plt-2021, plt-3030, eco-10, hstrm-01. Prices are per 100 rounds.
using RocketAmmo = std::array<std::uint32_t, 6>;
inline constexpr RocketAmmo StarterRockets{100, 0, 0, 0, 0, 0};
struct RocketSpec
{
    double damage, range, accuracy, speed; // cm, cm/s
    std::uint32_t price;
};
inline constexpr std::array<RocketSpec, 6> RocketCatalog{{
    {1000, 31000, .70, 15000,  10000},
    {2000, 31000, .80, 17000,  50000},
    {4000, 33500, .90, 19000,  50000},
    {6000, 33500, .65, 19000,  70000},
    {2000, 31000, 1.0, 17000, 150000},
    {4000, 31000, 1.0, 17000, 250000}
}};
constexpr std::uint32_t FirstLauncherRound = 4;

enum class RocketResult : std::uint32_t
{
    Idle, Fired, Loading, Unavailable, Unfitted, Cruise, InvalidTarget, Returning,
    Protection, Range, SingleCooldown, LauncherCooldown, NoSingleAmmo, NoLauncherAmmo, Full, Unloaded
};

// Authority poses and life numbers. Use a nonzero stable target ID for the
// one PvE contact. Pass zero on a firing request without a valid lock. For
// tick(), supply the live contact regardless of the pilot's current selection.
struct RocketFrame
{
    Vector position{}, forward{1, 0, 0}, targetPosition{};
    std::uint32_t life = 0, map = 0, target = 0, encounter = 0, targetMap = 0;
    bool alive = true, docked = false, driving = false, protectedZone = false, available = true;
};

struct RocketProjectile
{
    Vector position{};
    double damage = 0;
    std::uint32_t id = 0, kind = 0, index = 0, count = 0;
    std::uint32_t life = 0, map = 0, target = 0, encounter = 0, age = 0;
    bool hit = false; // Authority only. Do not publish the roll before impact.
};

struct RocketResolution
{
    Vector position;
    std::uint32_t id, kind, map, target, encounter;
    bool hit;
    double damage; // Zero on misses, expiry and cancellation.
};

// One instance per pilot. Persist ammo (including reservations) separately
// from transient state. Stage the authority tick on a copy if a durable debit
// can fail. The caller validates request sequence and both requested lives.
struct RocketWeapons
{
    RocketAmmo ammo = StarterRockets;
    std::uint32_t singleType = 0, launcherType = FirstLauncherRound;
    std::uint32_t singleCooldown = 0, launcherCooldown = 0;
    std::uint32_t capacity = 0, loaded = 0, loadClock = 0;
    bool loading = false;

    // Optional fitting bonuses and remaining resource-enhanced shots.
    double accuracyBonus = 0, damageBonus = 0, resourceBonus = 0;
    std::uint32_t boosted = 0;

    // Even counting both endpoints of eight seconds, at most five singles
    // and three volleys of five fit the cooldowns. Only [0, pendingCount)
    // is active, in launch order. IDs are local to the pilot session.
    std::array<RocketProjectile, 20> pending{};
    std::uint32_t pendingCount = 0, sequence = 0;

    std::uint32_t available(std::uint32_t kind) const
    {
        if (kind >= ammo.size()) return 0;
        const auto reserved = kind == launcherType ? loaded : 0u;
        return ammo[kind] > reserved ? ammo[kind] - reserved : 0;
    }

    void unload()
    {
        loaded = loadClock = 0;
        loading = false;
    }

    bool equip(std::uint32_t slots)
    {
        if (slots != 0 && slots != 3 && slots != 5) return false;
        if (slots != capacity) unload();
        capacity = slots;
        return true;
    }

    bool select(std::uint32_t kind)
    {
        if (kind >= ammo.size()) return false;
        if (kind < FirstLauncherRound) singleType = kind;
        else
        {
            if (kind != launcherType) unload();
            launcherType = kind;
        }
        return true;
    }

    RocketResult fireSingle(const RocketFrame& frame, std::mt19937& random)
    {
        const auto result = gate(frame, singleType);
        if (result != RocketResult::Idle) return result;
        if (singleCooldown) return RocketResult::SingleCooldown;
        if (!available(singleType)) return RocketResult::NoSingleAmmo;
        if (pendingCount >= pending.size()) return RocketResult::Full;
        launch(frame, singleType, 1, random);
        singleCooldown = 120;
        return RocketResult::Fired;
    }

    RocketResult activate(const RocketFrame& frame, std::mt19937& random)
    {
        if (!frame.alive || frame.docked) return RocketResult::Unavailable;
        if (!capacity) return RocketResult::Unfitted;
        if (launcherCooldown) return RocketResult::LauncherCooldown;
        if (!loaded)
        {
            if (!available(launcherType)) return RocketResult::NoLauncherAmmo;
            if (!loading) loadClock = 60;
            loading = true;
            return RocketResult::Loading;
        }
        const auto result = gate(frame, launcherType);
        if (result != RocketResult::Idle) return result;
        if (ammo[launcherType] < loaded) return RocketResult::NoLauncherAmmo;
        if (pendingCount >= pending.size() || loaded > pending.size() - pendingCount) return RocketResult::Full;
        launch(frame, launcherType, loaded, random);
        unload();
        launcherCooldown = 180;
        return RocketResult::Fired;
    }

    // Once per 60 Hz tick before processing new requests, even during rescue
    // and enemy respawn. Resolve newest first. Return false from the callback
    // if the hit killed the target, so later impacts cannot award another kill.
    template<class Resolve>
    void tick(const RocketFrame& frame, Resolve&& resolve)
    {
        if (singleCooldown) --singleCooldown;
        if (launcherCooldown) --launcherCooldown;
        if (frame.docked) unload();
        if (loading && frame.alive && !--loadClock)
        {
            if (loaded < capacity && available(launcherType)) ++loaded;
            loading = loaded < capacity && available(launcherType);
            loadClock = loading ? 60 : 0;
        }

        bool live = frame.available && frame.target && frame.map == frame.targetMap && !frame.docked;
        for (auto i = pendingCount; i-- > 0;)
        {
            auto& shot = pending[i];
            // In rocket_weapons.gd rescue changes the attacker life. Cruise,
            // range and selection after launch do not break homing.
            ++shot.age;
            const bool valid = live && frame.life == shot.life && frame.map == shot.map &&
                frame.target == shot.target && frame.encounter == shot.encounter && shot.age <= 480;
            if (valid)
            {
                const Vector delta = frame.targetPosition - shot.position;
                const double distance = RocketCatalog[shot.kind].speed * TickSeconds;
                if (delta.squared() > distance * distance)
                {
                    shot.position = shot.position + delta.limited(distance);
                    continue;
                }
            }
            const bool hit = valid && shot.hit && !frame.protectedZone;
            const RocketResolution event{valid ? frame.targetPosition : shot.position,
                shot.id, shot.kind, shot.map, shot.target, shot.encounter, hit, hit ? shot.damage : 0.};
            --pendingCount;
            for (auto j = i; j < pendingCount; ++j) pending[j] = pending[j + 1];
            if (!resolve(event)) live = false;
        }
    }

private:
    static RocketResult gate(const RocketFrame& frame, std::uint32_t kind)
    {
        if (frame.driving) return RocketResult::Cruise;
        if (!frame.alive || frame.docked || !frame.target || frame.map != frame.targetMap)
            return RocketResult::InvalidTarget;
        if (!frame.available) return RocketResult::Returning;
        if (frame.protectedZone) return RocketResult::Protection;
        const double range = RocketCatalog[kind].range;
        if (!((frame.targetPosition - frame.position).squared() <= range * range)) return RocketResult::Range;
        return RocketResult::Idle;
    }

    void launch(const RocketFrame& frame, std::uint32_t kind, std::uint32_t count, std::mt19937& random)
    {
        ammo[kind] -= count;
        const auto& spec = RocketCatalog[kind];
        const Vector muzzle = frame.position + frame.forward * 300.;
        const Vector side{-frame.forward.y, frame.forward.x, 0};
        const double length = std::sqrt(side.squared());
        const Vector right = length > 0 ? side * (1. / length) : Vector{0, 1, 0};
        // Two draws per launch, independent of the platform's distributions.
        const auto unit = [&random]() { return double(random()) / 4294967296.; };
        for (std::uint32_t i = 0; i < count; ++i)
        {
            const Vector origin = muzzle + right * ((double(i) - (count - 1) * .5) * 120.);
            const bool hit = unit() < spec.accuracy + accuracyBonus;
            const double roll = unit();
            const double scale = kind < FirstLauncherRound ? .8 + .2 * roll : 1.;
            const double damage = spec.damage * scale * (boosted ? 1. + resourceBonus : 1.) * (1. + damageBonus);
            if (boosted) --boosted;
            pending[pendingCount++] = {origin, damage, ++sequence, kind, i, count,
                frame.life, frame.map, frame.target, frame.encounter, 0, hit};
        }
    }
};
}
