#pragma once

#include "Cargo.h"
#include "FoundryBalance.h"
#include <algorithm>

namespace DorbitFlight
{
// resource_boosts.gd and station_actions.gd at 8f50b76e. The station accepts
// four digits. Even 9,999 Sunsteel costs at most 1,999,800 of each raw ore.
constexpr std::uint32_t MaxRefineOrder = 9999;

inline Cargo shipRecipe(std::size_t output)
{
    using namespace FoundryBalance;
    switch (output)
    {
    case Emberglass: return {20, 10};
    case Jadesteel: return {0, 10, 20};
    case Sunsteel: return {0, 0, 0, 10, 10};
    default: return {};
    }
}

struct RefiningPlan
{
    Cargo consumed{}, intermediates{};
    bool possible = false;

    RefiningPlan(const Cargo& hold, std::size_t output, std::uint32_t amount)
    {
        if (!amount || amount > MaxRefineOrder || shipRecipe(output) == Cargo{}) return;
        expand(hold, output, amount);
        for (std::size_t i = 0; i < hold.size(); ++i)
            if (consumed[i] > hold[i]) return;
        possible = true;
    }

private:
    // Reserve held alloys first. Both branches add to the same Frostspar
    // bill, checked once before anything can be removed from the hold.
    void expand(const Cargo& hold, std::size_t output, std::uint32_t amount)
    {
        const auto recipe = shipRecipe(output);
        for (std::size_t i = 0; i < recipe.size(); ++i)
        {
            if (!recipe[i]) continue;
            const auto need = amount * recipe[i];
            if (shipRecipe(i) == Cargo{})
            {
                consumed[i] += need;
                continue;
            }
            const auto held = (std::min)(need, hold[i] - consumed[i]);
            consumed[i] += held;
            if (need > held)
            {
                intermediates[i] += need - held;
                expand(hold, i, need - held);
            }
        }
    }
};

inline std::uint32_t maximumRefinable(const Cargo& hold, std::size_t output)
{
    std::uint32_t low = 0, high = std::uint32_t((std::min<std::uint64_t>)(MaxRefineOrder, cargoUnits(hold)));
    while (low < high)
    {
        const auto mid = (low + high + 1) / 2;
        if (RefiningPlan(hold, output, mid).possible) low = mid;
        else high = mid - 1;
    }
    return low;
}
}
