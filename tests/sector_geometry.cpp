#include "../Unreal/Source/Dorbit/SectorGeometry.h"
#include "../Unreal/Source/Dorbit/FlightAutopilot.h"
#include <cassert>

namespace
{
using namespace DorbitFlight;

void checkField(unsigned map, int count, int spheres)
{
    const Field field = sectorField(map, {});
    assert(field.count == count && field.count <= FlightPath::MaxShapes);
    int rocks = 0;
    for (int i = 0; i < count; ++i)
    {
        const auto& c = field.shapes[i];
        assert((c.position - MapOneOrigin).squared() < 400000. * 400000.);
        if (c.radius > 0.)
        {
            assert(c.extent.squared() == 0.);
            ++rocks;
        }
        else assert(c.extent.x > 0 && c.extent.y > 0 && c.extent.z > 0);
    }
    assert(rocks == spheres);

    // The pilot hull should stop on the near surface of the first core rock.
    const auto& first = field.shapes[0];
    Vector p = first.position + Vector{first.radius + 230., 0, 0}, v{-1800., 0, 0};
    field.move(p, v);
    assert(std::abs(p.x - first.position.x - first.radius - 220.) < .001 && v.squared() < .001);
}

void checkGate(unsigned map, Vector gate)
{
    const auto field = sectorField(map, {});
    for (int i = 0; i < field.count; ++i)
    {
        const auto& c = field.shapes[i];
        const double separation = FlightPath::length(c.position - gate) - c.radius - FlightPath::length(c.extent);
        assert(separation > 7500. + FlightPath::Clearance);
    }
}
}

int main()
{
    const Collider berth{};
    const Field home{&berth, 1};
    assert(sectorField(0, home).shapes == &berth && sectorField(0, home).count == 1);
    assert(sectorField(8, home).count == 0);
    for (unsigned map : {4u, 5u, 6u}) assert(sectorField(map, home).count == 24);
    const auto patrol = sectorField(1, home);
    checkField(1, 96, 77);
    checkField(2, 61, 24);
    checkField(3, 53, 25);
    checkField(7, 113, 24);
    assert(sectorField(1, home).shapes == patrol.shapes);

    // Local endpoints of every off-world gate, including both M5 directions.
    checkGate(1, {-85500, 0, -8000});
    checkGate(1, {39500, -78000, 18000});
    checkGate(1, {39500, 78000, -18000});
    checkGate(2, {-25500, 75000, -12000});
    checkGate(2, {44500, -72000, 22000});
    checkGate(3, {-25500, -76000, 8000});
    checkGate(3, {44500, 73000, -16000});
    checkGate(3, {-90500, 0, 0});
    checkGate(7, {-90500, 0, 0});

    using FlightPath::clear;
    assert(!clear(patrol, {152500,-238900,-35000}, {152500,-238900,-72000})); // Kepler ore
    assert(!clear(sectorField(2, home), {-186500,175000,-36000}, {-186500,175000,-72000})); // Ashfall deck
    assert(!clear(sectorField(3, home), {-180500,-175000,63800}, {-180500,-150000,63800})); // Meridian reed
    const auto orchard = sectorField(7, home);
    assert(clear(orchard, {-90500,0,0}, {264500,0,0})); // The full rescue approach
    assert(!clear(orchard, {179500,0,0}, {179500,30000,0})); // Central load ring
}
