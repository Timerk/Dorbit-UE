#include "../Unreal/Source/Dorbit/FlightTiming.h"
#include <cassert>

int main()
{
    double samples[100];
    for (int i = 0; i < 100; ++i) samples[i] = 100 - i;
    const auto frames = DorbitFlight::summarizeTiming(samples, 100, 50.);
    assert(frames.mean == 50.5 && frames.p95 == 95 && frames.p99 == 99);
    assert(frames.worst == 100 && frames.over == 50);

    double shortWindow[]{16.667, 0.1, 16.666};
    const auto ticks = DorbitFlight::summarizeTiming(shortWindow, 3, 1000. / 60.);
    assert(ticks.over == 1 && ticks.p95 == 16.667 && ticks.p99 == ticks.worst);
    const auto join = DorbitFlight::summarizeTiming(shortWindow, 1, 1000. / 60.);
    assert(join.p95 == join.mean && join.p99 == join.worst && !join.over);
}
