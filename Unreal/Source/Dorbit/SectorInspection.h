#pragma once

// Camera rails used only in the editor gallery and portable route checks.
#include "Expedition.h"
#include "FlightAutopilot.h"
#include "SectorGeometry.h"

namespace DorbitFlight::SectorInspection
{
constexpr int Frames = 60, Stride = 2, LastTick = (Frames - 1) * Stride;

struct Take
{
    Vector focus, start, finish;
    Vector at(int tick) const { return start + (finish - start) * (double(tick) / LastTick); }
};

struct Viewpoint
{
    Vector focus, axis;
    double range;
};

inline Viewpoint viewpoint(std::uint32_t map, bool reverse)
{
    const bool arena = GalaxyGates::find(map) != nullptr;
    const auto focus = arena ? GalaxyGates::Exit : Expedition::location(map, Expedition::Hub);
    const auto axis = reverse ? Vector{-.4, .72, -.62} : Vector{.55, -.65, .56};
    const double range = arena ? 12500. : map == 7 ? 112000. : 71000.;
    return {focus, axis, range};
}

inline Take route(std::uint32_t map, bool reverse)
{
    const auto [focus, axis, range] = viewpoint(map, reverse);
    const bool arena = GalaxyGates::find(map) != nullptr;
    // Strafe while closing on the landmark. The return take is on the
    // opposite side and lower, with a tighter crop on the undersides.
    const auto middle = focus + axis * (range * (reverse ? .74 : 1.04));
    const auto side = FlightPath::unit({-axis.y, axis.x, 0.});
    const auto half = side * (arena ? 1600. : 2900.) - axis * (arena ? 1250. : 2500.);
    return {focus, middle - half, middle + half};
}

inline bool clear(std::uint32_t map, const Take& take)
{
    const auto* layout = SectorGeometry::layout(map);
    if (!layout || layout->shapes.empty()) return false;
    for (auto shape : layout->shapes)
    {
        // Enclose the Waymark, the 11 m chase boom and a margin for
        // decorative kit along the entire uncut segment, including the ends.
        shape.radius += 2000. - FlightPath::Clearance;
        if (FlightPath::blocks(shape, take.start, take.finish)) return false;
    }
    return true;
}
}
