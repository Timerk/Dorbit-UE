#pragma once

#include "EquipmentOrder.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace DorbitFlight
{
struct GeneratorSpec
{
    const char* id;
    const char* name;
    std::uint32_t price; // Zero means unavailable for purchase.
    double shield, absorption, speed, regenBonus;
};

// equipment.gd model order, including the reward-only Ward IV and starter Ion.
inline constexpr std::array<GeneratorSpec, 14> GeneratorCatalog{{
    {"shield",   "Ward I",       8000,  1000, .4,  0, 0},
    {"sg3n-a02", "Ward II",     16000,  2000, .5,  0, 0},
    {"fs-01",    "Ward Flux",  256000,  3200, .7,  0, .0625},
    {"sg3n-a03", "Ward III",   128000,  5000, .6,  0, 0},
    {"sg3n-b00", "Ward IV",         0,  9000, .7,  0, 0},
    {"sg3n-b01", "Ward V",     250000,  9500, .7,  0, 0},
    {"sg3n-b02", "Ward VI",   1000000, 10000, .8,  0, 0},
    {"g3n-1010", "Vector I",     2000,     0,  0,  2, 0},
    {"g3n-2010", "Vector II",    4000,     0,  0,  3, 0},
    {"g3n-3210", "Vector III",   8000,     0,  0,  4, 0},
    {"g3n-3310", "Vector IV",   16000,     0,  0,  5, 0},
    {"g3n-6900", "Vector V",   100000,     0,  0,  7, 0},
    {"g3n-7900", "Vector VI",  200000,     0,  0, 10, 0},
    {"engine",   "Ion",             0,     0,  0,  8, 0}
}};

enum class GeneratorResult { Ok, Invalid, Unavailable, InsufficientCredits, NoStored, AlreadyFitted, Empty };

struct GeneratorStats
{
    double speed = 33., boost = 75.; // Empty Waymark, metres per second.
    double shield = 0., absorption = 0., regenBonus = 0.;

    std::uint32_t speedCm() const { return std::uint32_t(speed * 100. + .5); }

    // The combat simulation owns the damage delay and current charge.
    double regenPerSecond() const { return shield / 12. * (1. + regenBonus); }
};

struct Generators
{
    // Model IDs index both the catalog and owned. Slots are zero-based.
    enum Model : std::uint32_t
    {
        WardI, WardII, WardFlux, WardIII, WardIV, WardV, WardVI,
        VectorI, VectorII, VectorIII, VectorIV, VectorV, VectorVI, Ion, Empty
    };
    static_assert(Empty == GeneratorCatalog.size());
    static constexpr std::uint32_t RevisionLimit = ProfileLimit;

    // Counts include installed units. A replacement needs just one slot write.
    std::array<std::uint32_t, GeneratorCatalog.size()> owned{1,0,0,0,0,0,0,0,0,0,0,0,0,1};
    std::array<std::uint32_t, 6> slots{WardI, Ion, Empty, Empty, Empty, Empty};

    bool valid(std::uint32_t revision, bool allowTrades = false) const
    {
        if (revision > RevisionLimit || (!allowTrades && (!owned[WardI] || owned[Ion] != 1))) return false;
        std::uint64_t required = 0;
        for (std::size_t i = 0; i < owned.size(); ++i)
            required += Equipment::minimumOrders(owned[i], i == WardI || i == Ion, GeneratorCatalog[i].price);
        auto remaining = owned;
        constexpr Generators starter{};
        for (std::size_t i = 0; i < slots.size(); ++i)
        {
            const auto model = slots[i];
            if (model != starter.slots[i]) ++required;
            if (model == Empty) continue;
            if (model >= owned.size() || !remaining[model]) return false;
            --remaining[model];
        }
        // Swapping the two unique starters requires storing one first.
        if (slots[0] == Ion && slots[1] == WardI && owned[WardI] == 1) ++required;
        return required <= revision;
    }

    std::uint32_t stored(std::size_t model) const
    {
        if (model >= owned.size()) return 0;
        auto count = owned[model];
        for (auto installed : slots)
            if (installed == model && count) --count;
        return count;
    }

    // The caller checks valid(currentRevision) and advances it once on Ok.
    GeneratorResult buy(std::size_t model, std::uint32_t& credits, bool allowTrades = false, std::uint32_t quantity = 1)
    {
        using R = GeneratorResult;
        if (model >= owned.size() || !valid(RevisionLimit - 1, allowTrades)) return R::Invalid;
        const auto price = GeneratorCatalog[model].price;
        if (!price) return R::Unavailable;
        const auto bill = Equipment::quote(price, quantity, credits);
        if (!bill.total || quantity > Equipment::capacity(model == WardI) - owned[model]) return R::Invalid;
        if (!bill.affordable()) return R::InsufficientCredits;
        credits = bill.remaining;
        owned[model] += quantity;
        return R::Ok;
    }

    GeneratorResult fit(std::size_t model, std::size_t slot)
    {
        using R = GeneratorResult;
        if (model >= owned.size() || slot >= slots.size() || !valid(RevisionLimit - 1)) return R::Invalid;
        if (slots[slot] == model) return R::AlreadyFitted;
        if (!stored(model)) return R::NoStored;
        slots[slot] = static_cast<std::uint32_t>(model);
        return R::Ok;
    }

    GeneratorResult store(std::size_t slot)
    {
        using R = GeneratorResult;
        if (slot >= slots.size() || !valid(RevisionLimit - 1)) return R::Invalid;
        if (slots[slot] == Empty) return R::Empty;
        slots[slot] = Empty;
        return R::Ok;
    }

    // Pass Research::bonus(Capacitors) and bonus(Harmonics) in whole percent.
    template<std::size_t N>
    static GeneratorStats stats(const std::array<std::uint32_t, N>& fitting, double speed,
        std::uint32_t capacitors, std::uint32_t harmonics, const std::array<std::uint8_t, N>& grades = {})
    {
        GeneratorStats result{speed, speed + 42.};
        for (std::size_t i = 0; i < N; ++i)
        {
            const auto model = fitting[i];
            if (model == Empty) continue;
            if (model >= GeneratorCatalog.size()) return {};
            const auto& spec = GeneratorCatalog[model];
            const auto grade = grades[i];
            const auto primary = grade <= 10 ? grade : 0;
            const auto alternate = grade > 10 ? grade - 10 : 0;
            const auto cruise = spec.speed * (1. + .01 * primary);
            const auto capacity = spec.shield * (1. + .004 * primary);
            result.speed += cruise;
            result.boost += cruise + spec.speed * .02 * alternate;
            result.shield += capacity;
            result.absorption += capacity * spec.absorption;
            result.regenBonus += spec.regenBonus + (spec.shield ? .004 * alternate : 0.);
        }
        if (result.shield > 0.)
        {
            result.absorption = result.absorption / result.shield + harmonics / 100.;
            if (result.absorption > 1.) result.absorption = 1.;
            result.shield *= 1. + capacitors / 100.;
        }
        return result;
    }
    GeneratorStats stats(std::uint32_t capacitors = 0, std::uint32_t harmonics = 0) const
    {
        return stats(slots, GeneratorStats{}.speed, capacitors, harmonics);
    }
};
static_assert(sizeof(Generators) == 80 && std::is_trivially_copyable<Generators>::value);
}
