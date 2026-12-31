#pragma once

#include "CampaignRules.h"
#include "CampaignText.h"
#include "Encounter.h"

namespace DorbitFlight::Campaign
{
// A free-map Sentinel objective still needs directions back to its patrol.
inline int destination(const Mission& m)
{
    if (m.type == Type::Deliver || (m.type == Type::Kill && m.map < 0)) return 0;
    return m.map;
}

// Match the trial's bindings and available services. The generated catalogue
// keeps the original Godot controls so it can be regenerated without edits.
struct FlightKeys
{
    std::string forward = "W", left = "A", right = "D", fire = "Space";
    std::string steer = "RMB", boost = "Shift", target = "Tab", approach = "P", jump = "J", relay = "J";
    std::string chart = "M";
    bool controller = false;
};

inline std::string instructions(const Mission& m, int map, const FlightKeys& keys = {})
{
    const int goal = destination(m), hop = firstHop(map, goal);
    if (hop >= 0)
    {
        auto label = [](int id) { return "M" + std::to_string(id == LastLight ? 5 : id + 1); };
        return "Press Alt+M to select " + label(goal) + ", then " + keys.approach + " to approach the " + label(hop) +
            " gate. Press " + keys.jump + " within 50 m to jump.";
    }
    switch (m.type)
    {
    case Type::Contract: return "Press B, then 8 for hunts. Choose with Up or Down and accept with 5.";
    case Type::LabUpgrade: return std::string("Press B and open Foundry. Select ") +
        (std::string_view(m.kind) == "basic" ? "Basic" : "a raw ore collector after Basic reaches level 2") +
        ". Press 1 to build or 2 for instant construction.";
    case Type::LabShip: return "Press B, open Foundry, then Shipping. Select ore with Up/Down, add with Right and dispatch with 1.";
    case Type::Research: return "Press B and open Research. Choose an unlocked skill and press 1 to learn it.";
    case Type::Deliver: return "Bring 5 Cinderite within 120 m of Outpost 01. Slow to 8 m/s, wait 5 s after a hit and press L then 1.";
    case Type::Kill:
        if (std::string_view(m.kind) == "Scout")
            return "Leave protection and release cruise. Follow the gold bearing. " + keys.target + " to lock a Scout, " + keys.fire + " to fire.";
        return std::string("Follow the gold bearing to a patrol (") + m.kind +
            "). " + keys.target + " to lock a visible target, " + keys.fire + " to fire. Contribute damage to share credit.";
    default: break;
    }
    const std::string_view id = m.id;
    if (id == "comms_check" && keys.controller)
        return keys.steer + " steers. " + keys.forward + " thrusts. Release to brake.";
    if (id == "survey_run") return "Follow the gold marker or open the map with " + keys.chart +
        " and plot the Survey point.";
    if (id == "long_distance") return "Hold in the central field. Once commissioned, press " + keys.relay + " within 65 m of Aegis to return.";
    if (id == "muster") return "Fly through the gold ring to recover the manifest.";
    return hint(m, map, [&](const std::string& action) -> std::string
    {
        if (action == "steer") return keys.steer;
        if (action == "forward") return keys.forward;
        if (action == "strafe_left") return keys.left;
        if (action == "strafe_right") return keys.right;
        if (action == "boost") return keys.boost;
        return "?";
    });
}

struct Marker
{
    const char* name = nullptr;
    Vector position{};
    double radius = 0.;
    bool plot = false;
    bool runUp = false, moving = false;

    // Leave room for a manual run-up outside the speed checkpoint.
    double approachRange(double limit = 2000.) const
    {
        if (moving) return .6 * radius;
        return runUp ? radius + 4000. : std::fmin(limit, radius * .6);
    }
};

inline Marker marker(const EncounterView& view, const Ship& ship)
{
    const auto& story = view.campaign;
    const auto* m = story.state.current();
    if (!m || (destination(*m) >= 0 && destination(*m) != int(ship.map))) return {};
    if (m->type == Type::Deliver) return {"Outpost 01", Outpost01, OutpostRadius, true};
    const auto target = site(story.state, int(ship.map), story.tick);
    if (target.mission)
        return {m->site.name, target.position, target.radius, true, m->site.speed > 0., m->site.drift};
    if (m->type != Type::Kill && m->type != Type::Collect) return {};
    Marker nearest;
    for (const auto& unit : view.contacts)
    {
        const bool loot = m->type == Type::Collect;
        if (!unit.id || std::uint32_t(unit.species) >= std::size(ContactCatalog)) continue;
        if (loot ? !unit.loot : !unit.available() ||
            std::string_view(m->kind) != ContactCatalog[std::uint32_t(unit.species)].model) continue;
        const auto& point = loot ? unit.drop : unit.position;
        const Vector here{point.x, point.y, point.z};
        if (!loot && unit.id > ContactCount && unit.id <= WorldContacts && unit.target == ship.id)
            return {m->kind, here};
        if (!nearest.name || (here - ship.position()).squared() < (nearest.position - ship.position()).squared())
            nearest = {loot ? "Cargo" : m->kind, here};
    }
    return nearest;
}

inline std::string radio(State before, State after, bool initial, bool skipped)
{
    if (!after.valid()) return {};
    if (initial || skipped)
    {
        std::string message;
        if (skipped) message = std::string(Chapters[chapter(before.step)].title) +
            " skipped. " + rewardText(remaining(before)) + ".\n";
        return message + (after.complete() ? completionNotice(after) : transmission(*after.current()));
    }
    if (before.step >= after.step) return {};
    // A pre-existing contract can complete Standing Orders on the very
    // tick the beacon goes live. Keep both receipts even at 20 Hz.
    std::string message;
    for (int i = before.step + 1; i < after.step; ++i)
    {
        const auto& m = Steps[i - 1];
        message += std::string(m.contact.call) + ": " + m.done + " " + rewardText(m.reward) + ".\n";
    }
    return message + completionNotice(after);
}
}
