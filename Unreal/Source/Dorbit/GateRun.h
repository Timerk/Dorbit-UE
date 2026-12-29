#pragma once

#include "GateArena.h"
#include <map>

namespace DorbitFlight::GalaxyGates
{
// One Run per authority, never one per pilot or per arena. Keep Key private.
// The authority maps authenticated identities to keys across reconnects.
using Key = std::array<std::uint32_t, 4>;
struct Peer
{
    Key key{}; // zero for an unused slot
    Vector position{};
};
using Connections = std::array<Peer, Capacity>;
enum class Phase : std::uint32_t { Closed, Waiting, Fighting, Interval, Victory };
enum class Action { Accept, Assemble };
enum class Result
{
    Ok, Invalid, Stale, Dead, AlreadyActive, AlreadyDone, Busy, NeedParts,
    Closed, NoLives, Sealed, Docked, Stabilizing, OutOfRange
};
enum class Event { Quiet, WaveStarted, Reinforced, WaveCleared, Won, Abandoned, Exhausted, Closed };
constexpr unsigned FirstDelay = 12 * 60, WaveDelay = 8 * 60, EscortDelay = 25 * 60;
constexpr unsigned AbandonTime = 120 * 60, VictoryTime = 90 * 60;

struct Status
{
    Id map = 0;
    Phase phase = Phase::Closed;
    unsigned builder = 0, pilots = 0, wave = 0, waves = 0, ticks = 0, lives = 0;
    bool entered = false, inside = false;
    bool open() const { return phase != Phase::Closed && phase != Phase::Victory; }
    bool paused() const { return open() && !pilots; }
};

// No identity tokens or compiler-dependent bool representations on the wire.
struct View
{
    Progress progress{};
    Id map = 0;
    Phase phase = Phase::Closed;
    unsigned builder = 0, pilots = 0, wave = 0, ticks = 0, lives = 0, entered = 0, bossPhase = 0;
    Id openMap() const { return phase != Phase::Victory ? map : 0; }
    bool canMark(Id location) const
    {
        if (find(location)) return map == location && phase != Phase::Fighting;
        return openMap() && lives;
    }

    bool valid(Id location, bool rescued) const
    {
        if (!progress.valid()) return false;
        const auto* gate = find(map);
        if (!gate) return !map && !find(location) && phase == Phase::Closed &&
            !builder && !pilots && !wave && !ticks && !lives && !entered && !bossPhase;
        if (!builder || pilots > Capacity || lives > Lives || entered > 1 || (!entered && lives != Lives) ||
            bossPhase > 3 || (bossPhase && wave != gate->waves)) return false;
        if (find(location) && (location != map || rescued || !entered || !pilots || !lives)) return false;
        switch (phase)
        {
        case Phase::Waiting: return !wave && ticks && ticks <= FirstDelay;
        case Phase::Fighting: return wave && wave <= gate->waves && !ticks;
        case Phase::Interval: return wave && wave < gate->waves && ticks && ticks <= WaveDelay;
        case Phase::Victory: return wave == gate->waves && ticks && ticks <= VictoryTime;
        default: return false;
        }
    }
};
static_assert(sizeof(View) == 72);

// One mask per displayed box. The run end reason lasts until the next
// assembly so skipped network snapshots cannot hide a closure.
struct DropView
{
    static constexpr std::uint32_t Abandoned = 1, Exhausted = 2;
    std::array<std::uint8_t, MaxContacts> parts{};
    std::uint32_t closed = 0;

    static constexpr std::uint8_t mask(const Parts& stock)
    {
        return std::uint8_t((stock[0] ? 1 : 0) | (stock[1] ? 2 : 0) | (stock[2] ? 4 : 0));
    }
    static constexpr const char* names(unsigned bits)
    {
        constexpr const char* labels[] = {"", "Vashar", "Korrath", "Vashar + Korrath",
            "Sylith", "Vashar + Sylith", "Korrath + Sylith", "Vashar + Korrath + Sylith"};
        return bits < 8 ? labels[bits] : "";
    }
};
static_assert(sizeof(DropView) == 24);

struct Spawn
{
    unsigned slot = 0;
    std::uint32_t life = 0;
    Vector point{};
    unsigned grace = 0; // ticks before shooting
};
struct Winner
{
    Key key{};
    bool item = false;
};
struct Step
{
    Event event = Event::Quiet;
    Id map = 0;
    unsigned spawned = 0, winners = 0;
    std::array<Spawn, MaxEnemies> spawns{};
    std::array<Winner, Capacity> awards{};

    // Transfer remaining ships to M1, clear arena loot and reset combat.
    bool closing() const
    {
        return event == Event::Abandoned || event == Event::Exhausted || event == Event::Closed;
    }
};

struct Jump
{
    Id source, destination;
    Vector position;
    bool alive, docked;
    unsigned cooldown;
};

class Run
{
    struct Participant
    {
        unsigned lives = Lives;
        bool inside = false;
    };
    std::map<Key, Participant> participants;
    const Definition* gate = nullptr;
    Phase phase = Phase::Closed;
    unsigned builder = 0, pilots = 0, wave = 0, clock = 0, empty = 0, escort = 0;
    std::array<std::uint32_t, MaxEnemies> live{};
    std::uint32_t serial = 0;

    void spawn(Step& step, unsigned slot, Vector point, unsigned grace = 0)
    {
        if (!++serial) ++serial;
        live[slot] = serial;
        step.spawns[step.spawned++] = {slot, serial, point, grace};
    }

    template<class Roll>
    void startWave(Step& step, Field rocks, Roll& roll)
    {
        phase = Phase::Fighting;
        step.event = Event::WaveStarted;
        escort = 0;
        const auto counts = gate->counts(++wave, pilots);
        if (counts.boss) spawn(step, gate->size() - 1, wavePoint(true, rocks, roll));
        for (unsigned i = 0; i < counts.runners; ++i)
            spawn(step, i, wavePoint(false, rocks, roll));
        for (unsigned i = 0; i < counts.guards; ++i)
            spawn(step, gate->pool.runners + i, wavePoint(false, rocks, roll));
    }

    bool blocked(Vector point, const Arena& arena, const Connections& peers, const Step& step) const
    {
        if (!clear(arena.rocks, point, 1200.)) return true;
        for (const auto& peer : peers)
        {
            const auto it = participants.find(peer.key);
            if (it != participants.end() && it->second.inside &&
                (peer.position - point).squared() < 3500. * 3500.) return true;
        }
        for (unsigned i = 0; i < gate->size(); ++i)
        {
            if (!live[i]) continue;
            auto position = arena.positions[i];
            for (unsigned j = 0; j < step.spawned; ++j)
                if (step.spawns[j].slot == i) position = step.spawns[j].point;
            if ((position - point).squared() < 1500. * 1500.) return true;
        }
        return false;
    }

    void reinforce(Step& step, const Arena& arena, const Connections& peers)
    {
        const auto boss = arena.positions[gate->size() - 1];
        double side = -6800.;
        for (unsigned i = 0; i < gate->pool.runners && step.spawned < EscortCount; ++i)
        {
            if (live[i]) continue;
            for (double angle : {0., .6, -.6, 1.2, -1.2})
            {
                const auto point = boss + (arena.right * std::cos(angle) - arena.up * std::sin(angle)) * side;
                if (blocked(point, arena, peers, step)) continue;
                spawn(step, i, point, 60);
                step.event = Event::Reinforced;
                break;
            }
            side = -side;
        }
    }

    template<class Roll>
    void win(Step& step, const Connections& peers, Roll& roll)
    {
        phase = Phase::Victory;
        clock = VictoryTime;
        step.event = Event::Won;
        // Connected entrants win even after exiting, dying or spending
        // their last life. Assembly alone never qualifies the builder.
        for (const auto& peer : peers)
        {
            if (!participants.count(peer.key)) continue;
            bool duplicate = false;
            for (unsigned i = 0; i < step.winners; ++i)
                if (step.awards[i].key == peer.key) duplicate = true;
            if (!duplicate)
                step.awards[step.winners++] = {peer.key, unit(roll) < gate->reward.percent / 100.};
        }
    }

    void close(Step& step, Event reason)
    {
        step.event = reason;
        // Keep the generation across runs so stale combat cannot kill a
        // new occupant of the same pool slot even in the same arena.
        const auto generation = serial;
        *this = Run{};
        serial = generation;
    }

public:
    Status status(const Key& key) const
    {
        if (!gate) return {};
        const auto it = participants.find(key);
        const bool entered = it != participants.end();
        return {gate->map, phase, builder, pilots, wave, gate->waves, clock,
            entered ? it->second.lives : Lives, entered, entered && it->second.inside};
    }

    Id openMap() const { return gate && phase != Phase::Victory ? gate->map : 0; }
    bool protects(Id map, Vector position) const
    {
        return !map && openMap() && (position - gate->portal).squared() <= GateRadius * GateRadius;
    }

    // Stage on copies of the profile and run. Publish the run only after
    // the profile commit succeeds. Caller checks identity and ship life.
    // The source's menu actions are available anywhere while alive.
    Result request(Action action, Id map, unsigned peer, bool alive, std::uint32_t sequence,
        std::uint32_t& revision, Progress& progress)
    {
        const auto* def = find(map);
        if (!def || !peer || !progress.valid() || !sequence || sequence > ProfileLimit) return Result::Invalid;
        if (!alive) return Result::Dead;
        if (sequence != revision + 1) return Result::Stale;
        auto& stock = progress.gates[map - Vashar];
        if (action == Action::Accept)
        {
            if (stock.signal == SignalState::Active) return Result::AlreadyActive;
            if (stock.signal == SignalState::Done) return Result::AlreadyDone;
            stock.signal = SignalState::Active;
        }
        else if (action == Action::Assemble)
        {
            if (gate) return Result::Busy;
            if (stock.parts < def->cost) return Result::NeedParts;
            stock.parts -= def->cost;
            if (stock.signal == SignalState::Done) stock.signal = SignalState::Available;
            gate = def;
            builder = peer;
            phase = Phase::Waiting;
            clock = FirstDelay;
        }
        else return Result::Invalid;
        revision = sequence;
        return Result::Ok;
    }

    // Use authoritative ship state. On success the caller must complete
    // the transfer, clear combat and start the shared 120-tick jump cooldown.
    Result jump(const Key& key, const Jump& flight)
    {
        if (key == Key{}) return Result::Invalid;
        if (!flight.alive) return Result::Dead;
        if (flight.docked) return Result::Docked;
        const bool entering = flight.source == 0;
        if (!gate || (entering ? !openMap() || flight.destination != gate->map :
            flight.source != gate->map || flight.destination != 0)) return Result::Closed;
        const auto point = entering ? gate->portal : Exit;
        if (!((flight.position - point).squared() <= JumpRadius * JumpRadius)) return Result::OutOfRange;
        if (flight.cooldown) return Result::Stabilizing;
        if (entering)
        {
            auto& pilot = participants[key];
            if (pilot.inside) return Result::Invalid;
            if (!pilot.lives) return Result::NoLives;
            pilot.inside = true;
            ++pilots;
            empty = 0;
        }
        else
        {
            if (phase == Phase::Fighting) return Result::Sealed;
            if (!depart(key, false)) return Result::Invalid;
        }
        return Result::Ok;
    }

    // Death costs a life in any phase. A living quit/disconnect pays only
    // mid-wave. Removing membership immediately prevents a second debit.
    bool depart(const Key& key, bool died)
    {
        const auto it = participants.find(key);
        if (it == participants.end() || !it->second.inside) return false;
        auto& pilot = it->second;
        pilot.inside = false;
        --pilots;
        if (died || phase == Phase::Fighting) --pilot.lives;
        return true;
    }

    std::uint32_t life(unsigned slot) const { return slot < live.size() ? live[slot] : 0; }
    bool defeated(unsigned slot, std::uint32_t generation)
    {
        if (!generation || life(slot) != generation) return false;
        live[slot] = 0;
        return true;
    }

    // One authority tick (60 Hz), after deaths, disconnects and transfers.
    // Commit the Won batch together before publishing it. On save failure
    // stop the session, never reroll. Closing events retain the old map ID.
    template<class Roll>
    Step tick(const Connections& peers, const Arena& arena, Roll&& roll)
    {
        Step step;
        if (!gate) return step;
        step.map = gate->map;
        if (phase == Phase::Victory)
        {
            if (!--clock) close(step, Event::Closed);
        }
        else if (!pilots)
        {
            bool exhausted = !participants.empty();
            for (const auto& entry : participants)
                if (entry.second.lives) { exhausted = false; break; }
            if (exhausted) close(step, Event::Exhausted);
            else if (++empty >= AbandonTime) close(step, Event::Abandoned);
        }
        else if (phase == Phase::Waiting || phase == Phase::Interval)
        {
            if (!--clock) startWave(step, arena.rocks, roll);
        }
        else
        {
            if (live[gate->size() - 1] && ++escort == EscortDelay)
            {
                escort = 0;
                reinforce(step, arena, peers);
            }
            for (auto generation : live) if (generation) return step;
            if (wave == gate->waves) win(step, peers, roll);
            else
            {
                phase = Phase::Interval;
                clock = WaveDelay;
                step.event = Event::WaveCleared;
            }
        }
        return step;
    }
};
}
