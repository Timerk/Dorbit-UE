#pragma once

#include "Cargo.h"

namespace DorbitFlight::Equipment
{
constexpr std::uint32_t MaxQuantity = 999;

constexpr bool validQuantity(std::uint32_t quantity)
{
    return quantity && quantity <= MaxQuantity;
}

// Keyboard steps and the repeating right stick both adjust a single order.
// The minimum stays at one so an unaffordable selection can show its shortfall.
constexpr std::uint32_t select(std::uint32_t quantity, int delta, std::uint32_t price,
    std::uint32_t credits, bool reset, bool maximum)
{
    if (!price || reset) return 1;
    const auto value = maximum ? std::int64_t(credits / price) : std::int64_t(quantity) + delta;
    return value < 1 ? 1u : value > MaxQuantity ? MaxQuantity : std::uint32_t(value);
}

struct Quote
{
    std::uint32_t total = 0, remaining = 0, shortfall = 0;
    bool affordable() const { return total && !shortfall; }
};

// A zero total cannot be ordered. The HUD and authority use the same
// calculation, including the exact balance for a fully funded order.
constexpr Quote quote(std::uint32_t price, std::uint32_t quantity, std::uint32_t credits)
{
    const auto cost = std::uint64_t(price) * quantity;
    if (!price || !validQuantity(quantity) || cost > ProfileLimit) return {};
    const auto total = std::uint32_t(cost);
    return credits >= total ? Quote{total, credits - total, 0} : Quote{total, credits, total - credits};
}

// Preserve the previous ownership ceiling, including the free starters.
// A non-sale model can only arrive one at a time by reward or transfer.
constexpr std::uint32_t capacity(bool starter) { return ProfileLimit + std::uint32_t(starter); }

constexpr std::uint64_t minimumOrders(std::uint32_t owned, bool starter, std::uint32_t price)
{
    if (owned > capacity(starter)) return std::uint64_t(ProfileLimit) + 1;
    if (starter && !owned) return 1; // Traded away after removal.
    const std::uint64_t acquired = owned - std::uint32_t(starter);
    return price ? (acquired + MaxQuantity - 1) / MaxQuantity : acquired;
}
}
