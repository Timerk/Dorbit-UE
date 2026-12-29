#pragma once

#include "FlightCore.h"
#include <array>

namespace DorbitFlight
{
struct Gamepad
{
    enum Button { A, B, X, Y, LB, RB, LT, RT, L3, R3, View, Up, Right, Down, Left, Start, Buttons };
    enum Action { Modifier, Fire, Boost, Cycle, Rise, Descend, Rocket, Launcher, Cruise, Evade, Map,
        Jump, Relay, RepairHull, Autopilot, Reticle, Discoveries, Slot1, Slot2, Slot3, Slot4, Slot5,
        Slot6, Slot7, Slot8, Slot9, Slot10, Actions };
    // Start always opens or leaves the menu. Chords occupy a separate range.
    static constexpr int chord = Buttons;
    std::array<int, Actions> codes{LB, RT, LT, RB, A, B, X, Y, L3, R3, View,
        chord+A, chord+B, chord+X, chord+Y, chord+RB, chord+View, Up, Right, Down, Left,
        chord+Up, chord+Right, chord+Down, chord+Left, chord+LT, chord+RT};
    int sensitivity = 100, deadZone = 15;
    bool invert = false;

    int find(int code) const
    {
        for (int i = 0; i < Actions; ++i)
            if (codes[i] == code) return i;
        return Actions;
    }

    int action(int button, bool shifted) const
    {
        const int second = shifted ? find(chord + button) : Actions;
        return second == Actions ? find(button) : second;
    }

    bool valid() const
    {
        if (codes[Modifier] < 0 || codes[Modifier] >= Start) return false;
        for (int i = 0; i < Actions; ++i)
        {
            const int code = codes[i];
            if (code < 0 || code >= chord * 2 || code % chord == Start ||
                code == chord + codes[Modifier] || find(code) != i) return false;
        }
        return true;
    }

    bool bind(int index, int code)
    {
        if (index < 0 || index >= Actions || code < 0 || code >= chord * 2 || code % chord == Start ||
            (index == Modifier ? code >= chord : code % chord == codes[Modifier])) return false;
        const int old = codes[index];
        const int other = find(code);
        if (other != Actions) codes[other] = old;
        if (index == Modifier)
        {
            const int stranded = find(chord + code);
            if (stranded != Actions) codes[stranded] = chord + old;
        }
        codes[index] = code;
        return true;
    }

    double scale(double length, double power) const
    {
        const double dead = deadZone * .01;
        if (!(length > dead) || !std::isfinite(length)) return 0.;
        return std::pow(std::fmin(1., (length - dead) / (.95 - dead)), power) / length;
    }

    static bool trigger(double value, bool held) { return value >= (held ? .35 : .5); }

    // The authority accepts only -1, 0, +1 per axis. At each physics tick
    // choose the legal thrust sample that best tracks the requested velocity.
    // Never edit velocity or replay the stick when correcting network prediction.
    static void steer(Input& command, const Ship& source, Vector axes)
    {
        const auto sign = [](double n) { return std::int8_t((n > 0.) - (n < 0.)); };
        if (!allowsCruise(source.map)) command.cruise = 0;
        command.forward = sign(axes.x);
        command.right = sign(axes.y);
        command.up = sign(axes.z);
        if (command.evade || axes.squared() == 0.) return;
        Ship facing = source;
        facing.pitch = command.pitch;
        facing.yaw = command.yaw;
        const double speed = source.speed + (command.cruise ? 24000. : command.boost ? 4200. : 0.);
        const Vector target = rotate(facing, axes.limited(1.) * speed);
        double best = -1.;
        const Input full = command;
        const int mask = int(!!full.forward) + 2 * int(!!full.right) + 4 * int(!!full.up);
        for (int subset = mask; ; subset = (subset - 1) & mask)
        {
            // A neutral sample disengages cruise and initiates braking.
            if (!subset && command.cruise) break;
            Input sample = full;
            if (!(subset & 1)) sample.forward = 0;
            if (!(subset & 2)) sample.right = 0;
            if (!(subset & 4)) sample.up = 0;
            Ship next = source;
            simulate(next, sample, {});
            const double error = (next.velocity() - target).squared();
            if (best < 0. || error < best)
            {
                best = error;
                command = sample;
            }
            if (!subset) break;
        }
    }
};
}
