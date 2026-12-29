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
    Input commands[300]{};
    unsigned delivered = 0;
    REQUIRE(apply(monitor, owner, 0., authority));
    for (unsigned tick = 1; tick <= 270; ++tick)
    {
        const double now = tick * TickSeconds;
        const int steps = tick <= 21 || tick > 43 ? 1 : tick == 43 ? 12 : 0;
        for (int step = 0; step < steps; ++step)
        {
            Input input;
            input.forward = tick > 43;
            const auto sent = owner.predict(input, {});
            commands[sent.sequence - 1] = sent;
            monitor.record(now, sent.sequence, {});
        }
        for (int n = 0; n < 8 && delivered < owner.sequence; ++n)
            REQUIRE(buffer.receive(commands[delivered++]));
        simulate(authority.ship, buffer.consume(authority.ship), {});
        authority.ack = buffer.ack;
        authority.tick = tick;
        if (tick % 3 == 0) REQUIRE(apply(monitor, owner, now, authority));
    }
    // The second 120-tick window trims nine inputs at full speed.
    // The peak must survive later clean snapshots.
    REQUIRE(!monitor.correction && !monitor.snaps && std::abs(monitor.largest - 6.15) < .001);
    REQUIRE(monitor.peak.tick == 240 && monitor.peak.tickDelta == 3);
    REQUIRE(monitor.peak.ack == 228 && monitor.peak.ackDelta == 12);
    REQUIRE(monitor.peak.pending == 2 && monitor.peak.speed == 41.);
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
    const auto base = run({});
    const auto delayed = run({120, 30, 37});
    const auto repeated = run({120, 30, 37});
    REQUIRE(base.worstJitterMs < .01 && base.peakPending == 3 && !base.up.stalls && !base.down.stalls);
    REQUIRE(delayed.up.stalls == 19 && delayed.down.stalls == 6 && delayed.peakPending >= 7);
    REQUIRE(delayed.sumMs / delayed.samples > 100. && delayed.worstJitterMs >= 50. && delayed.largest > 0.);
    REQUIRE(delayed.sumMs == repeated.sumMs && delayed.largest == repeated.largest);
}
