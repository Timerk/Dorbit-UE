#include "../Unreal/Source/Dorbit/FlightNetwork.h"
#include <cstdio>
#include <cstdlib>

using namespace DorbitFlight;
using namespace DorbitFlight::FlightNetwork;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "flight_network:%d %s\n", __LINE__, #__VA_ARGS__); std::exit(1); } } while (false)

namespace
{
struct State { Ship ship; unsigned ack; unsigned tick = 0; };

bool apply(Monitor& monitor, Prediction& owner, double now, const State& frame, Field field = {})
{
    const bool continuous = owner.ship.id && owner.ship.life == frame.ship.life;
    const auto before = owner.ship.position();
    const auto smoothed = before + owner.offset;
    if (!owner.reconcile(frame.ship, frame.ack, field)) return false;
    monitor.accept(now, owner, continuous, before, smoothed, frame.tick);
    return true;
}

void bounds()
{
    const auto config = Options::bounded(5000, 1000, 1);
    REQUIRE(config.lag == 800 && config.jitter == 200 && !config.stall);
    REQUIRE(!Options::bounded(-5, -2, 10001).active());
    Monitor monitor;
    constexpr int bytes = int(sizeof(Input));
    monitor.record(0., 1, {200, 0, 0});
    monitor.record(.05, 2, {200, 0, 0});
    REQUIRE(monitor.eligible(.08, 0, 2, 2 * bytes) == 0);
    REQUIRE(monitor.eligible(.12, 0, 2, 2 * bytes) == bytes);
    REQUIRE(monitor.eligible(.12, 0, 2, 2 * bytes - 11) == bytes - 11);
    REQUIRE(!monitor.eligible(.12, 1, 2, bytes));
    REQUIRE(monitor.eligible(.17, 1, 2, bytes) == bytes);
    REQUIRE(monitor.eligible(1., 0, 121, 121 * bytes) < 0);
    Inbox<int> inbox;
    for (int i = 0; i < 32; ++i) REQUIRE(inbox.push(.3, i));
    int value;
    REQUIRE(!inbox.push(.3, 32) && !inbox.pop(.2, value));
    for (int i = 0; i < 32; ++i) REQUIRE(inbox.pop(.3, value) && value == i);
    REQUIRE(!inbox.pop(.4, value));
}

Monitor run(Options options)
{
    const Collider wall{{3000, 0, 0}, {10, 5000, 5000}, 0};
    const Field field{&wall, 1};
    Monitor monitor;
    Prediction owner;
    InputBuffer buffer;
    State authority{Ship{1}, 0};
    Inbox<State> inbox;
    REQUIRE(apply(monitor, owner, 0., authority, field));
    Input commands[720]{};
    unsigned delivered = 0;
    bool touched = false;
    // 12 seconds of movement and evasions, followed by a drain. As on
    // the server, no burst buys more than one simulation step per tick.
    for (int i = 0; i < 780; ++i)
    {
        const double now = (i + 1) * TickSeconds;
        if (i < 720)
        {
            Input command;
            command.forward = i < 240 ? 1 : i < 480 ? -1 : 0;
            command.evade = i == 98 || i == 344;
            command.right = i > 340 && i < 500;
            commands[i] = owner.predict(command, field);
            monitor.record(now, owner.sequence, options);
        }
        const int ready = monitor.eligible(now, delivered, owner.sequence,
            int(owner.sequence - delivered) * int(sizeof(Input)));
        REQUIRE(ready >= 0);
        for (int n = 0; n < ready; n += int(sizeof(Input)))
            REQUIRE(buffer.receive(commands[delivered++]));
        simulate(authority.ship, buffer.consume(authority.ship), field);
        touched |= authority.ship.x == 2770.f;
        authority.ack = buffer.ack;
        ++authority.tick;
        if (i < 750 && i % 3 == 2)
            REQUIRE(inbox.push(monitor.down.schedule(now, options), authority));
        State frame;
        while (inbox.pop(now, frame)) REQUIRE(apply(monitor, owner, now, frame, field));
    }
    REQUIRE(touched && inbox.entries.empty() && delivered == 720 && authority.ack == 720);
    REQUIRE(!owner.size && owner.acknowledged == 720 && owner.ship.x == authority.ship.x &&
        owner.ship.y == authority.ship.y && owner.ship.vx == authority.ship.vx && owner.ship.vy == authority.ship.vy);
    REQUIRE(monitor.snapshots == 251 && monitor.samples >= 200 && monitor.peakPending < Prediction::History);
    REQUIRE(!monitor.snaps && monitor.largest < 10.);
    std::printf("lag=%d jitter=%d stall=%d mean_ack_ms=%.2f max_jitter_ms=%.2f pending=%d max_correction_m=%.3f\n",
        options.lag, options.jitter, options.stall, monitor.sumMs / monitor.samples, monitor.worstJitterMs,
        monitor.peakPending, monitor.largest);
    return monitor;
}

void burst()
{
    // One long frame at rest, then twelve catch-up inputs. The server
    // receives up to eight commands per tick and simulates exactly one.
    Monitor monitor;
    Prediction owner;
    State authority{Ship{1}, 0};
    InputBuffer buffer;
    Input commands[360]{};
    unsigned delivered = 0;
    double total = 0., offset = 0.;
    unsigned trims = 0, previousTrim = 0;
    REQUIRE(apply(monitor, owner, 0., authority));
    for (unsigned tick = 1; tick <= 333; ++tick)
    {
        const double now = tick * TickSeconds;
        const int steps = tick <= 21 || (tick > 43 && tick <= 331) ? 1 : tick == 43 ? 12 : 0;
        for (int step = 0; step < steps; ++step)
        {
            Input input;
            input.forward = tick > 43;
            const auto sent = owner.predict(input, {});
            commands[sent.sequence - 1] = sent;
            monitor.record(now, sent.sequence, {});
        }
        for (int n = 0; n < 8 && delivered < owner.sequence && !buffer.full(); ++n)
            REQUIRE(buffer.receive(commands[delivered++]));
        simulate(authority.ship, buffer.consume(authority.ship), {});
        if (buffer.ack > authority.ack + 1)
        {
            REQUIRE(buffer.ack == authority.ack + 2 && tick >= previousTrim + 8);
            REQUIRE(tick >= 240 && buffer.size >= 2);
            previousTrim = tick;
            ++trims;
        }
        authority.ack = buffer.ack;
        authority.tick = tick;
        if (tick == 330) REQUIRE(buffer.size == 2);
        if (tick % 3 == 0)
        {
            REQUIRE(apply(monitor, owner, now, authority));
            total += monitor.correction;
            offset = (std::max)(offset, std::abs(owner.offset.x) * .01);
        }
    }
    // The former 6.15 m correction is distributed over nine snapshots.
    REQUIRE(trims == 9 && !monitor.snaps && std::abs(monitor.largest - 41. / 60.) < .001);
    REQUIRE(monitor.peak.tickDelta == 3 && monitor.peak.ackDelta == 4 && monitor.peak.speed == 41.);
    REQUIRE(std::abs(total - 6.15) < .001 && offset < 1.2);
    REQUIRE(!buffer.size && !owner.size && owner.acknowledged == owner.sequence && owner.ship.x == authority.ship.x);
    std::printf("burst trims=%u max_m=%.3f total_m=%.3f offset_m=%.3f mean_ack_ms=%.2f\n",
        trims, monitor.largest, total, offset, monitor.sumMs / monitor.samples);
}

void preserveInputs()
{
    InputBuffer buffer;
    Ship ship{1};
    // Fill the queue, then keep it full for two windows. The old trim
    // discarded commands 121 through 129, starting with the dodge.
    const auto command = [](unsigned seq)
    {
        Input input;
        input.sequence = seq;
        input.forward = 1;
        if (seq == 121) input.evade = 1;
        if (seq == 122) { input.action = Dock; input.request = 1; input.transaction = 1; }
        if (seq == 123) { input.weapon = 1; input.press = 1; }
        if (seq == 124) { input.fire = 1; input.target = 1; }
        if (seq == 126) input.boost = 1;
        if (seq == 128) input.cruise = 1;
        if (seq >= 130 && seq < 180) input.request = seq;
        if (seq >= 180 && seq <= 240) input.fire = seq % 2;
        if (seq >= 241) input.life = 1;
        return input;
    };
    for (int i = 0; i < InputBuffer::Depth; ++i) REQUIRE(buffer.receive(command(buffer.received + 1)));
    REQUIRE(buffer.full() && !buffer.receive(command(buffer.received + 1)));
    REQUIRE(buffer.received == InputBuffer::Depth && !buffer.ack);
    for (unsigned tick = 1; tick <= 240; ++tick)
    {
        const auto input = buffer.consume(ship);
        REQUIRE(input.sequence == tick && buffer.ack == tick);
        simulate(ship, input, {});
        if (tick == 121) REQUIRE(input.evade && ship.cooldown);
        if (tick == 122) REQUIRE(input.action == Dock && input.request == 1 && input.transaction == 1);
        if (tick == 123) REQUIRE(input.weapon == 1 && input.press == 1);
        if (tick == 124) REQUIRE(input.fire && input.target == 1);
        REQUIRE(buffer.receive(command(buffer.received + 1)));
    }
    // Stable intent becomes eligible again. A delivery gap then exhausts
    // the reserve and must cancel any outstanding trims.
    REQUIRE(buffer.consume(ship).sequence == 241 && buffer.ack == 242);
    while (buffer.size) buffer.consume(ship);
    REQUIRE(buffer.ack == buffer.received);
    while (!buffer.full()) REQUIRE(buffer.receive(command(buffer.received + 1)));
    const auto ack = buffer.ack;
    for (int i = 1; i <= 20; ++i)
    {
        REQUIRE(buffer.consume(ship).sequence == ack + i && buffer.ack == ack + i);
        REQUIRE(buffer.receive(command(buffer.received + 1)));
    }
}

void turningStall(unsigned blocked, bool steer)
{
    // The pilot never stops sending. A stalled TCP uplink releases the
    // whole backlog at once. The server still reads only eight per tick,
    // stopping when the ring fills. Every input changes heading or thrust.
    constexpr unsigned end = 1080;
    Input commands[end]{};
    InputBuffer buffer;
    State authority{Ship{1}, 0};
    Prediction owner;
    Monitor monitor;
    REQUIRE(apply(monitor, owner, 0., authority));
    unsigned delivered = 0, trims = 0, previousTrim = 0;
    double peakDuringDrain = 0.;
    for (unsigned tick = 1; tick <= end; ++tick)
    {
        const auto now = tick * TickSeconds;
        Input input;
        input.forward = 1;
        if (steer)
        {
            input.yaw = float(std::remainder(1.2 * tick, 360.));
            input.pitch = float(20. * std::sin(.03 * tick));
        }
        else input.right = tick % 2;
        commands[tick - 1] = owner.predict(input, {});
        monitor.record(now, tick, {});
        if (tick <= 60 || tick > 60 + blocked)
            for (int n = 0; n < 8 && delivered < tick && !buffer.full(); ++n)
                REQUIRE(buffer.receive(commands[delivered++]));
        const auto applied = buffer.consume(authority.ship);
        simulate(authority.ship, applied, {});
        if (buffer.ack > authority.ack + 1)
        {
            REQUIRE(buffer.ack == authority.ack + 2 && tick >= previousTrim + 8);
            REQUIRE(buffer.size >= 2 && applied.sequence == authority.ack + 1);
            previousTrim = tick;
            ++trims;
        }
        authority.ack = buffer.ack;
        authority.tick = tick;
        if (tick % 3 == 0)
        {
            REQUIRE(apply(monitor, owner, now, authority));
            if (trims) peakDuringDrain = (std::max)(peakDuringDrain, monitor.correction);
        }
    }
    REQUIRE(trims == blocked - 2 && buffer.size == 2 && delivered == end);
    REQUIRE(owner.size == 2 && monitor.peakPending < Prediction::History && !monitor.snaps);
    REQUIRE(peakDuringDrain < 3.);
    std::printf("stall_ticks=%u steer=%d trims=%u last_trim_tick=%u pending=%d drain_peak_m=%.3f\n",
        blocked, int(steer), trims, previousTrim, owner.size, peakDuringDrain);
}

void correction()
{
    Monitor monitor;
    Prediction owner;
    State frame{Ship{1}, 0};
    REQUIRE(apply(monitor, owner, 0., frame));
    owner.ship.x += 250.f;
    REQUIRE(apply(monitor, owner, .05, frame) && monitor.correction == 2.5 && !monitor.snaps);
    REQUIRE(owner.offset.x == 250.);
    owner.ship.x += 4000.f;
    REQUIRE(apply(monitor, owner, .1, frame) && monitor.snaps == 1 && !owner.offset.squared());
    frame.ship.life++;
    frame.ship.x += 40000.f;
    REQUIRE(apply(monitor, owner, .15, frame) && monitor.snaps == 1 && !monitor.correction);
    frame.ack = 1;
    REQUIRE(!apply(monitor, owner, .2, frame) && monitor.snapshots == 4);
    monitor.frame(.05);
    monitor.remote(500.);
    monitor.remote(300.);
    REQUIRE(monitor.projectionMs == 50. && monitor.gap == 5.);
    monitor.frame(0.);
    REQUIRE(!monitor.gap && monitor.largestGap == 5.);
    Inbox<State> delayed;
    REQUIRE(delayed.push(10., frame));
    // Reconnect starts a new command sequence and forgets the old owner.
    monitor.record(.2, owner.predict({}, {}).sequence, {120, 30, 37});
    delayed.entries.clear();
    owner = {};
    monitor = {};
    REQUIRE(!delayed.pop(15., frame) && !monitor.samples && !monitor.snapshots && !monitor.snaps);
    REQUIRE(apply(monitor, owner, 15., {Ship{2}, 0}) && owner.ship.id == 2 && !owner.size);
}
}

int main()
{
    bounds();
    correction();
    burst();
    preserveInputs();
    turningStall(30, true);
    turningStall(90, true);
    turningStall(90, false);
    const auto base = run({});
    const auto delayed = run({120, 30, 37});
    const auto repeated = run({120, 30, 37});
    REQUIRE(base.worstJitterMs < .01 && base.peakPending == 3 && !base.up.stalls && !base.down.stalls);
    REQUIRE(delayed.up.stalls == 19 && delayed.down.stalls == 6 && delayed.peakPending >= 7);
    REQUIRE(delayed.sumMs / delayed.samples > 100. && delayed.worstJitterMs >= 50. && delayed.largest > 0.);
    REQUIRE(delayed.sumMs == repeated.sumMs && delayed.largest == repeated.largest);
}
