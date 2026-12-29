#pragma once

#include "Encounter.h"

namespace DorbitFlight::BossMotion
{
// Read the state at the start of each tick. The pilot fires one tick before
// each cue, then normal simulation and presentation produce that frame.
constexpr int Ticks = 480;
struct Cue
{
    int tick;
    const char* name;
    unsigned slot, power, drones, shield, hull;
};
inline constexpr Cue Cues[] = {
    {  0, "Shield",       0,     0, 0, 30000, 70000},
    { 60, "ShieldHit",    0, 15000, 0, 15000, 70000},
    {104, "Barrier",      0, 15000, 3, 30000, 70000},
    {148, "Blocked",      0, 15000, 3, 30000, 70000},
    {198, "DroneOne",     2, 15000, 2, 30000, 70000},
    {242, "DroneTwo",     3, 15000, 1, 30000, 70000},
    {286, "Exposed",      4, 15000, 0,     0, 70000},
    {336, "HullHit",      0, 35000, 0,     0, 35000},
    {392, "Destruction",  0, 35000, 0,     0,     0}
};

constexpr unsigned current(int tick)
{
    unsigned i = 0;
    while (i + 1 < std::size(Cues) && tick >= Cues[i + 1].tick) ++i;
    return i;
}

inline bool matches(const EncounterView& view, int tick, unsigned initialShots)
{
    const auto index = current(tick);
    const auto& cue = Cues[index];
    const auto& event = view.assault;
    const auto& boss = view.contacts[WorldContacts];
    if (event.wave != 4 || event.pilots != 1 || event.frozen || event.jam ||
        view.shots != initialShots + index || (index && view.shotTarget != WorldContacts + 1 + cue.slot) ||
        boss.species != Species::Harbinger || boss.hull != cue.hull || boss.shield != cue.shield ||
        event.escorts != cue.drones) return false;
    if (!cue.hull)
        return event.phase == Assault::Phase::Victory && event.credited == 15 && !event.left && boss.respawn;
    const auto stage = cue.drones ? Assault::Stage::Barrier : cue.shield ? Assault::Stage::Shield : Assault::Stage::Exposed;
    return event.phase == Assault::Phase::Fighting && event.stage == stage &&
        event.left == 1 + cue.drones && boss.available();
}
}
