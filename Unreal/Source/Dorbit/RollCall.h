#pragma once

#include "CampaignRules.h"

// Dorbit 8f50b76e, side_quests.gd. Each job ID is also its field sector.
namespace DorbitFlight::RollCall
{
inline constexpr int Rescue = 0, Run = 1, Bells = 2, Count = 3;
inline constexpr int Length[] = {2, 5, 4};
inline constexpr int Chord[] = {1, 0, 2, 1};
inline constexpr double RingRadius = 3800., MinSpeed = 5000.;
using Campaign::flightPoint;
inline constexpr Vector Signals[] = {flightPoint({-620,410,-680}), flightPoint({-805,540,-810})};
inline constexpr Vector Rings[] = {
    flightPoint({360,310,1150}), flightPoint({570,450,1220}), flightPoint({805,435,1110}),
    flightPoint({955,310,908}), flightPoint({1160,405,740})
};
inline constexpr Vector Towers[] = {
    flightPoint({900,325,1170}), flightPoint({735,445,1060}), flightPoint({985,555,950})
};
static_assert(std::size(Signals) == Length[Rescue] && std::size(Rings) == Length[Run] &&
    std::size(Chord) == Length[Bells]);

struct State
{
    std::int8_t tracked = -1;
    std::array<std::uint8_t, Count> steps{}, endings{};
    std::uint8_t reserved = 0;

    bool ready(int job) const { return steps[job] == Length[job]; }
    int destination() const { return tracked < 0 || ready(tracked) ? 0 : tracked; }
    bool valid() const
    {
        if (reserved || tracked < -1 || tracked >= Count) return false;
        for (int i = 0; i < Count; ++i)
            if (steps[i] > Length[i] || endings[i] > 2 || (endings[i] && (!ready(i) || tracked == i)))
                return false;
        return true;
    }
    bool operator!=(const State& other) const
    {
        return tracked != other.tracked || steps != other.steps || endings != other.endings || reserved != other.reserved;
    }
};
static_assert(sizeof(State) == 8 && std::is_trivially_copyable_v<State>);

struct Payment { std::uint32_t credits, points; };

inline Payment reward(int job, int choice)
{
    constexpr Payment base[] = {{6000, 1}, {12000, 2}, {20000, 3}};
    const auto full = base[job];
    return choice == 1 ? full : Payment{full.credits / 2, full.points + 1};
}

enum class Result { Ok, Changed, NeedStation, NoRoom };

// Called only for a valid profile and a sequenced, living pilot's job order.
inline Result transact(State& state, StationAction action, bool atStation,
    std::uint32_t& credits, std::uint32_t& points)
{
    if (!jobOrder(action)) return Result::Changed;
    const int job = (int(action) - int(StationAction::TrackJob)) % Count;
    if (state.endings[job]) return Result::Changed;
    if (action < StationAction::PauseJob) state.tracked = std::int8_t(job);
    else if (action < StationAction::OutcomeOne)
    {
        if (state.tracked != job) return Result::Changed;
        state.tracked = -1;
    }
    else
    {
        if (!state.ready(job)) return Result::Changed;
        if (!atStation) return Result::NeedStation;
        const int choice = action < StationAction::OutcomeTwo ? 1 : 2;
        const auto pay = reward(job, choice);
        if (credits > ProfileLimit - pay.credits || points > 1000000u - pay.points) return Result::NoRoom;
        credits += pay.credits;
        points += pay.points;
        state.endings[job] = std::uint8_t(choice);
        if (state.tracked == job) state.tracked = -1;
    }
    return Result::Ok;
}

inline Vector ringNormal(int step)
{
    const auto before = step ? Rings[step - 1] : flightPoint({0,-80,900}); // Gate from M1
    const auto after = Rings[step + 1 < Length[Run] ? step + 1 : step];
    const auto axis = after - before;
    return axis * (1. / std::sqrt(axis.squared()));
}

inline bool crossing(int step, Vector start, Vector finish)
{
    const auto center = Rings[step], normal = ringNormal(step);
    const double a = normal.dot(start - center), b = normal.dot(finish - center);
    if ((a > 0) == (b > 0)) return false;
    return (start + (finish - start) * (a / (a - b)) - center).squared() <= RingRadius * RingRadius;
}

inline int bellAt(Vector position)
{
    for (int i = 0; i < int(std::size(Towers)); ++i)
        if ((position - Towers[i]).squared() <= 3600. * 3600.) return i;
    return -1;
}

inline int duration(int job, int step) { return job == Rescue && step == 1 ? 240 : 60; }

// The owner sees the current attempt, but only State survives a reconnect.
struct Activity
{
    std::int8_t bell = -1;
    std::uint8_t hold = 0, slow = 0, reserved = 0;
};

struct View
{
    State state{};
    Activity activity{};

    bool valid() const
    {
        const auto& a = activity;
        if (!state.valid() || a.reserved) return false;
        const int job = state.tracked;
        if (job < 0 || state.ready(job)) return a.bell == -1 && !a.hold && !a.slow;
        const int step = state.steps[job];
        if (job == Run) return a.bell == -1 && !a.hold && a.slow <= 180;
        if (a.slow) return false;
        if (job == Rescue) return a.bell == -1 && a.hold < duration(job, step);
        return a.bell >= -1 && a.bell < int(std::size(Towers)) && a.hold <= 60 &&
            (!a.hold || (a.bell >= 0 && (!step || a.bell != Chord[step - 1]) &&
                (a.hold < 60 || a.bell != Chord[step])));
    }
};
static_assert(sizeof(View) == 12 && std::is_trivially_copyable_v<View>);

struct Attempt
{
    Activity activity{};
    Vector last{};
    std::uint32_t life = 0, tick = 0;
    int job = -1, step = 0;

    // Sample only the authority's post-movement pose. Never join two sides of
    // a portal, rescue, or gap in simulation into a single ring crossing.
    void sample(State& state, const Ship& ship, std::uint32_t now)
    {
        const int active = state.tracked;
        if (active < 0 || active != int(ship.map) || state.ready(active) || ship.rescue || ship.docked)
        {
            *this = {};
            return;
        }
        const auto position = ship.position();
        if (active != job || state.steps[active] != step || life != ship.life || now != tick + 1)
        {
            job = active;
            step = state.steps[job];
            life = ship.life;
            last = position;
            activity = {};
        }
        tick = now;
        const auto speed2 = ship.velocity().squared();
        if (job == Run)
        {
            if (activity.slow) --activity.slow;
            const bool crossed = crossing(step, last, position);
            last = position;
            if (!crossed) return;
            if (speed2 < MinSpeed * MinSpeed)
            {
                activity.slow = 180;
                return;
            }
        }
        else
        {
            const int bell = job == Bells ? bellAt(position) : -1;
            if (activity.bell != bell)
            {
                activity.bell = std::int8_t(bell);
                activity.hold = 0;
            }
            const bool inRange = job == Bells ? bell >= 0 && (!step || bell != Chord[step - 1]) :
                (position - Signals[step]).squared() <= 3200. * 3200.;
            if (!inRange || speed2 > 1000. * 1000.)
            {
                activity.hold = 0;
                return;
            }
            const int required = duration(job, step);
            if (activity.hold < required) ++activity.hold;
            if (activity.hold < required || (job == Bells && bell != Chord[step])) return;
        }
        ++state.steps[job];
        *this = {};
    }
};
}
