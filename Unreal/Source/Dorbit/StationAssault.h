#pragma once

#include "Encounter.h"
#include <map>

namespace DorbitFlight::Assault
{
// Round up before integer division. With fast floating point, multiplying
// by a reciprocal before ceil can turn a full emitter into 101 percent.
inline std::uint8_t integrityPercent(double level)
{
    constexpr unsigned PerPercent = unsigned(Integrity) / 100;
    static_assert(PerPercent > 0 && PerPercent * 100 == Integrity);
    return std::uint8_t((unsigned(std::ceil(level)) + PerPercent - 1) / PerPercent);
}

// Session state only. The same director advances M1 for a guest and a Linux
// authority. Connected pilots on other maps keep time running but do not
// size the wave. Only the authenticated key follows a pilot across slots.
class Run
{
    using Key = GalaxyGates::Key;
    struct Record { double damage = 0.; std::uint8_t waves = 0; };
    std::map<Key, Record> records;
    struct Unit { int lane = 0, volley = 0; Vector offset{}; };
    std::array<Unit, FleetContacts - WorldContacts> orders{};
    std::array<int, 3> order{0,1,2}, lanes{}, repairs{};
    std::array<double, 3> levels{};
    int clock = FirstDelay, empty = 0, age = 0, jam = 0;
    unsigned laneCount = 0, size = 0;
    double health = 0.;
    View state{};

    static Vector normal(Vector point) { return GalaxyGates::Boss::normalized(point); }
    static bool inDefense(const Ship& ship)
    {
        return ship.id && !ship.map && !ship.docked && !ship.rescue &&
            (ship.position() - Outpost01).squared() <= 150000. * 150000.;
    }
    void mark(int wave)
    {
        constexpr int first[] = {0, 1, 0, 2};
        state.lanes = 0;
        laneCount = 0;
        const unsigned needed = wave == 2 || wave == 3 ? 2 : 1;
        for (int i = 0; i < 3 && laneCount < needed; ++i)
        {
            const int lane = order[(first[wave - 1] + i) % 3];
            if (levels[lane] <= 0.) continue;
            lanes[laneCount++] = lane;
            state.lanes |= std::uint8_t(1u << lane);
        }
    }

    void warn(SentinelRules& fight, std::mt19937& random)
    {
        state = {};
        state.phase = Phase::Warning;
        levels.fill(Integrity);
        repairs = {};
        clock = WarningTicks;
        std::array<int, 3> crowd{};
        for (const auto& unit : fight.enemies)
            if (!unit.respawn)
                for (int i = 0; i < 3; ++i)
                    if ((unit.home().position - Emitters[i].point).squared() < 45000. * 45000.) ++crowd[i];
        std::shuffle(order.begin(), order.end(), random);
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return crowd[a] < crowd[b]; });
        mark(1);
        // Keep dormant generations across runs. Loot from a repelled wave can
        // outlive the event, and late packets must never hit the next life.
        while (fight.enemies.size() < FleetContacts)
        {
            const auto id = unsigned(fight.enemies.size()) + 1;
            auto& unit = fight.enemies.emplace_back(id, ContactHome{Species::Scout, {}});
            unit.respawn = 1;
            unit.hull = unit.shield = 0.;
        }
    }

    Vector orbit(unsigned index) const
    {
        const double angle = index * 360. * Radians / drones(state.pilots) + age * TickSeconds * .35;
        return normal({std::sin(angle), std::cos(angle), .25}) * 8500.;
    }

    void deploy(SentinelRules& fight, Group group)
    {
        for (unsigned n = 0; n < group.count; ++n)
        {
            const bool boss = group.kind == Species::Harbinger, drone = group.kind == Species::ShieldDrone;
            const auto index = WorldContacts + size;
            auto& unit = fight.enemies[index];
            auto& route = orders[size++];
            route.lane = lanes[n % laneCount];
            const auto& emitter = Emitters[route.lane];
            const auto out = normal(emitter.outward), side = attackRight(out);
            const auto vertical = Vector{-out.z * side.y, out.z * side.x, out.x * side.y - out.y * side.x};
            const double column = ((n % 5 + 1) / 2) * (n % 2 ? -3800. : 3800.);
            route.offset = out * 15000.;
            if (!boss) route.offset = route.offset + side * column + vertical *
                ((n / 5) * 3400. + (group.kind == Species::Scout ? 1800. : -1400.));
            route.volley = boss ? 300 : 60 + int(n) * 18;
            const double distance = std::clamp(ContactCatalog[unsigned(group.kind)].speed * 18., 26000., 54000.);
            auto point = drone ? fight.enemies[WorldContacts].position + orbit(n) :
                emitter.point + route.offset + out * distance;
            const auto separation = point - Outpost01;
            if (separation.squared() < Clearance * Clearance)
                point = Outpost01 + normal(separation) * Clearance;
            const auto life = unit.life + 1;
            unit = SentinelState(index + 1, {group.kind, point});
            unit.life = life;
            unit.raider = true;
            unit.hunter = !drone && (state.wave == 4 || (group.kind == Species::Scout && n % 3));
            unit.emitter = emitter.point;
            unit.facing = normal(emitter.point - point);
            if (boss)
            {
                state.stage = Stage::Shield;
                unit.commandHull = unit.hull *= durability(state.pilots);
                unit.shield *= durability(state.pilots);
            }
            health += unit.hull + unit.shield;
            for (auto& pilot : fight.pilots)
            {
                pilot.contributed &= ~unit.mask();
                pilot.shares[index] = 0;
            }
        }
        state.left += std::uint8_t(group.count);
    }

    void launch(SentinelRules& fight, unsigned pilots)
    {
        state.phase = Phase::Fighting;
        state.pilots = std::uint8_t(std::clamp(pilots, 1u, 5u));
        state.holding = 0;
        ++state.wave;
        clock = age = 0;
        size = 0;
        health = 0.;
        for (auto& entry : records) entry.second.damage = 0.;
        for (const auto group : fleet(state.wave, state.pilots))
            if (group.kind != Species::ShieldDrone) deploy(fight, group);
    }

    int target(int lane, Vector position) const
    {
        if (levels[lane] > 0.) return lane;
        int best = -1;
        for (int i = 0; i < 3; ++i)
            if (levels[i] > 0. && (best < 0 || (position - Emitters[i].point).squared() <
                (position - Emitters[best].point).squared())) best = i;
        return best;
    }

    void siege(SentinelState& unit, Unit& route, const Ship* ships, const SentinelPilot* pilots)
    {
        const int lane = target(route.lane, unit.position);
        if (lane < 0) return;
        const auto& emitter = Emitters[lane];
        unit.emitter = emitter.point;
        state.lanes |= std::uint8_t(1u << lane);
        auto goal = emitter.point + (route.lane == lane ? route.offset :
            normal(emitter.outward) * 15000. + route.offset * .3);
        if (unit.hunter && !unit.target && !unit.commandHull)
        {
            double best = 150000. * 150000.;
            for (int i = 0; i < Capacity; ++i)
            {
                if (!pilots[i].defender() || !inDefense(ships[i])) continue;
                const auto point = ships[i].position();
                const auto distance = (point - unit.position).squared();
                if (distance >= best || SectorRoutes::protectedArea(0, point) ||
                    (point - emitter.point).squared() > 69000. * 69000.) continue;
                goal = emitter.point + (point - emitter.point).limited(Tether);
                best = distance;
            }
        }
        unit.base.position = goal;
        if ((unit.target && !unit.commandHull) ||
            (unit.position - emitter.point).squared() > unit.stats().range * unit.stats().range || --route.volley > 0) return;
        route.volley = unit.commandHull ? 300 : 120;
        const double rate = unit.commandHull ? 8. : unit.base.species == Species::Heavy ? 12. :
            unit.base.species == Species::Sentinel ? 5. : 1.5;
        const double pressure = 1. + std::fmax(0., age * TickSeconds - 240.) / 30.;
        levels[lane] = std::fmax(0., levels[lane] - rate * route.volley * TickSeconds * pressure / scale(state.pilots));
    }

    void finish(SentinelRules& fight, Phase phase)
    {
        for (auto& unit : fight.enemies)
        {
            if (!unit.raider || unit.respawn) continue;
            const auto life = unit.life;
            unit = SentinelState(unit.id, unit.home());
            unit.life = life + 1;
            unit.hull = unit.shield = 0.;
            unit.respawn = 1;
            for (auto& pilot : fight.pilots) pilot.contributed &= ~unit.mask();
        }
        state.phase = phase;
        state.left = state.escorts = state.lanes = state.holding = state.frozen = 0;
        state.stage = Stage::None;
        empty = 0;
        clock = Aftermath;
        if (phase == Phase::Defeat) jam = Setback;
        for (const auto& entry : records)
            if (entry.second.waves) awards.emplace(entry.first, reward(entry.second.waves, phase == Phase::Victory));
    }

    void battle(SentinelRules& fight, const Ship* ships, const std::array<Key, Capacity>& keys)
    {
        ++age;
        for (int i = 0; i < Capacity; ++i)
        {
            auto& pilot = fight.pilots[i];
            if (pilot.assaultDamage > 0. && pilot.defender() && keys[i] != Key{})
                records[keys[i]].damage += pilot.assaultDamage;
            pilot.assaultDamage = 0.;
        }
        auto& boss = fight.enemies[WorldContacts];
        if (state.stage == Stage::Shield && boss.barrier)
        {
            boss.shield = boss.stats().shield * durability(state.pilots);
            state.stage = Stage::Barrier;
            deploy(fight, fleet(4, state.pilots)[2]);
        }
        state.left = state.escorts = state.lanes = 0;
        unsigned drone = 0;
        for (unsigned i = 0; i < size; ++i)
        {
            auto& unit = fight.enemies[WorldContacts + i];
            if (unit.base.species == Species::ShieldDrone)
            {
                unit.base.position = boss.position + orbit(drone++);
                if (!unit.respawn) ++state.escorts;
            }
            else if (!unit.respawn) siege(unit, orders[i], ships, fight.pilots);
            if (!unit.respawn) ++state.left;
        }
        if (state.stage == Stage::Barrier && !state.escorts)
        {
            boss.barrier = false;
            boss.shield = 0.;
            state.stage = Stage::Exposed;
        }
        if (boss.respawn) state.stage = Stage::None;
        if (*std::max_element(levels.begin(), levels.end()) <= 0.) return finish(fight, Phase::Defeat);
        if (state.left) return;
        for (auto& entry : records)
            if (entry.second.damage >= health / (4 * state.pilots)) entry.second.waves |= std::uint8_t(1u << (state.wave - 1));
        if (state.wave == 4) return finish(fight, Phase::Victory);
        for (auto& value : levels) if (value > 0.) value = std::fmin(Integrity, value + Integrity * .25);
        state.phase = Phase::Interval;
        clock = IntervalTicks;
        mark(state.wave + 1);
    }

    void recover(const Ship* ships, const SentinelPilot* pilots)
    {
        --jam;
        for (int lane = 0; lane < 3; ++lane)
            for (int i = 0; i < Capacity && repairs[lane] < 360; ++i)
                if (inDefense(ships[i]) && !pilots[i].escort && ships[i].velocity().squared() <= 1500. * 1500. &&
                    (ships[i].position() - Emitters[lane].point).squared() <= 7000. * 7000.)
                {
                    ++repairs[lane];
                    break;
                }
        if (*std::min_element(repairs.begin(), repairs.end()) == 360) jam = 0;
    }

public:
    // The host drains disconnected awards through the same durable profile store.
    std::map<Key, Reward> awards;
    bool active() const { return state.phase != Phase::Idle; }
    bool jammed() const { return jam != 0; }
    bool running() const { return state.phase >= Phase::Warning && state.phase <= Phase::Interval; }
    View view(const Key& key) const
    {
        View result = state;
        result.seconds = std::uint16_t(active() ? (clock + 59) / 60 : 0);
        result.jam = std::uint16_t((jam + 59) / 60);
        for (int i = 0; i < 3; ++i)
        {
            if (active()) result.integrity[i] = integrityPercent(levels[i]);
            if (jam) result.repaired[i] = std::uint8_t(repairs[i] * 100 / 360);
        }
        const auto found = records.find(key);
        if (found != records.end()) result.credited = found->second.waves;
        return result;
    }

    void advance(SentinelRules& fight, const Ship* ships, const std::array<Key, Capacity>& keys,
        bool online, bool commissioned, bool gate, std::mt19937& random)
    {
        if (!active())
        {
            if (jam) recover(ships, fight.pilots);
            if (commissioned && online && !gate && !--clock) warn(fight, random);
            return;
        }
        if (!running())
        {
            if (!--clock)
            {
                state = {};
                records.clear();
                clock = Recurrence;
            }
            return;
        }
        state.frozen = !online;
        if (!online)
        {
            if (++empty >= Abandon) finish(fight, Phase::Withdrawn);
            return;
        }
        empty = 0;
        if (state.phase == Phase::Fighting) return battle(fight, ships, keys);
        if (clock) --clock;
        if (clock && !state.holding) return;
        unsigned count = 0;
        for (int i = 0; i < Capacity; ++i)
            if (fight.pilots[i].defender() && inDefense(ships[i])) ++count;
        if (count || state.phase == Phase::Interval) return launch(fight, count);
        if (!state.holding)
        {
            state.holding = 1;
            clock = Hold;
        }
        else if (!clock) finish(fight, Phase::Withdrawn);
    }
};
}
