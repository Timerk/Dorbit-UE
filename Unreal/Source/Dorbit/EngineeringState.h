#pragma once

#include "LaserBay.h"

namespace DorbitFlight::Engineering
{
// 1-based models match the trade catalogue. Zero grade is factory stock.
// Grades 1..10 are Power / Capacity / Cruise, 11..20 Hunter / Recovery / Sprint.
// The model fixes the pair, so an engine can never acquire a weapon bonus.
constexpr unsigned Models = unsigned(LaserCatalog.size() + GeneratorCatalog.size());
constexpr unsigned MaxLevel = 10, Grades = 2 * MaxLevel;
constexpr unsigned Storage = 12, Slots = 15;
constexpr unsigned level(unsigned grade) { return grade > MaxLevel ? grade - MaxLevel : grade; }
constexpr bool laser(unsigned model) { return model <= LaserCatalog.size(); }
constexpr unsigned generator(unsigned model) { return model - unsigned(LaserCatalog.size()) - 1; }
constexpr unsigned modelId(bool weapon, unsigned item)
{
    return weapon ? item : unsigned(LaserCatalog.size()) + 1 + item;
}
constexpr const char* path(unsigned model, bool alternate)
{
    if (laser(model)) return alternate ? "Hunter" : "Power";
    if (generator(model) < Generators::VectorI) return alternate ? "Recovery" : "Capacity";
    return alternate ? "Sprint" : "Cruise";
}
constexpr const char* name(unsigned model)
{
    return laser(model) ? LaserCatalog[model - 1].name : GeneratorCatalog[generator(model)].name;
}

struct Fitting
{
    std::array<std::uint8_t, Slots> lasers{}, generators{};
};

// Key by hull model even while active. Identical stored copies are fungible,
// and are already included in the original total ownership fields.
struct State
{
    std::array<Fitting, Storage> fitted{};
    std::array<std::array<std::uint32_t, Grades>, Models> stored{};

    std::uint32_t count(unsigned model, unsigned grade, std::uint32_t total) const
    {
        const auto& row = stored[model - 1];
        if (grade) return row[grade - 1];
        for (auto quantity : row)
        {
            if (quantity > total) return 0;
            total -= quantity;
        }
        return total;
    }

    // Ordinary fitting commands prefer the highest level, first path on ties.
    unsigned best(unsigned model) const
    {
        for (unsigned rank = MaxLevel; rank; --rank)
            for (auto grade : {rank, rank + MaxLevel})
                if (stored[model - 1][grade - 1]) return grade;
        return 0;
    }
};
static_assert(sizeof(State) == 1880);
}
