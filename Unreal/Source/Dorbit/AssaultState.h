#pragma once

#include "MapOneContacts.h"

namespace DorbitFlight::Assault
{
constexpr int FirstDelay = 1200 * 60, Recurrence = 3600 * 60, WarningTicks = 180 * 60, Hold = 60 * 60;
constexpr int IntervalTicks = 15 * 60, Aftermath = 20 * 60, Abandon = 120 * 60, Setback = 600 * 60;
constexpr double Integrity = 1200., Clearance = 30000., Tether = 46000.;
constexpr unsigned Unlock = 16;
struct Emitter
{
    const char* name;
    Vector point, outward;
};
inline constexpr Emitter Emitters[] = {
    {"Alpha", patrolHome(-40,190,-290), {.86,.1,.5}},
    {"Bravo", patrolHome(330,60,60), {-.18,.97,.15}},
    {"Charlie", patrolHome(-390,20,110), {-.3,-.95,.1}}
};

enum class Phase : std::uint8_t { Idle, Warning, Fighting, Interval, Victory, Defeat, Withdrawn };
enum class Stage : std::uint8_t { None, Shield, Barrier, Exposed };
constexpr double scale(unsigned pilots) { return 1. + .5 * ((std::min)(5u, pilots) - 1.); }
constexpr double durability(unsigned pilots) { return 1. + .75 * ((std::min)(5u, pilots) - 1.); }
constexpr unsigned drones(unsigned pilots) { return (std::min)(6u, unsigned(3 * scale(pilots) + .5)); }

// Damage is per identity, summed over actual shield and hull loss, never overkill.
struct Reward
{
    unsigned credits = 0, research = 0, rounds = 0;
    void apply(std::uint32_t& wallet, std::uint32_t& points, std::uint32_t& pulse) const
    {
        GalaxyGates::pay(wallet, points, credits, research);
        pulse = (std::min)(ProfileLimit, pulse + rounds);
    }
};
constexpr Reward reward(unsigned mask, bool won)
{
    const unsigned percent = 15 * (mask & 1) + 20 * ((mask >> 1) & 1) +
        25 * ((mask >> 2) & 1) + 40 * ((mask >> 3) & 1);
    if (!won || !percent) return {150 * percent, 0, 0};
    return {600 * percent, (4 * percent + 50) / 100, 50 * percent};
}

struct Group
{
    Species kind;
    unsigned count;
};
constexpr std::array<Group, 3> fleet(unsigned wave, unsigned pilots)
{
    using S = Species;
    const auto single = unsigned(scale(pilots) + .5);
    const auto pair = unsigned(2 * scale(pilots));
    if (wave == 1) return {{{S::Scout, unsigned(3 * scale(pilots) + .5)}, {}, {}}};
    if (wave == 2) return {{{S::Sentinel, pair}, {S::Scout, pair}, {}}};
    if (wave == 3) return {{{S::Heavy, single}, {S::Sentinel, single}, {S::Scout, pair}}};
    return {{{S::Harbinger, 1}, {S::Sentinel, single}, {S::ShieldDrone, drones(pilots)}}};
}

struct View
{
    Phase phase{};
    std::uint8_t wave = 0, pilots = 0, lanes = 0;
    Stage stage{};
    std::uint8_t escorts = 0, left = 0, credited = 0;
    std::uint16_t seconds = 0, jam = 0;
    std::uint8_t integrity[3]{}, repaired[3]{}, frozen = 0, holding = 0;

    bool visible(unsigned step) const { return step >= Unlock && (phase != Phase::Idle || jam); }
    bool valid() const
    {
        if (phase > Phase::Withdrawn || wave > 4 || pilots > 5 || lanes > 7 || stage > Stage::Exposed ||
            escorts > 6 || left > 12 || credited > 15 || seconds > 180 || jam > 600 || frozen > 1 || holding > 1)
            return false;
        for (int i = 0; i < 3; ++i) if (integrity[i] > 100 || repaired[i] > 100) return false;
        if (phase == Phase::Interval && (!wave || wave >= 4)) return false;
        if (phase == Phase::Fighting)
            return pilots && wave && lanes && left && (wave == 4 || stage == Stage::None) &&
                (stage == Stage::Barrier ? escorts && escorts <= drones(pilots) : !escorts);
        return stage == Stage::None && !escorts && !left && (!holding || phase == Phase::Warning);
    }
};
static_assert(sizeof(View) == 20);
}
