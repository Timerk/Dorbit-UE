#pragma once

#include "FlightPrediction.h"
#include <algorithm>
#include <array>
#include <deque>

namespace DorbitFlight::FlightNetwork
{
// Simulate ordered TCP delivery after login. A lost segment delays following
// data until retransmission. Never omit or duplicate a command or snapshot.
struct Options
{
    int lag = 0, jitter = 0, stall = 0;

    static Options bounded(int ms, int spread, int every)
    {
        return {std::clamp(ms, 0, 800), std::clamp(spread, 0, 200),
            every >= 2 && every <= 10000 ? every : 0};
    }
    bool active() const { return lag || jitter || stall; }
};

struct Channel
{
    std::uint32_t seed;
    unsigned count = 0, stalls = 0;
    double last = 0;

    double schedule(double now, Options options)
    {
        seed = 1664525u * seed + 1013904223u;
        const double variation = (seed / 2147483648. - 1.) * options.jitter;
        double due = now + (std::max)(0., (options.lag + variation) * .0005);
        ++count;
        if (options.stall && (count % unsigned(options.stall)) == 0)
        {
            due += .080;
            ++stalls;
        }
        last = (std::max)(last, due);
        return last;
    }
};

// Bound memory even if the peer sends snapshots faster than 20 Hz. Only
// complete frames wait here. Socket fragments still belong to FlightLink.
template<class Packet>
struct Inbox
{
    struct Entry { double due; Packet packet; };
    std::deque<Entry> entries;

    bool push(double due, const Packet& packet)
    {
        if (entries.size() >= 32) return false;
        entries.push_back({due, packet});
        return true;
    }
    bool pop(double now, Packet& packet)
    {
        if (entries.empty() || entries.front().due > now) return false;
        packet = entries.front().packet;
        entries.pop_front();
        return true;
    }
};

struct Monitor
{
    struct Stamp { std::uint32_t sequence; double start, due; };
    std::array<Stamp, Prediction::History> sent{};
    Channel up{701}, down{1031};
    unsigned samples = 0, snapshots = 0, snaps = 0, remoteFrames = 0, highestAck = 0;
    int peakPending = 0;
    double ackMs = 0, sumMs = 0, previous = 0, jitterMs = 0, worstJitterMs = 0;
    double correction = 0, largest = 0, projectionMs = 0, gap = 0, largestGap = 0;

    struct Peak
    {
        std::uint32_t tick = 0, tickDelta = 0, ack = 0, ackDelta = 0;
        int pending = 0;
        double speed = 0;
    };
    Peak peak{};
    std::uint32_t lastTick = 0;

    void record(double now, std::uint32_t seq, Options options)
    {
        peakPending = (std::max)(peakPending, int(seq - highestAck));
        sent[seq % sent.size()] = {seq, now, options.active() ? up.schedule(now, options) : now};
    }

    // Only the first outstanding command can be partially written. Count
    // backwards from the byte tail so resuming that command never leaks any
    // of the next one before its own deadline.
    int eligible(double now, std::uint32_t sentThrough, std::uint32_t sequence, int bytes) const
    {
        const auto count = sequence - sentThrough;
        if (count > sent.size()) return -1;
        for (std::uint32_t i = 1; i <= count; ++i)
        {
            const auto& stamp = sent[(sentThrough + i) % sent.size()];
            if (stamp.sequence != sentThrough + i) return -1;
            if (stamp.due > now) return bytes - int(count - i + 1) * int(sizeof(Input));
        }
        return bytes;
    }

    // This is elapsed time from prediction to acknowledgement. It includes
    // server buffering and the wait for the next snapshot, unlike a ping.
    void accept(double now, const Prediction& owner, bool continuous, Vector predicted, Vector smoothed,
        std::uint32_t tick)
    {
        if (snapshots++)
        {
            const double error = std::abs((now - previous) * 1000. - 50.);
            jitterMs += (error - jitterMs) * .1;
            worstJitterMs = (std::max)(worstJitterMs, error);
        }
        previous = now;
        const auto ack = owner.acknowledged;
        const auto ackDelta = ack - highestAck;
        if (ack > highestAck)
        {
            highestAck = ack;
            const auto& stamp = sent[ack % sent.size()];
            if (stamp.sequence == ack)
            {
                ackMs = (now - stamp.start) * 1000.;
                sumMs += ackMs;
                ++samples;
            }
        }
        correction = continuous ? std::sqrt((predicted - owner.ship.position()).squared()) * .01 : 0.;
        // ACKs can cover discarded commands. Compare with authority ticks
        // across the same two snapshots, even after a delayed socket read.
        if (correction > largest)
        {
            largest = correction;
            peak = {tick, tick - lastTick, ack, ackDelta, owner.size,
                std::sqrt(owner.ship.velocity().squared()) * .01};
        }
        lastTick = tick;
        if (continuous && !owner.offset.squared() && (smoothed - owner.ship.position()).squared() > 1000. * 1000.)
            ++snaps;
    }

    void frame(double projectedSeconds)
    {
        projectionMs = projectedSeconds * 1000.;
        gap = 0;
    }
    void remote(double residualCm)
    {
        ++remoteFrames;
        gap = (std::max)(gap, residualCm * .01);
        largestGap = (std::max)(largestGap, gap);
    }
};
}
