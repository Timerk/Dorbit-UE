#pragma once

#include "Shipyard.h"

namespace DorbitFlight
{
// Trade commands reuse the station request counter. Transaction is the
// reviewed offer version. Invitation payloads carry just a public pilot ID.
enum class TradeAction : std::uint32_t { List = 600, Invite, Join, Offer, Confirm, Cancel };
inline bool tradeAction(std::uint32_t value)
{
    return value >= std::uint32_t(TradeAction::List) && value <= std::uint32_t(TradeAction::Cancel);
}

enum class TradeResult : std::uint32_t
{
    Ok, Completed, Cancelled, Disconnected, Expired, LostShip, Changed, Invalid,
    Busy, Stale, Waiting, Empty, NotStored, Unaffordable, Limit, Inactive
};

using TradeToken = std::array<std::uint32_t, 4>;
constexpr std::uint32_t TradeSeconds = 120;
constexpr unsigned TradeGenerators = unsigned(LaserCatalog.size());
constexpr unsigned TradeRacks = TradeGenerators + unsigned(GeneratorCatalog.size());
constexpr unsigned TradeExtras = TradeRacks + 2;
constexpr unsigned TradeUtilities = TradeExtras + 3;
constexpr unsigned TradeModels = TradeUtilities + unsigned(Utilities::Catalog.size());

// Keep IDs 1..28 for plain stock. Each engineered ID names one model and
// grade, never an index into a mutable inventory or a private item ID.
constexpr unsigned FirstUpgrade = 32;
constexpr unsigned EndUpgrade = FirstUpgrade + Engineering::Models * Engineering::Grades;
// Plain controller IDs keep their purchase defaults. The seven other
// configurations follow the engineering range and use the same ninth bit.
constexpr unsigned EndTrade = EndUpgrade + Utilities::NoCopy - Utilities::Defaults;
static_assert(EndTrade <= 512);
constexpr unsigned tradeController(unsigned code)
{
    if (code >= EndUpgrade && code < EndTrade) return Utilities::Defaults + code - EndUpgrade;
    for (unsigned i = 0; i < Utilities::Defaults; ++i)
        if (code == TradeExtras + 1 + Utilities::Controllers[i].extra) return i;
    return Utilities::NoCopy;
}
constexpr unsigned tradeModel(unsigned code)
{
    if (code >= EndUpgrade && code < EndTrade) return TradeExtras + 1 + Utilities::Controllers[tradeController(code)].extra;
    return code < FirstUpgrade ? code : 1 + (code - FirstUpgrade) / Engineering::Grades;
}
constexpr unsigned tradeGrade(unsigned code)
{
    return code < FirstUpgrade || code >= EndUpgrade ? 0 : 1 + (code - FirstUpgrade) % Engineering::Grades;
}
constexpr bool tradeItem(unsigned code)
{
    return code <= TradeModels || (code >= FirstUpgrade && code < EndTrade);
}

// Sorted one-based model IDs, then zero padding. Repeated models require
// distinct stored units. No ship slot, credential or purchase ID goes over the wire.
struct TradeOffer
{
    std::uint32_t credits = 0;
    std::array<std::uint16_t, 12> items{};

    bool operator==(const TradeOffer& b) const { return credits == b.credits && items == b.items; }
    bool empty() const { return !credits && !items.front(); }
    unsigned size() const { return unsigned(items.size() - std::count(items.begin(), items.end(), 0)); }
    unsigned count(unsigned model) const { return unsigned(std::count(items.begin(), items.end(), model)); }

    bool valid() const
    {
        if (credits > ProfileLimit) return false;
        for (unsigned i = 0; i < items.size(); ++i)
            if (!tradeItem(items[i]) || (items[i] && i && (!items[i-1] || items[i] < items[i-1]))) return false;
        return true;
    }

    // Retain the 128-byte input, including all 128 bits of the invitation.
    // Offer batches is one plus the mask of ninth item bits (plain offers = 1).
    unsigned batches() const
    {
        unsigned mask = 0;
        for (unsigned i = 0; i < items.size(); ++i) mask |= (items[i] >> 8) << i;
        return mask + 1;
    }

    Cargo encode(const TradeToken& token) const
    {
        Cargo data{token[0], token[1], token[2], token[3], credits};
        for (unsigned i = 0; i < items.size(); ++i)
            data[5 + i / 4] |= std::uint32_t(items[i] & 255) << (8 * (i % 4));
        return data;
    }

    static TradeOffer decode(const Cargo& data, unsigned batches = 1)
    {
        TradeOffer offer{data[4]};
        for (unsigned i = 0; i < offer.items.size(); ++i)
            offer.items[i] = std::uint16_t(std::uint8_t(data[5 + i / 4] >> (8 * (i % 4))) |
                (((batches - 1) >> i & 1u) << 8));
        return offer;
    }
};

inline std::uint32_t tradeStock(const ShipStock& stock, unsigned model)
{
    if (!model || model > TradeModels) return 0;
    if (model <= TradeGenerators) return stock.lasers[model - 1];
    if (model <= TradeRacks) return stock.generators[model - TradeGenerators - 1];
    if (model <= TradeExtras) return stock.racks[model - TradeRacks - 1];
    return stock.extras[model - TradeExtras - 1];
}

inline std::uint32_t tradeAvailable(const ShipStock& stock, const Engineering::State& grades, unsigned code)
{
    if (!code || !tradeItem(code)) return 0;
    const auto controller = tradeController(code);
    if (controller != Utilities::NoCopy) return stock.controllers[controller];
    const auto model = tradeModel(code);
    const auto total = tradeStock(stock, model);
    return model <= Engineering::Models ? grades.count(model, tradeGrade(code), total) : total;
}

struct TradeView
{
    TradeToken token{};
    std::uint32_t version = 0, partner = 0, invitation = 0, joined = 0;
    std::uint32_t confirmed = 0, otherConfirmed = 0, seconds = 0;
    TradeResult result = TradeResult::Ok;
    TradeOffer own{}, other{};
    std::array<std::uint32_t, 10> candidates{};

    bool valid(std::uint32_t owner) const
    {
        if (!own.valid() || !other.valid() || result > TradeResult::Inactive ||
            joined > 1 || confirmed > 1 || otherConfirmed > 1 || seconds > TradeSeconds) return false;
        for (auto it = candidates.begin(); it != candidates.end(); ++it)
        {
            if (!*it) continue;
            if (partner || *it == owner || (it != candidates.begin() && !*(it - 1)) ||
                std::find(candidates.begin(), it, *it) != it) return false;
        }
        if (!partner) return token == TradeToken{} && !version && !invitation && !joined && !seconds &&
            !confirmed && !otherConfirmed && own.empty() && other.empty();
        return partner != owner && token != TradeToken{} && seconds &&
            (joined ? version != 0 : !version && !confirmed && !otherConfirmed && own.empty() && other.empty());
    }
};
static_assert(sizeof(TradeView) == 144);
}
