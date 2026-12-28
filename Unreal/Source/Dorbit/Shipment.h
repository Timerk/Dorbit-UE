#pragma once

#include "FoundryRules.h"
#include "Cargo.h"

namespace DorbitFlight
{
// A single Waymark owns this hold. Keep the manifest separate until the
// shipment and the delivered cargo can be saved together.
struct Shipment
{
    static constexpr std::uint32_t Fee = 125000;
    Cargo manifest{};
    std::uint32_t sequence = 0, departure = 0, arrival = 0;

    static std::uint32_t duration(std::uint32_t units)
    {
        return units < 30 ? 60 : units * 2;
    }
    // Delivery is the only way an accepted order leaves transit. The
    // next snapshot may already show a different order, or a cargo sale.
    std::uint32_t deliveredUnits(const Shipment& next) const
    {
        return sequence && sequence != next.sequence ? std::uint32_t(cargoUnits(manifest)) : 0u;
    }
    bool valid(std::uint32_t revision, std::uint32_t capacity, std::uint32_t utc) const
    {
        const auto units = cargoUnits(manifest);
        if (!sequence) return !units && !arrival && !departure;
        return sequence <= revision && units && units <= capacity && departure && departure <= utc &&
            arrival > utc && arrival - departure == duration(std::uint32_t(units));
    }
    void deliver(Cargo& cargo)
    {
        for (std::size_t i = 0; i < cargo.size(); ++i) cargo[i] += manifest[i];
        *this = {};
    }
};
static_assert(sizeof(Shipment) == 44 && std::is_trivially_copyable<Shipment>::value);
}
