#pragma once

#include "RollCall.h"
#include "RollCallText.h"
#include "SectorRoutes.h"
#include <string>

namespace DorbitFlight::RollCall
{
inline constexpr const char* Notes[] = {"Keel", "Deck", "Crown"};
static_assert(std::size(Jobs) == Count && std::size(Notes) == std::size(Towers));

// Only signal transitions seen by this pilot. A newly tracked or restored
// job may already have progress, which should not replay earlier strikes.
enum class Signal { Quiet, RescueLock, Crossing, TooSlow, Keel, Deck, Crown, Hollow };
inline Signal signal(const View& before, const View& now)
{
    const int job = now.state.tracked;
    if (job < 0 || before.state.tracked != job) return Signal::Quiet;
    const int step = now.state.steps[job];
    if (step > before.state.steps[job])
    {
        if (job == Rescue) return Signal::RescueLock;
        if (job == Run) return Signal::Crossing;
        constexpr Signal strikes[] = {Signal::Keel, Signal::Deck, Signal::Crown};
        return strikes[Chord[step - 1]];
    }
    if (job == Bells && now.activity.hold == 60 && before.activity.hold != 60)
        return Signal::Hollow;
    if (job == Run && now.activity.slow > before.activity.slow) return Signal::TooSlow;
    return Signal::Quiet;
}

inline double receiverInterval(double distance)
{
    return distance >= 8500. && distance < 42000. ? std::clamp(distance / 26000., .36, 1.5) : 0.;
}

inline const char* status(const State& state, int job)
{
    if (state.endings[job]) return "Resolved";
    if (state.ready(job)) return "Decision pending";
    if (state.tracked == job) return "Tracking";
    return state.steps[job] ? "Paused" : "Available";
}

inline std::string epilogue(const State& state)
{
    for (auto ending : state.endings) if (!ending) return {};
    const std::string name = state.endings[Rescue] == 1 ? "Mara" : "M. Brell";
    const char* visitor = state.endings[Run] == 1 ? "a nurse from the convoy" : "a pilot from the secret crossing";
    const char* sound = state.endings[Bells] == 1 ? "Twenty-two voices sing the night shift in." :
        "For a whole minute nobody breaks the silence.";
    return "Last entry   /   " + name + " and " + visitor + " open the ferry canteen again. " + sound;
}

// Local confirmation only. The authority checks the named job and its ending
// again on arrival. Switching jobs or leaving the board discards a first press.
struct Board
{
    int selected = Rescue, armed = 0;
    void select(int job)
    {
        selected = (job + Count) % Count;
        armed = 0;
    }

    std::uint32_t press(const State& state, int key)
    {
        if (state.endings[selected]) return 0;
        if (key == 3)
        {
            armed = 0;
            const auto command = state.tracked == selected ? StationAction::PauseJob : StationAction::TrackJob;
            return std::uint32_t(command) + selected;
        }
        if (!state.ready(selected) || (key != 1 && key != 2)) return 0;
        if (key != armed)
        {
            armed = key;
            return 0;
        }
        armed = 0;
        return std::uint32_t(key == 1 ? StationAction::OutcomeOne : StationAction::OutcomeTwo) + selected;
    }
};

struct Guide
{
    std::string objective, hint;
    const char* marker = nullptr;
    Vector position{};
    bool plot = false;
    double pulse = 0.; // Seconds between flashes.
};

inline Guide instruments(const View& view, const Ship& ship,
    const std::string& jump = "J", const std::string& boost = "Shift")
{
    const auto& state = view.state;
    const int job = state.tracked;
    if (job < 0) return {};
    const int step = state.steps[job], goal = state.destination();
    if (const auto* gate = SectorRoutes::firstHop(ship.map, goal))
        return {std::string("Head to ") + SectorRoutes::find(goal)->name,
            "Jump with " + jump + " within 50 m of the " + std::string(SectorRoutes::find(gate->destination)->name) + " gate.",
            "Next gate", gate->position, true};
    if (int(ship.map) != goal) return {"Return to the sector network", "Resume the job after leaving the arena."};
    if (state.ready(job))
        return {"Return to Outpost 01", "Within 120 m, slow to 8 m/s and wait 5 s after a hit. PgUp to decide.",
            "Outpost 01", Outpost01, true};
    if (job == Run)
        return {"Sling ring " + std::to_string(step + 1) + " of 5",
            view.activity.slow ? "Too slow. Turn back and boost through at 50 m/s." :
                boost + " to boost. Cross the bright ring at 50 m/s or more from either side.", "Sling", Rings[step]};
    if (job == Bells)
    {
        std::string notes;
        for (int i = 0; i < step; ++i) notes += std::string(Notes[Chord[i]]) + "  /  ";
        std::string clue = "Use all three. First and last match. Keel is second. Crown never starts. Hold 1 s within 36 m at 10 m/s or less.";
        if (view.activity.hold == 60) clue = "Hollow note. Try another bell. Your earlier notes still hold.";
        else if (view.activity.bell >= 0 && step && view.activity.bell == Chord[step - 1])
            clue = "Note recorded. Move to a different bell.";
        return {notes + "?", clue};
    }
    if (!step)
        return {"Wake the transponder", "Hold 1 s within 32 m at 10 m/s or less.", "Ferry", Signals[0], true};
    const auto offset = Signals[1] - ship.position();
    const double distance = std::sqrt(offset.squared());
    if (distance < 8500.)
        return {"Seal the rescue sleeve", "Hold 4 s within 32 m at 10 m/s or less.", "Lifeboat", Signals[1]};
    std::string direction = offset.dot(rotate(ship, {1,0,0})) > 0. ? "ahead" : "behind";
    const double up = offset.dot(rotate(ship, {0,0,1})), right = offset.dot(rotate(ship, {0,1,0}));
    if (std::abs(up) > .2 * distance) direction += up > 0 ? " and above" : " and below";
    if (std::abs(right) > .2 * distance) direction += right > 0 ? " to starboard" : " to port";
    return {"Pulse range   /   " + std::to_string(int(distance / 100.)) + " m",
        "Signal " + direction + ". Follow the faster pulses until you get a lock.",
        distance > 42000. ? "Search origin" : nullptr, Signals[0], distance > 42000.,
        receiverInterval(distance)};
}
}
