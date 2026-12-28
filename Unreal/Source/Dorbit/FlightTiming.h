#pragma once

#include <algorithm>

namespace DorbitFlight
{
struct FlightTiming
{
    double mean, p95, p99, worst;
    int over;
};

// Sort once at the end of a nonempty window. Nearest rank includes the
// slowest sample even for the short windows around joins and departures.
inline FlightTiming summarizeTiming(double* ms, int count, double threshold)
{
    double total = 0.;
    int over = 0;
    for (int i = 0; i < count; ++i)
    {
        total += ms[i];
        if (ms[i] > threshold) ++over;
    }
    std::sort(ms, ms + count);
    return {total / count, ms[(95 * count - 1) / 100], ms[(99 * count - 1) / 100], ms[count - 1], over};
}
}
