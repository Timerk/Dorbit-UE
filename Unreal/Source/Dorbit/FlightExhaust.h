#pragma once

#include "Shipyard.h"

// Dorbit scripts/ship_finish.gd and ship_exhaust.gd. Dimensions multiply
// the mounted nozzle radius. Colours are sRGB until the renderer reads them.
namespace DorbitFlight::Exhaust
{
enum class Aperture { Slot, Turbine, Needle, Reactor };

struct Profile
{
    Aperture Shape;
    unsigned Ion, Lens;
    float Width, Length, Height, Rise, Fall, NeckPower;

    constexpr double Extent(double Radius, double Thrust, double Boost) const
    {
        return Radius * (2.5 + 9.5 * Thrust) * (1. + .3 * Boost) * Length;
    }
};

constexpr Profile ForHull(std::uint32_t Index)
{
    switch (Index)
    {
    case shipModel("liberator"):
    case shipModel("piranha"):
        return {Aperture::Slot, 0x30baff, 0x30baff, 1.13f, 1.f, .56f, 15.f, 4.f, .75f};
    case shipModel("nostromo"):
    case shipModel("bigboy"):
    case shipModel("leonov"):
    case shipModel("goliath"):
        return {Aperture::Turbine, 0x538aff, 0x538aff, 1.12f, .84f, 1.12f, 8.f, 2.5f, 1.55f};
    case shipModel("yamato"):
        return {Aperture::Needle, 0xff922c, 0xff922c, .86f, .88f, 1.04f, 10.f, 2.8f, 1.1f};
    case shipModel("phoenix"):
        return {Aperture::Needle, 0x777fff, 0x777fff, .82f, 1.27f, .96f, 24.f, 7.f, .48f};
    case shipModel("vengeance"):
    case shipModel("spearhead"):
        return {Aperture::Needle, 0x777fff, 0x777fff, .66f, 1.17f, .87f, 24.f, 7.f, .48f};
    case shipModel("aegis"):
    case shipModel("defcom"):
        return {Aperture::Reactor, 0x24e7cb, Index == shipModel("aegis") ? 0x78ff67u : 0x24e7cbu,
                1.05f, .73f, .93f, 19.f, 2.7f, 2.1f};
    default:
        return {};
    }
}

static_assert([] {
    for (std::uint32_t i = 0; i < ShipCatalog.size(); ++i)
        if (!ForHull(i).Ion) return false;
    return true;
}(), "Every ship needs an exhaust profile");
}
