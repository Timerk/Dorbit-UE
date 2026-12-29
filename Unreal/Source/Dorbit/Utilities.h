#pragma once

#include <array>
#include <cstdint>

namespace DorbitFlight::Utilities
{
// Four new models in purchase, save and trade order. Repair gear retains
// its original ownership and fitting fields, but shares the same slots.
struct Spec { const char* name; std::uint32_t price; };
inline constexpr std::array<Spec, 4> Catalog{{
    {"Stowaway", 1000000}, {"Junction", 600000},
    {"Quartermaster", 1500000}, {"Regulator", 1500000}
}};
enum Family : unsigned { Hold = 1, Junction = 2, Ammo = 4, Boost = 8, Robot = 16, Watchdog = 32 };

constexpr unsigned count(unsigned bits)
{
    unsigned n = 0;
    for (; bits; bits &= bits - 1) ++n;
    return n;
}

struct Fitting
{
    std::uint8_t fitted = 0, expanded = 0, enabled = 0, pulse = 0;

    unsigned occupied(unsigned robot, unsigned controller) const
    {
        return fitted | (robot ? Robot : 0u) | (controller ? Watchdog : 0u);
    }
    unsigned capacity(unsigned base) const { return base + ((fitted & Junction) ? 2 : 0); }

    bool valid(unsigned base, unsigned robot, unsigned controller) const
    {
        const auto all = occupied(robot, controller);
        return fitted < 16 && !(expanded & ~all) && !(expanded & Junction) &&
            count(expanded) <= capacity(base) - base && count(all & ~expanded) <= base &&
            !(enabled & ~(fitted & (Ammo | Boost))) && pulse < 3 && (!pulse || (fitted & Ammo));
    }

    // Fill base slots first. Keep expanded slots distinct even if a base
    // slot is emptied later, so Junction removal returns exactly its contents.
    bool install(unsigned bit, unsigned base, unsigned robot, unsigned controller)
    {
        const auto all = occupied(robot, controller);
        if (all & bit || count(all) >= capacity(base)) return false;
        if (count(all & ~expanded) == base) expanded |= std::uint8_t(bit);
        if (bit < Robot) fitted |= std::uint8_t(bit);
        return true;
    }

    void remove(unsigned bits)
    {
        fitted &= ~bits;
        expanded &= ~bits;
        enabled &= ~bits;
        if (bits & Ammo) pulse = 0;
    }
};

// Purchase defaults come first. Only the remaining seven stored counts
// need disk space. Active and parked copies keep their settings on the hull.
struct Configuration
{
    unsigned extra, bit, enabled, pulse;
    const char* name;
};
inline constexpr std::array<Configuration, 10> Controllers{{
    {2, Watchdog, 1, 0, "Watchdog ON"},
    {5, Ammo, 0, 0, "Quartermaster I OFF"},
    {6, Boost, 0, 0, "Regulator OFF"},
    {2, Watchdog, 0, 0, "Watchdog OFF"},
    {5, Ammo, 1, 0, "Quartermaster I ON"},
    {5, Ammo, 0, 1, "Quartermaster II OFF"},
    {5, Ammo, 1, 1, "Quartermaster II ON"},
    {5, Ammo, 0, 2, "Quartermaster III OFF"},
    {5, Ammo, 1, 2, "Quartermaster III ON"},
    {6, Boost, 1, 0, "Regulator ON"}
}};
constexpr unsigned Defaults = 3, NoCopy = unsigned(Controllers.size());
using StoredControllers = std::array<std::uint32_t, NoCopy - Defaults>;

inline void store(StoredControllers& counts, unsigned extra, unsigned enabled, unsigned pulse = 0)
{
    for (unsigned i = Defaults; i < NoCopy; ++i)
    {
        const auto& c = Controllers[i];
        if (extra == c.extra && enabled == c.enabled && pulse == c.pulse) ++counts[i - Defaults];
    }
}

struct State
{
    std::array<std::uint32_t, Catalog.size()> owned{};
    std::array<Fitting, 12> hulls{};
};
static_assert(sizeof(State) == 64);
}
