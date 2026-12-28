#pragma once

#include "FlightCore.h"

namespace DorbitFlight
{
// Snapshots contain velocity and drive flags, but no pilot input axes.
// Estimate forward power in hull space so lateral dodges do not light the main jets.
inline float remoteThrottle(const Ship& ship, double forward, float previous, float seconds)
{
    if (!ship.id || ship.docked || ship.rescue) return 0.f;
    const double power = std::fmax(0., std::fmin(1., forward / std::fmax(1., ship.speed)));
    double demand = ship.boost ? 1. : ship.braking ? 0. : .46 * power;
    if (ship.cruising) demand = std::fmax(.30, demand);
    const double reverse = std::fmax(0., std::fmin(1., (-forward - 100.) / 900.));
    demand *= 1. - reverse * reverse * (3. - 2. * reverse);
    const double response = demand > previous ? 12. : 3.5;
    return float(previous + (demand - previous) * std::fmax(0., std::fmin(1., seconds * response)));
}
}
