#pragma once

#include "StoryIntercepts.h"
#include "StationAssault.h"
#include "GateSession.h"
#include "SectorRoutes.h"
#include "SectorGeometry.h"

namespace DorbitFlight
{
// Stable connection slots across the entire network. Every pilot belongs to
// exactly one encounter. Maps are simulated once per tick, including empty
// ones, so drops, respawns and the other pilots never pause during a jump.
class SectorWorld
{
    static constexpr auto ArenaIndex = SectorRoutes::Sectors.size();
    std::array<Encounter, ArenaIndex + 1> sectors{};
    std::array<StoryIntercepts, ArenaIndex> intercepts{};
    std::uint32_t storyTick = 0, closedGate = 0;
    std::mt19937 director, patrolRandom;
    std::array<std::size_t, Capacity> membership{};

    void move(int slot, std::size_t next)
    {
        if (membership[slot] == next) return;
        auto& current = fight(slot);
        auto& arriving = sectors[next].fight.pilots[slot];
        arriving = current.pilots[slot];
        arriving.weapons = {};
        arriving.contributed = 0;
        arriving.arenaContributed = 0;
        arriving.intercept = 0;
        arriving.warningTicks = 0;
        arriving.shares = {};
        arriving.share = 0;
        // Event counters and their last target IDs stay together. The
        // client anchors the new map without replaying those events.
        current.bind(slot, 0);
        membership[slot] = next;
    }

    // A single extra encounter serves the currently open run. Its slots
    // are dormant until the director starts a wave or launches escorts.
    void prepareArena(std::uint32_t map)
    {
        auto& arena = sectors.back();
        arena.fight.sector = arena.map = map;
        auto& units = arena.fight.enemies;
        units.clear();
        for (unsigned i = 0; i < rosterSize(map); ++i)
        {
            auto& unit = units.emplace_back(i + 1, rosterSlot(map, i));
            unit.respawn = 1;
            unit.hull = unit.shield = 0.;
        }
    }

    void advanceRun(Ship (&ships)[Capacity])
    {
        auto& arena = sectors.back();
        auto& units = arena.fight.enemies;
        GalaxyGates::Connections peers{};
        for (int i = 0; i < Capacity; ++i)
        {
            if (!ships[i].id) continue;
            if (membership[i] == ArenaIndex && ships[i].rescue)
            {
                gates.run.depart(gates.keys[i], true);
                // Only forced rescue preserves claims on still-engaged enemies.
                const auto pending = pilot(i).contributed;
                arrive(ships[i], pilot(i), i, {0, arena.map, GalaxyGates::find(arena.map)->portal});
                move(i, 0);
                pilot(i).arenaContributed = pending;
            }
            peers[i] = {gates.keys[i], ships[i].position()};
        }
        GalaxyGates::Arena geometry{};
        geometry.rocks = sectorField(arena.map, {});
        for (unsigned i = 0; i < units.size(); ++i)
        {
            geometry.positions[i] = units[i].position;
            if (units[i].respawn) gates.run.defeated(i, units[i].life);
        }
        const auto forward = units.back().facing;
        geometry.right = attackRight(forward);
        const auto right = geometry.right;
        geometry.up = {forward.y * right.z - forward.z * right.y, forward.z * right.x - forward.x * right.z,
            forward.x * right.y - forward.y * right.x};
        const auto step = gates.run.tick(peers, geometry, director);
        for (unsigned i = 0; i < step.spawned; ++i)
        {
            const auto& spawn = step.spawns[i];
            auto& unit = units[spawn.slot];
            unit = SentinelState(spawn.slot + 1, {unit.home().species, spawn.point});
            unit.life = spawn.life;
            unit.reload = int(spawn.grace);
            arena.fight.clearCredit(unit, sectors.front().fight.pilots);
        }
        for (unsigned n = 0; n < step.winners; ++n)
            for (int i = 0; i < Capacity; ++i)
                if (peers[i].key == step.awards[n].key)
                {
                    pilot(i).victory = step.map;
                    pilot(i).wonItem = step.awards[n].item;
                }
        if (!step.closing()) return;
        if (step.event == GalaxyGates::Event::Abandoned) closedGate = GalaxyGates::DropView::Abandoned;
        if (step.event == GalaxyGates::Event::Exhausted) closedGate = GalaxyGates::DropView::Exhausted;
        for (int i = 0; i < Capacity; ++i)
            if (membership[i] == ArenaIndex)
            {
                arrive(ships[i], pilot(i), i, {0, step.map, GalaxyGates::find(step.map)->portal});
                move(i, 0);
            }
        for (auto& p : sectors.front().fight.pilots) p.arenaContributed = 0;
        arena.fight.boxes = {};
        arena.map = 0;
    }

public:
    GalaxyGates::Session gates;
    Assault::Run assault;
    bool commissioned = false;

    SectorWorld()
    {
        for (std::size_t i = 0; i < ArenaIndex; ++i)
            sectors[i].setSector(SectorRoutes::Sectors[i].id);
    }

    void seed(std::uint32_t value)
    {
        director.seed(value ^ 0x7d910ccau);
        patrolRandom.seed(value ^ 0x1247a165u);
        for (auto& encounter : sectors) encounter.fight.seed(value++);
    }

    // Called after seeding, before binding any pilots. Keep the placement
    // stream independent of cargo rolls, gate waves and siege timing.
    void startPatrols(Field mapOne)
    {
        for (std::size_t s = 0; s < ArenaIndex; ++s)
        {
            auto& encounter = sectors[s];
            auto& battle = encounter.fight;
            if (encounter.gallery || battle.livePatrols) continue;
            battle.livePatrols = true;
            const auto field = sectorField(encounter.map, mapOne);
            for (unsigned i = 0; i < ContactCount; ++i)
            {
                auto& unit = battle.enemies[i];
                relocatePatrol(battle, unit, field, nullptr, patrolRandom);
                unit.position = unit.home().position;
            }
        }
    }

    std::uint32_t campaignTick() const { return storyTick; }
    void setGallery(bool value) { sectors.front().gallery = value; }
    SentinelRules& fight(int slot) { return sectors[membership[slot]].fight; }
    SentinelPilot& pilot(int slot) { return fight(slot).pilots[slot]; }

    EncounterView view(int slot)
    {
        auto result = observe(fight(slot), slot);
        const auto status = gates.run.status(gates.keys[slot]);
        result.assault = assault.view(gates.keys[slot]);
        auto& g = result.gate;
        g.map = status.map;
        if (!g.map) result.drops.closed = closedGate;
        g.phase = status.phase;
        g.builder = status.builder;
        g.pilots = status.pilots;
        g.wave = status.wave;
        g.ticks = status.ticks;
        g.lives = status.lives;
        g.entered = status.entered;
        if (status.map == sectors.back().map && status.map)
            g.bossPhase = sectors.back().fight.enemies.back().boss.phase;
        return result;
    }

    void bind(int slot, std::uint32_t id, GalaxyGates::Key key = {})
    {
        gates.bind(slot, key == GalaxyGates::Key{} ? GalaxyGates::Key{id} : key);
        fight(slot).bind(slot, 0);
        membership[slot] = 0;
        fight(slot).bind(slot, id);
    }

    // The guest also needs the destination roster to check escort arrival slots.
    void locate(int slot, std::uint32_t map)
    {
        if (GalaxyGates::find(map)) move(slot, ArenaIndex);
        const auto* sector = SectorRoutes::find(map);
        if (sector) move(slot, std::size_t(sector - SectorRoutes::Sectors.data()));
    }

    void advance(Ship (&ships)[Capacity], const Input (&commands)[Capacity], Field mapOne)
    {
        for (int i = 0; i < Capacity; ++i)
        {
            if (!ships[i].id)
            {
                if (gates.keys[i] != GalaxyGates::Key{}) bind(i, 0);
                continue;
            }
            locate(i, ships[i].map);
            if (ships[i].docked) pilot(i).arenaContributed = 0;
        }
        bool online = false;
        for (int i = 0; i < Capacity; ++i)
        {
            if (!ships[i].id || !pilot(i).defender()) continue;
            online = true;
            if (!commissioned) commissioned = Campaign::construction(pilot(i).campaign)[0] >= 2;
        }
        sectors.front().fight.fleetPaused = assault.running() && !online;
        ++storyTick;
        if (!sectors.back().map && gates.run.openMap())
        {
            closedGate = 0;
            prepareArena(gates.run.openMap());
        }
        for (std::size_t s = 0; s < ArenaIndex + (sectors.back().map != 0); ++s)
        {
            Ship local[Capacity]{};
            for (int i = 0; i < Capacity; ++i)
                if (membership[i] == s) local[i] = ships[i];
            const auto field = sectorField(sectors[s].map, mapOne);
            auto& battle = sectors[s].fight;
            if (battle.livePatrols)
                for (unsigned i = 0; i < ContactCount; ++i)
                    if (battle.enemies[i].respawn == 1)
                        relocatePatrol(battle, battle.enemies[i], field, local, patrolRandom);
            sectors[s].advance(local, commands, field, &gates.run,
                s == ArenaIndex ? sectors.front().fight.pilots : nullptr);
            if (s < ArenaIndex && !sectors[s].gallery)
                intercepts[s].advance(sectors[s].fight, local, field, gates.run, gates.keys, storyTick);
            for (int i = 0; i < Capacity; ++i)
                if (membership[i] == s) ships[i] = local[i];
        }
        // Rescue returns the pilot to the home berth. Finish all simulations
        // before transferring the pilot so no one gets a second tick.
        for (int i = 0; i < Capacity; ++i)
            if (!ships[i].map && membership[i]) move(i, 0);
        if (!sectors.front().gallery)
        {
            assault.advance(sectors.front().fight, ships, gates.keys, online, commissioned, sectors.back().map != 0, director);
            gates.defending = assault.active();
            gates.relayJammed = assault.jammed();
            for (int i = 0; i < Capacity && !assault.awards.empty(); ++i)
            {
                if (!ships[i].id || pilot(i).escort) continue;
                auto found = assault.awards.find(gates.keys[i]);
                if (found == assault.awards.end()) continue;
                auto& owner = pilot(i);
                found->second.apply(owner.credits, owner.points, owner.pulse[2]);
                assault.awards.erase(found);
            }
        }
        if (sectors.back().map) advanceRun(ships);
    }
};

inline void restrictToSector(Snapshot& snapshot, std::uint32_t map)
{
    for (auto& other : snapshot.ships)
        if (other.map != map) other = {};
}
}
