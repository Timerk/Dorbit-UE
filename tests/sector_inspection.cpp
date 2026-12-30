#include "../Unreal/Source/Dorbit/SectorInspection.h"

#include <cassert>

int main()
{
    using namespace DorbitFlight;
    namespace I = SectorInspection;
    static_assert(I::Frames * I::Stride == 120 && I::Frames * 14 == 840);
    for (unsigned map = 1; map <= 7; ++map)
    {
        const auto far = I::route(map, false), near = I::route(map, true);
        assert((far.focus - near.focus).squared() == 0.);
        assert((far.finish - far.focus).dot(near.start - far.focus) < 0.);
        assert((near.start - far.focus).squared() < (far.finish - far.focus).squared());
        for (auto take : {far, near})
        {
            assert(I::clear(map, take));
            const auto travel = take.finish - take.start;
            const double speed = FlightPath::length(travel) * 60. / I::LastTick;
            assert(speed >= 2000. && speed < 4100.);
            double distance = FlightPath::length(take.start - take.focus);
            for (int tick = 1; tick <= I::LastTick; ++tick)
            {
                const auto point = take.at(tick);
                const double next = FlightPath::length(point - take.focus);
                assert(next < distance && next > (GalaxyGates::find(map) ? 7500. : 48000.));
                assert(FlightPath::length(point - take.at(tick - 1)) > 30.);
                distance = next;
            }
            take.finish = SectorGeometry::layout(map)->shapes.front().position;
            assert(!I::clear(map, take));
        }
    }
}
