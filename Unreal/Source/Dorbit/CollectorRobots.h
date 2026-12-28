#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace DorbitFlight
{
enum class RobotKind { Credit, Advanced };

// Foundry::buyRobots(module, RobotKind, amount, wallet, utc) returns FoundryResult.
// Foundry::robots[module - CinderCollector] stores each collector's queue and
// active slots oldest first. Bit i of advancedMask tags started[i]. Unused
// slots are zero. Derive expiry in 64 bits, even at the end of the UTC range.
struct CollectorRobots
{
    static constexpr unsigned Slots = 12, Lifetime = 172800;
    static constexpr unsigned OrderLimit = 1000000, QueueLimit = 2000000000;
    static constexpr unsigned CreditPrice = 250, AdvancedPrice = 5000;
    static constexpr unsigned CreditBonus = 1, AdvancedBonus = 4;

    std::uint32_t credit = 0, advanced = 0;
    std::array<std::uint32_t, Slots> started{};
    std::uint16_t count = 0, advancedMask = 0;

    std::uint64_t expires(unsigned i) const { return std::uint64_t(started[i]) + Lifetime; }

    unsigned bonusPercent() const
    {
        unsigned bonus = count * CreditBonus;
        for (auto mask = advancedMask; mask; mask &= mask - 1) bonus += AdvancedBonus - CreditBonus;
        return bonus;
    }

    bool valid(std::uint32_t utc, bool built) const
    {
        if (count > Slots || (count && !built) || (advancedMask >> count)) return false;
        if (credit > QueueLimit || advanced > QueueLimit || (count < Slots && (credit || advanced)))
            return false;
        for (unsigned i = 0; i < count; ++i)
            if (started[i] > utc || expires(i) <= utc || (i && started[i] < started[i - 1]))
                return false;
        for (unsigned i = count; i < Slots; ++i)
            if (started[i]) return false;
        return true;
    }

    void refill(std::uint32_t utc)
    {
        std::uint16_t expired = 0;
        while (expired < count && expires(expired) <= utc) ++expired;
        if (expired)
        {
            std::move(started.begin() + expired, started.begin() + count, started.begin());
            count -= expired;
            advancedMask >>= expired;
            std::fill(started.begin() + count, started.end(), 0u);
        }
        while (count < Slots && (advanced || credit))
        {
            if (advanced)
            {
                --advanced;
                advancedMask |= 1u << count;
            }
            else --credit;
            started[count++] = utc;
        }
    }
};
}
