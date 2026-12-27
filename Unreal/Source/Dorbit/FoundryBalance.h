#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace DorbitFlight
{
// Dorbit 8f50b76e, Skylab balance v1. Module IDs are also power priority.
// The first five resources match Cargo. Chalksalt is physical catalyst only.
inline constexpr std::array<const char*, 12> FoundryModuleNames{
    "Basic", "Solar", "Storage", "Transport",
    "Cinderite Collector", "Frostspar Collector", "Limespar Collector",
    "Emberglass Refinery", "Jadesteel Refinery", "Sunsteel Refinery",
    "Catalyst", "Violetite Refinery"
};
inline constexpr std::array<const char*, 8> FoundryResourceNames{
    "Cinderite", "Frostspar", "Limespar", "Emberglass", "Jadesteel",
    "Chalksalt", "Sunsteel", "Violetite"
};
using FoundryStock = std::array<std::uint32_t, FoundryResourceNames.size()>;

struct FoundryCost
{
    // Every build takes the same amount of each of the three raw ores.
    // Instant construction adds the same credit price again.
    std::uint32_t credits, ore, seconds;
};

namespace FoundryBalance
{
enum Module : std::size_t
{
    Basic, Solar, Storage, Transport, CinderCollector, FrostCollector, LimeCollector,
    EmberRefinery, JadeRefinery, SunRefinery, Catalyst, VioletRefinery
};
enum Resource : std::size_t
{
    Cinderite, Frostspar, Limespar, Emberglass, Jadesteel, Chalksalt, Sunsteel, Violetite
};

struct Row
{
    FoundryCost cost;
    std::uint32_t basicPower, solarCapacity, storagePower, plantPower, alloyPerHour, rawCapacity;
};

// Indexed by completed level for service, by target level for construction.
inline constexpr Row Levels[] = {
    {},
    {{   250,   20,    60},  12,  160,  10,   8,   60,   10000},
    {{   500,   40,   120},  18,  220,  16,  14,   80,   20000},
    {{   900,   70,   180},  26,  300,  23,  22,  110,   40000},
    {{  1500,  110,   300},  35,  390,  31,  31,  150,   80000},
    {{  2400,  160,   480},  45,  490,  40,  41,  200,  150000},
    {{  3600,  230,   720},  56,  610,  51,  52,  260,  300000},
    {{  5200,  320,  1080},  68,  740,  64,  64,  340,  600000},
    {{  7200,  430,  1500},  81,  870,  79,  78,  440, 1200000},
    {{  9800,  570,  2100},  96, 1060,  96,  94,  560, 1800000},
    {{ 13000,  740,  2700}, 112, 1290, 115, 112,  700, 2400000},
    {{ 17000,  950,  3600}, 130, 1560, 136, 132,  860, 3000000},
    {{ 22000, 1200,  4500}, 150, 1880, 159, 154, 1040, 3600000},
    {{ 28000, 1500,  5400}, 172, 2250, 184, 178, 1240, 4200000},
    {{ 35000, 1850,  6600}, 196, 2670, 211, 204, 1460, 4800000},
    {{ 43000, 2250,  7800}, 222, 3150, 240, 232, 1700, 5400000},
    {{ 52000, 2700,  9000}, 250, 3700, 271, 262, 1960, 6000000},
    {{ 62000, 3200, 10800}, 280, 4320, 304, 294, 2240, 6600000},
    {{ 74000, 3800, 12600}, 312, 5020, 339, 328, 2540, 7200000},
    {{ 87000, 4500, 14400}, 346, 5810, 376, 364, 2860, 7800000},
    {{102000, 5300, 18000}, 382, 6700, 415, 402, 3200, 8400000}
};
inline constexpr unsigned MaxLevel = sizeof(Levels) / sizeof(Row) - 1;

inline constexpr std::uint32_t demand(std::size_t id, unsigned level)
{
    if (!level || level > MaxLevel || id >= FoundryModuleNames.size()) return 0;
    const auto& row = Levels[level];
    switch (id)
    {
    case Basic: return row.basicPower;
    case Solar: return 0;
    case Storage: return row.storagePower;
    case Transport: return 16;
    case Catalyst: return level == 5 ? 40 : row.plantPower;
    default: return row.plantPower;
    }
}

// Exact v1 ratios, in tenths of a unit per hour. One second adds this
// many ticks to the accumulator, including for the 0.6/hour refinery.
inline constexpr std::uint32_t Unit = 36000;
inline constexpr std::uint32_t rate(std::size_t id, unsigned level)
{
    if (level > MaxLevel || id < CinderCollector || id > VioletRefinery) return 0;
    const auto alloy = Levels[level].alloyPerHour;
    if (id <= LimeCollector) return alloy * 300;
    if (id <= JadeRefinery) return alloy * 10;
    return id == VioletRefinery ? alloy / 10 : alloy;
}
}
}
