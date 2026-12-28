#pragma once

#include "Encounter.h"
#include <map>

namespace DorbitFlight
{
// One director per connected sector. Responses outlive disconnects and
// rescues, but never leave this authority session (story_intercepts.gd).
class StoryIntercepts
{
    using Key = GalaxyGates::Key;
    std::map<Key, Campaign::State> responded;
    std::array<int, 2> mission{-1, -1};
    Key scoutPilot{};
    int delay = 0;

    static bool clear(const SentinelRules& fight, const Ship* ships, Field field,
        const SentinelState& unit, Vector point)
    {
        const auto& stats = unit.stats();
        const auto within = [point](Vector center, double radius)
        {
            return (point - center).squared() < radius * radius;
        };
        if (!within(MapOneOrigin, MapOneRadius - stats.leash - 3500.)) return false;
        const double gateRange = stats.detection + GateRadius + 3500.;
        if (!fight.sector)
        {
            if (within(Outpost01, stats.detection + OutpostRadius + 1500.)) return false;
            for (const auto& gate : GalaxyGates::Catalog)
                if (within(gate.portal, gateRange)) return false;
        }
        if (SectorRoutes::nearby(fight.sector, point, gateRange)) return false;
        for (int i = 0; i < Capacity; ++i)
            if (ships[i].id && within(ships[i].position(), 4000.)) return false;
        for (const auto& other : fight.enemies)
            if ((other.id <= ContactCount || !other.respawn) && within(other.home().position, 18000.)) return false;
        for (int i = 0; i < field.count; ++i)
        {
            const auto& shape = field.shapes[i];
            if (shape.radius > 0.)
            {
                if (within(shape.position, shape.radius + 3500.)) return false;
            }
            else
            {
                const auto d = point - shape.position;
                if (std::abs(d.x) < shape.extent.x + 3500. && std::abs(d.y) < shape.extent.y + 3500. &&
                    std::abs(d.z) < shape.extent.z + 3500.) return false;
            }
        }
        return true;
    }

    static void deploy(SentinelRules& fight, SentinelState& unit, const Ship& ship, Vector point, int grace)
    {
        const auto life = unit.life + 1;
        unit = SentinelState(unit.id, {unit.home().species, point});
        unit.life = life;
        unit.target = ship.id;
        const auto line = ship.position() - point;
        unit.facing = line * (1. / std::sqrt(line.squared()));
        unit.reload = grace;
        for (auto& pilot : fight.pilots)
        {
            pilot.contributed &= ~unit.mask();
            pilot.shares[unit.id - 1] = 0;
        }
    }

    bool hunt(SentinelRules& fight, const Ship* ships, Field field, int slot, const Key& key)
    {
        auto& scout = fight.enemies[ContactCount];
        if (delay || !scout.respawn) return false;
        const auto& ship = ships[slot];
        const auto forward = rotate(ship, {1,0,0}), side = rotate(ship, {0,1,0}), up = rotate(ship, {0,0,1});
        const auto delta = ship.position() - Outpost01;
        const auto outward = delta * (1. / std::sqrt(delta.squared()));
        const auto across = attackRight(outward);
        const Vector vertical{outward.y * across.z - outward.z * across.y,
            outward.z * across.x - outward.x * across.z, outward.x * across.y - outward.y * across.x};
        // Prefer the reticle, then sample the outbound cone between portals.
        std::array<Vector, 17> headings{forward, forward + side * .42, forward - side * .42,
            forward + up * .5, forward - up * .5, outward};
        for (int j = 0; j < 8; ++j)
            headings[6 + j] = outward + across * std::cos(j * 45. * Radians) + vertical * std::sin(j * 45. * Radians);
        headings[14] = side;
        headings[15] = side * -1.;
        headings[16] = forward * -1.;
        for (const auto heading : headings)
        {
            const auto point = ship.position() + heading * (19500. / std::sqrt(heading.squared()));
            if (!clear(fight, ships, field, scout, point) || !clearSegment(field, ship.position(), point)) continue;
            deploy(fight, scout, ship, point, 240);
            scoutPilot = key;
            mission[0] = fight.pilots[slot].campaign.step;
            return true;
        }
        fight.pilots[slot].scoutRetry = 30;
        return false;
    }

    bool active(const SentinelRules& fight, int step) const
    {
        for (unsigned j = 0; j < mission.size(); ++j)
            if (mission[j] == step && !fight.enemies[ContactCount + j].respawn) return true;
        return false;
    }

    bool approach(SentinelRules& fight, const Ship* ships, Field field, int slot, const Campaign::Target& target)
    {
        const int step = fight.pilots[slot].campaign.step;
        if (active(fight, step)) return true;

        // Local centimetres, with the longitudinal bore first.
        constexpr Vector offsets[] = {{16000,0,0}, {-16000,0,0}, {0,16000,0}, {0,-16000,0},
            {0,0,16000}, {0,0,-16000}, {12000,6000,0}, {-12000,-6000,0}, {-12000,0,6000}, {12000,0,-6000}};
        int sent = 0;
        for (unsigned j = 0; j < mission.size() && sent < target.mission->site.intercept; ++j)
        {
            auto& unit = fight.enemies[ContactCount + j];
            if (!unit.respawn) continue;
            for (const auto offset : offsets)
            {
                const auto point = target.position + offset;
                const auto distance = (point - ships[slot].position()).squared();
                const auto range = unit.stats().detection - 1000.;
                if (distance < 7500. * 7500. || distance > range * range ||
                    !clear(fight, ships, field, unit, point)) continue;
                deploy(fight, unit, ships[slot], point, 90 + sent * 60);
                mission[j] = step;
                ++sent;
                break;
            }
        }
        return sent > 0;
    }

public:
    // After movement and combat, before the ledger advances a route or scan.
    void advance(SentinelRules& fight, const Ship* ships, Field field, const GalaxyGates::Run& gates,
        const std::array<Key, Capacity>& keys, std::uint32_t tick)
    {
        if (delay) --delay;
        const auto& scout = fight.enemies[ContactCount];
        if (scoutPilot != Key{} && scout.respawn)
        {
            const auto sent = responded.find(scoutPilot);
            if (!scout.paid && sent != responded.end() && sent->second.step == mission[0])
                responded.erase(sent);
            scoutPilot = {};
            delay = 180;
        }
        for (int i = 0; i < Capacity; ++i)
        {
            auto& pilot = fight.pilots[i];
            const auto& ship = ships[i];
            if (pilot.intercept && (!--pilot.warningTicks || !active(fight, pilot.intercept - 1)))
                pilot.intercept = 0;
            if (pilot.scoutRetry) --pilot.scoutRetry;
            if (!ship.id || ship.map != fight.sector || pilot.escort || ship.rescue || ship.docked ||
                keys[i] == Key{} || gates.protects(ship.map, ship.position())) continue;
            const auto story = pilot.campaign;
            const auto target = Campaign::site(story, ship.map, tick);
            const bool hunting = Campaign::scoutHunt(story, ship.map, ship);
            if (!hunting && !Campaign::approaching(target, ship.map, ship,
                SectorRoutes::protectedArea(ship.map, ship.position()))) continue;
            const auto previous = responded.find(keys[i]);
            if (previous != responded.end() && previous->second.step == story.step &&
                (!hunting || previous->second.progress == story.progress)) continue;
            const bool dispatched = hunting ? !pilot.scoutRetry && hunt(fight, ships, field, i, keys[i]) :
                approach(fight, ships, field, i, target);
            if (!dispatched) continue;
            responded[keys[i]] = story;
            pilot.intercept = story.step + 1;
            pilot.warningTicks = 300;
        }
    }
};
}
