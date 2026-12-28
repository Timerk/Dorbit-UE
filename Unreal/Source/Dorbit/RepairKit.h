#pragma once

#include <array>
#include <cstdint>
#include <type_traits>

namespace DorbitFlight
{
// Each hull accepts at most one robot and one controller, subject to its slot count.
// A fitted unit is one of the purchased units. Moving it never consumes stock.
struct RepairKit
{
    static constexpr std::array<std::uint32_t, 3> Price{10000, 64000, 1000000};
    std::array<std::uint32_t, 3> owned{};
    std::uint32_t model = 0, controller = 0, enabled = 1;

    bool valid(std::uint32_t revision) const
    {
        const auto count = std::uint64_t(owned[0]) + owned[1] + owned[2];
        return model <= 2 && controller <= 1 && enabled <= 1 &&
            (!model || owned[model - 1]) && (!controller || owned[2]) &&
            count + (model != 0) + controller <= revision;
    }
    bool automatic() const { return controller && enabled; }
    double seconds(std::uint32_t bonus) const
    {
        return (model == 1 ? 165. : model == 2 ? 120. : 0.) / (1. + .01 * bonus);
    }
};
static_assert(sizeof(RepairKit) == 24 && std::is_trivially_copyable<RepairKit>::value);
}
