#pragma once

#include "CollectorRobots.h"
#include "FoundryBalance.h"
#include <algorithm>
#include <type_traits>

namespace DorbitFlight
{
enum class FoundryAction { Upgrade, Instant, Rush, Cancel, Enable, Disable };
enum class FoundryResult
{
    Ok, Invalid, CatchingUp, Fixed, Busy, MaxLevel, NeedBasic, NeedOre, NeedCredits, NoJob, Unbuilt, QueueFull
};

struct FoundryPower
{
    std::uint32_t capacity = 0, demand = 0, used = 0;
    std::array<bool, FoundryModuleNames.size()> admitted{};
    std::array<std::uint32_t, FoundryModuleNames.size()> missing{};
};

// Single-writer authority state. All-zero is the only unstarted representation.
// UTC is unsigned Unix seconds through 2106-02-07. Job target and start are
// implicit in completed level + 1 and finish minus the v1 construction duration.
struct Foundry
{
    using Modules = std::array<std::uint32_t, FoundryModuleNames.size()>;
    using Flags = std::array<std::uint8_t, FoundryModuleNames.size()>;
    // Optional observation of the last UTC minute settled by advance().
    // Keep this out of both the persisted and replicated state.
    struct Minute
    {
        FoundryStock made{}, limits{};
        Modules rates{};
        std::uint32_t virtualUsed = 0;
    };
    std::uint32_t lastUtc = 0;
    FoundryStock stock{};
    Modules finish{}, carry{};
    Flags level{}, enabled{};
    std::uint32_t fairTurn = 0;
    std::array<CollectorRobots, 3> robots{};

    bool started() const { return level[FoundryBalance::Basic] != 0; }

    FoundryStock capacities() const
    {
        using namespace FoundryBalance;
        const auto n = level[Storage] <= MaxLevel ? Levels[level[Storage]].rawCapacity : 0u;
        return {n, n, n, n / 20, n / 20, n / 100, n / 100, n / 400};
    }

    FoundryCost cost(std::size_t id) const
    {
        using namespace FoundryBalance;
        if (id >= level.size() || id == Transport || level[id] >= MaxLevel) return {};
        return Levels[level[id] + 1].cost;
    }

    std::uint32_t rushCost(std::size_t id) const
    {
        const auto price = cost(id);
        if (!price.seconds || finish[id] <= lastUtc) return 0;
        const auto remaining = finish[id] - lastUtc;
        return std::uint32_t((std::uint64_t(price.credits) * remaining + price.seconds - 1) / price.seconds);
    }

    bool valid() const
    {
        using namespace FoundryBalance;
        for (std::size_t i = 0; i < robots.size(); ++i)
            if (!robots[i].valid(lastUtc, level[CinderCollector + i] != 0)) return false;
        if (!started())
            return !lastUtc && !fairTurn && stock == FoundryStock{} && level == Flags{} &&
                enabled == Flags{} && finish == Modules{} && carry == Modules{};
        if (!enabled[Basic] || level[Basic] > MaxLevel || level[Transport] != 1 || fairTurn > 1)
            return false;
        const auto caps = capacities();
        for (std::size_t i = 0; i < stock.size(); ++i)
            if (stock[i] > caps[i]) return false;
        for (std::size_t i = 0; i < level.size(); ++i)
        {
            if (enabled[i] > 1 || level[i] > level[Basic]) return false;
            if (finish[i])
            {
                const auto duration = cost(i).seconds;
                if (!duration || finish[i] < duration || finish[i] <= lastUtc ||
                    finish[i] - lastUtc > duration || (i != Basic && level[i] >= level[Basic]))
                    return false;
            }
            if (!carry[i]) continue;
            auto nominal = rate(i, level[i]);
            if (!nominal || !enabled[i] || finish[i]) return false;
            // A bonus may have expired after earning part of this minute.
            if (i >= CinderCollector && i <= LimeCollector)
                nominal += nominal / 100 * CollectorRobots::AdvancedBonus * CollectorRobots::Slots;
            const auto limit = (i == Catalyst ? 2u : 1u) * Unit + nominal * (lastUtc % 60);
            if (carry[i] >= limit) return false;
        }
        return true;
    }

    FoundryPower power() const
    {
        using namespace FoundryBalance;
        FoundryPower result;
        if (enabled[Solar] && level[Solar] <= MaxLevel)
            result.capacity = Levels[level[Solar]].solarCapacity;
        for (std::size_t i = 0; i < level.size(); ++i)
        {
            if (!enabled[i]) continue;
            const auto draw = demand(i, level[i]);
            result.demand += draw;
            const auto left = result.capacity - result.used;
            if (draw > left) result.missing[i] = draw - left;
            else
            {
                result.admitted[i] = true;
                result.used += draw;
            }
        }
        return result;
    }

    Modules rates() const
    {
        const auto grid = power();
        Modules result{};
        for (std::size_t i = 0; i < level.size(); ++i)
            if (grid.admitted[i] && !finish[i]) result[i] = FoundryBalance::rate(i, level[i]);
        for (std::size_t i = 0; i < robots.size(); ++i)
        {
            auto& gross = result[FoundryBalance::CinderCollector + i];
            // V1 collector rates are multiples of 300 tenths/hour.
            gross += gross / 100 * robots[i].bonusPercent();
        }
        return result;
    }

    // At most budget minute/event intervals per call. Keep partial progress
    // and resume on a later tick if false and valid(). Never truncate elapsed
    // time or admit a command while behind. Repeated/backward reads are inert.
    bool advance(std::uint32_t utc, std::uint32_t budget = 4096, Minute* minute = nullptr)
    {
        if (!valid()) return false;
        if (!started())
        {
            lastUtc = utc;
            level.fill(1);
            enabled.fill(1);
            stock = {1200, 1200, 1200};
            return true;
        }
        while (lastUtc < utc)
        {
            auto stop = utc;
            for (auto end : finish)
                if (end && end < stop) stop = end;
            for (const auto& group : robots)
                if (group.count && group.expires(0) < stop) stop = std::uint32_t(group.expires(0));
            const auto gross = rates();
            const auto caps = capacities();
            while (lastUtc < stop)
            {
                if (!budget) return false;
                --budget;
                const auto span = (std::min)(60u - lastUtc % 60, stop - lastUtc);
                const auto oldStock = stock;
                const auto oldCarry = carry;
                const auto oldTurn = fairTurn;
                for (std::size_t i = 0; i < carry.size(); ++i) carry[i] += gross[i] * span;
                lastUtc += span;
                if (lastUtc % 60) break;
                settle(caps, gross, minute);
                // Identical states one whole minute apart prove a fixed point.
                // Skip only complete minutes under the same rates and caps.
                if (span == 60 && oldStock == stock && oldCarry == carry && oldTurn == fairTurn)
                    lastUtc = stop - stop % 60;
            }
            // Events exactly on a boundary take effect after settlement.
            for (std::size_t i = 0; i < finish.size(); ++i)
                if (finish[i] == lastUtc)
                {
                    ++level[i];
                    finish[i] = 0;
                }
            for (auto& group : robots) group.refill(lastUtc);
        }
        return true;
    }

    FoundryResult buyRobots(std::size_t id, RobotKind kind, std::uint32_t amount,
        std::uint32_t& wallet, std::uint32_t utc)
    {
        using namespace FoundryBalance;
        using Result = FoundryResult;
        if (id < CinderCollector || id > LimeCollector || !amount || amount > CollectorRobots::OrderLimit ||
            (kind != RobotKind::Credit && kind != RobotKind::Advanced)) return Result::Invalid;
        if (!advance(utc)) return valid() ? Result::CatchingUp : Result::Invalid;
        if (!level[id]) return Result::Unbuilt;
        auto& group = robots[id - CinderCollector];
        const bool advanced = kind == RobotKind::Advanced;
        auto& queue = advanced ? group.advanced : group.credit;
        if (queue > CollectorRobots::QueueLimit - amount) return Result::QueueFull;
        const auto price = advanced ? CollectorRobots::AdvancedPrice : CollectorRobots::CreditPrice;
        const auto total = std::uint64_t(amount) * price;
        if (wallet < total) return Result::NeedCredits;
        wallet -= std::uint32_t(total);
        queue += amount;
        group.refill(lastUtc);
        return Result::Ok;
    }

    // The caller handles request sequencing and commits wallet and state
    // together. Time advances independently of command success.
    FoundryResult command(FoundryAction action, std::size_t id, std::uint32_t& wallet, std::uint32_t utc)
    {
        using namespace FoundryBalance;
        using Action = FoundryAction;
        using Result = FoundryResult;
        if (id >= level.size()) return Result::Invalid;
        if (!advance(utc)) return valid() ? Result::CatchingUp : Result::Invalid;
        switch (action)
        {
        case Action::Enable:
        case Action::Disable:
            if (id == Basic) return Result::Fixed;
            if (!level[id]) return Result::Unbuilt;
            enabled[id] = action == Action::Enable;
            if (!enabled[id]) carry[id] = 0;
            return Result::Ok;
        case Action::Rush:
        case Action::Cancel:
            if (!finish[id]) return Result::NoJob;
            if (action == Action::Rush)
            {
                const auto fee = rushCost(id);
                if (wallet < fee) return Result::NeedCredits;
                wallet -= fee;
                ++level[id];
            }
            finish[id] = 0; // Cancellation forfeits all inputs.
            return Result::Ok;
        case Action::Instant:
        case Action::Upgrade:
            break;
        default:
            return Result::Invalid;
        }
        if (id == Transport) return Result::Fixed;
        if (finish[id]) return Result::Busy;
        if (level[id] >= MaxLevel) return Result::MaxLevel;
        if (id != Basic && level[id] >= level[Basic]) return Result::NeedBasic;
        const auto price = cost(id);
        const bool instant = action == Action::Instant;
        if (!instant && lastUtc > UINT32_MAX - price.seconds) return Result::Invalid;
        for (std::size_t i = 0; i < 3; ++i)
            if (stock[i] < price.ore) return Result::NeedOre;
        const auto credits = price.credits * (instant ? 2u : 1u);
        if (wallet < credits) return Result::NeedCredits;
        wallet -= credits;
        for (std::size_t i = 0; i < 3; ++i) stock[i] -= price.ore;
        carry[id] = 0;
        if (instant) ++level[id];
        else finish[id] = lastUtc + price.seconds;
        return Result::Ok;
    }

private:
    // Largest remainder for two claims. At most 54 units per claim, so all
    // products fit in 32 bits. Only exact half-unit ties consume a turn.
    void share(std::uint32_t& first, std::uint32_t& second, std::uint32_t available)
    {
        const auto total = first + second;
        if (total <= available) return;
        const auto scaled = available * first;
        first = scaled / total;
        const auto twice = 2 * (scaled % total);
        if (twice > total || (twice == total && !fairTurn)) ++first;
        if (twice == total) fairTurn ^= 1;
        second = available - first;
    }

    void settle(const FoundryStock& caps, const Modules& gross, Minute* minute)
    {
        using namespace FoundryBalance;
        Modules wants{};
        for (std::size_t i = 0; i < carry.size(); ++i)
        {
            wants[i] = carry[i] / Unit;
            carry[i] %= Unit;
        }
        const auto space = [&](std::size_t ore) { return caps[ore] - stock[ore]; };
        for (std::size_t i = 0; i < 3; ++i)
        {
            const auto collected = (std::min)(space(i), wants[CinderCollector + i]);
            stock[i] += collected;
            if (minute) minute->made[i] = collected;
        }

        // Test both plants for blockage before either can drain shared ore.
        const auto emberLimit = (std::min)(space(Emberglass), stock[Cinderite] / 20);
        const auto jadeLimit = (std::min)(space(Jadesteel), stock[Limespar] / 20);
        const auto available = stock[Frostspar] / 10;
        if (!emberLimit || !available) carry[EmberRefinery] = 0;
        if (!jadeLimit || !available) carry[JadeRefinery] = 0;
        auto ember = (std::min)(emberLimit, wants[EmberRefinery]);
        auto jade = (std::min)(jadeLimit, wants[JadeRefinery]);
        share(ember, jade, available);
        stock[Cinderite] -= 20 * ember;
        stock[Frostspar] -= 10 * (ember + jade);
        stock[Limespar] -= 20 * jade;
        stock[Emberglass] += ember;
        stock[Jadesteel] += jade;

        const auto sunLimit = [&]() {
            return (std::min)({space(Sunsteel), stock[Emberglass] / 10, stock[Jadesteel] / 10});
        };
        const auto limit = sunLimit();
        if (!limit || (!gross[Catalyst] && !stock[Chalksalt])) carry[SunRefinery] = 0;
        const auto sun = (std::min)({limit, wants[SunRefinery], wants[Catalyst] + stock[Chalksalt]});
        const auto used = (std::min)(sun, wants[Catalyst]);
        stock[Chalksalt] -= sun - used;
        stock[Emberglass] -= 10 * sun;
        stock[Jadesteel] -= 10 * sun;
        stock[Sunsteel] += sun;

        const auto violetLimit = (std::min)(space(Violetite), stock[Sunsteel] / 10);
        if (!violetLimit) carry[VioletRefinery] = 0;
        const auto violet = (std::min)(violetLimit, wants[VioletRefinery]);
        stock[Sunsteel] -= 10 * violet;
        stock[Violetite] += violet;

        if (minute)
        {
            minute->limits = caps;
            minute->rates = gross;
            minute->made[Emberglass] = ember;
            minute->made[Jadesteel] = jade;
            minute->made[Chalksalt] = 0;
            minute->made[Sunsteel] = sun;
            minute->made[Violetite] = violet;
            minute->virtualUsed = used;
        }

        // Storage freed by a downstream consumer is reusable next minute.
        for (std::size_t i = 0; i < 3; ++i)
            if (!space(i)) carry[CinderCollector + i] = 0;
        if (!sunLimit() || !enabled[SunRefinery] || finish[SunRefinery]) carry[Catalyst] = 0;
        else if (wants[Catalyst] > used) carry[Catalyst] += Unit;
    }
};

static_assert(sizeof(Foundry) == 340 && offsetof(Foundry, robots) == 160 && alignof(Foundry) == 4 &&
    std::is_standard_layout<Foundry>::value && std::is_trivially_copyable<Foundry>::value,
    "Foundry persistence layout changed");
}
