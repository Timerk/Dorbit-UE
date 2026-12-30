#pragma once

#include "FlightCore.h"
#include "ResourceBoosts.h"

namespace DorbitFlight
{
// TCP preserves order. Buffer short bursts but never buy extra simulation time.
struct InputBuffer
{
    static constexpr int Depth = 12;
    Input queue[Depth]{}, last{};
    int first = 0, size = 0, starved = 0, window = 0, minimum = Depth;
    int spacing = 0;
    bool draining = false;
    std::uint32_t received = 0, ack = 0;

    bool full() const { return size == Depth; }

    void discard()
    {
        ack = queue[first].sequence;
        first = (first + 1) % Depth;
        --size;
    }

    bool receive(Input input)
    {
        if (full() || !input.valid() || input.sequence != received + 1) return false;
        received = input.sequence;
        queue[(first + size++) % Depth] = input;
        return true;
    }

    // Axes and absolute aim are sampled continuously, including analog
    // thrust represented by alternating digital commands. Requiring exact
    // repeats would keep an entire stall queued while the pilot steers.
    // Keep the first sample of every mode change and all one-shot orders.
    static bool sameMode(const Input& a, const Input& b)
    {
        return !a.evade && !b.evade && !a.action && !b.action && !a.weapon && !b.weapon &&
            a.life == b.life && a.boost == b.boost && a.cruise == b.cruise &&
            a.fire == b.fire && a.encounter == b.encounter && a.target == b.target && a.pulse == b.pulse &&
            a.request == b.request && a.transaction == b.transaction && a.press == b.press &&
            a.rocketTarget == b.rocketTarget && a.rocketLife == b.rocketLife;
    }

    Input consume(const Ship& ship)
    {
        if (size)
        {
            last = queue[first];
            discard();
            starved = 0;
        }
        else if (++starved > 30)
        {
            last = Input{};
            last.life = ship.life;
            last.yaw = ship.yaw;
            last.pitch = ship.pitch;
        }
        // Once the backlog persists for a window, drain down to reserve,
        // including samples still held in TCP. Coalesce at most one extra
        // movement sample every eight ticks and simulate exactly one.
        constexpr int reserve = 2;
        if (spacing) --spacing;
        if (size < minimum) minimum = size;
        if (++window == 120)
        {
            draining = minimum > reserve;
            minimum = Depth;
            window = 0;
        }
        if (size <= reserve) draining = false;
        if (draining && !spacing && sameMode(last, queue[first]))
        {
            discard();
            spacing = 8;
            if (size == reserve) draining = false;
        }
        if (size < minimum) minimum = size;
        return last;
    }
};

struct Prediction
{
    static constexpr int History = 120;
    Input pending[History]{};
    int first = 0, size = 0;
    std::uint32_t sequence = 0, acknowledged = 0;
    Ship ship{};
    Vector offset{};
    BoostReserve engine{};
    GeneratorStats base{0., 0.};

    void move(const Input& input, Field field)
    {
        const auto percent = boostPercent(EngineBoost, engine.resource);
        simulate(ship, input, field, percent, base.boost * (100 + percent));
        // Recover fractional Cruise fittings from the owner loadout, before rounding.
        if (engine.tick()) ship.speed = base.speed ? base.speedCm() : ship.speed * 100 / (100 + percent);
    }

    Input predict(Input input, Field field)
    {
        input.sequence = ++sequence;
        if (size == History)
        {
            first = (first + 1) % History;
            --size;
        }
        pending[(first + size++) % History] = input;
        move(input, field);
        offset = offset * std::exp(-TickSeconds / .12);
        return input;
    }

    bool reconcile(const Ship& authority, std::uint32_t ack, Field field, BoostReserve reserve = {},
        GeneratorStats fitting = {0., 0.})
    {
        if (ack < acknowledged || ack > sequence) return false;
        acknowledged = ack;
        while (size && pending[first].sequence <= ack)
        {
            first = (first + 1) % History;
            --size;
        }
        const Vector previous = ship.position();
        const bool joining = !ship.id || ship.life != authority.life;
        ship = authority;
        engine = reserve;
        base = fitting;
        for (int i = 0; i < size; ++i) move(pending[(first + i) % History], field);
        offset = offset + previous - ship.position();
        if (joining || offset.squared() > 1000. * 1000.) offset = {};
        return true;
    }
};
}
