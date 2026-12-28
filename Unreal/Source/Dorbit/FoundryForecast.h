#pragma once

#include "FoundryRules.h"
#include <string>

namespace DorbitFlight
{
// Client-only projection. A shipment already left storage at dispatch.
// The authority snapshot includes the current partial minute and tie turn.
struct FoundryForecast
{
    static constexpr unsigned Hours = 24;
    static constexpr int Space = int(FoundryResourceNames.size());
    static constexpr int Unlimited = -1;
    static constexpr std::array<FoundryBalance::Module, Space> Plants{
        FoundryBalance::CinderCollector, FoundryBalance::FrostCollector, FoundryBalance::LimeCollector,
        FoundryBalance::EmberRefinery, FoundryBalance::JadeRefinery, FoundryBalance::Catalyst,
        FoundryBalance::SunRefinery, FoundryBalance::VioletRefinery
    };
    // Product by input. Sunsteel takes virtual catalyst before stored Chalksalt.
    static constexpr std::array<FoundryStock, Space> Recipes{{
        {}, {}, {}, {20, 10}, {0, 10, 20}, {}, {0, 0, 0, 10, 10, 1}, {0, 0, 0, 0, 0, 0, 10}
    }};

    struct Row
    {
        std::array<std::uint32_t, Hours + 1> hourly{};
        std::uint32_t made = 0, used = 0;
        int full = -1, empty = -1, low = -1; // Seconds from the snapshot, -1 if never.
        std::array<unsigned, Space + 1> blocked{};
        std::uint64_t potential = 0;

        int limit() const
        {
            if (potential < (std::uint64_t(made) + 1) * FoundryBalance::Unit) return Unlimited;
            const auto peak = std::max_element(blocked.begin(), blocked.end());
            return *peak ? int(peak - blocked.begin()) : Unlimited;
        }
    };

    std::array<Row, Space> rows{};
    std::uint32_t virtualUsed = 0;
    FoundryPower finalPower{};
    FoundryStock finalCapacity{};

    static std::size_t resource(std::size_t module)
    {
        for (std::size_t i = 0; i < Plants.size(); ++i)
            if (Plants[i] == module) return i;
        return FoundryBalance::Sunsteel;
    }

    std::string advice(const Foundry& lab, std::size_t ore) const
    {
        using namespace FoundryBalance;
        const auto upgrade = [&](std::size_t id) -> std::string
        {
            const std::string title = FoundryModuleNames[id];
            const auto next = std::to_string(lab.level[id] + 1);
            // Storage always provides its completed capacity, even when off.
            if (id != Storage && lab.level[id] && !lab.enabled[id]) return "Switch on " + title + ".";
            // These constraints already include the scheduled upgrade.
            if (lab.finish[id] && id == Solar) return "Reduce demand even after Solar reaches level " + next + ".";
            if (lab.finish[id] && id == Storage) return "Free space even after Storage reaches level " + next + ".";
            if (lab.finish[id]) return "Wait for " + title + " level " + next + ".";
            if (lab.level[id] >= MaxLevel) return title + " is at maximum level.";
            if (lab.level[id] == lab.level[Basic])
                return "Raise Basic to level " + next + ", then upgrade " + title + ".";
            return "Upgrade " + title + " to level " + next + " (" + std::to_string(lab.cost(id).credits) + " CR).";
        };
        // Follow a shortage upstream. Recipes only consume earlier resources.
        for (auto i = ore; i < rows.size(); )
        {
            const auto plant = Plants[i];
            if (!lab.level[plant] || !lab.enabled[plant]) return upgrade(plant);
            if (const auto missing = finalPower.missing[plant])
                return std::string(FoundryModuleNames[plant]) + " needs " + std::to_string(missing) +
                    " more power. " + upgrade(Solar);
            if (lab.finish[plant]) return upgrade(plant);
            if (lab.power().missing[plant]) return "A scheduled upgrade will restore power.";
            const auto& row = rows[i];
            const auto cause = row.limit();
            if (cause == Space)
                return std::string(FoundryResourceNames[i]) + " reaches capacity. " + upgrade(Storage);
            if (cause == Unlimited)
            {
                if (i != ore) return upgrade(plant);
                // Multiple inputs can run short together. Mention demand even
                // when a different ingredient won the tie for the main cause.
                for (std::size_t product = i + 1; product < rows.size(); ++product)
                    if (rows[product].blocked[i] && rows[product].limit() != Unlimited)
                        return std::string(FoundryResourceNames[product]) + " needs more " +
                            (i == Chalksalt ? "catalyst" : FoundryResourceNames[i]) + ". " + upgrade(plant);
                if (i == Chalksalt) return "Catalyst supplies virtual units before stored Chalksalt is used.";
                // Both refineries can consume the last shared ore on a minute
                // when each met its target. That does not prove a bottleneck.
                if (row.low >= 0 && !row.hourly.back())
                    return std::string(FoundryResourceNames[i]) + " runs out. Check demand before upgrading.";
                return "No lasting shortage expected.";
            }
            std::string stopped;
            for (std::size_t j = 0; j < i; ++j)
                if (row.blocked[j] && lab.level[Plants[j]] && !lab.enabled[Plants[j]])
                {
                    if (!stopped.empty()) stopped += " and ";
                    stopped += FoundryModuleNames[Plants[j]];
                }
            if (!stopped.empty()) return "Switch on " + stopped + ".";
            i = std::size_t(cause);
        }
        return {};
    }

    bool calculate(const Foundry& source)
    {
        using namespace FoundryBalance;
        *this = {};
        if (!source.started() || !source.valid() || source.lastUtc > UINT32_MAX - Hours * 3600) return false;
        Foundry lab = source;
        const auto initialCapacity = lab.capacities();
        FoundryStock batch{};
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            auto& row = rows[i];
            row.hourly[0] = lab.stock[i];
            if (lab.stock[i] >= initialCapacity[i]) row.full = 0;
            if (!lab.stock[i]) row.empty = 0;
            for (const auto& recipe : Recipes)
                if (recipe[i] && (!batch[i] || recipe[i] < batch[i])) batch[i] = recipe[i];
        }
        // Each job and active slot can split a minute once. Replacements
        // last 48 hours, so no slot can expire twice within the forecast.
        const auto budget = std::uint32_t(1 + lab.finish.size() + lab.robots.size() * CollectorRobots::Slots);
        for (unsigned m = 1; m <= Hours * 60; ++m)
        {
            const auto before = lab.stock;
            Foundry::Minute minute;
            if (!lab.advance(lab.lastUtc - lab.lastUtc % 60 + 60, budget, &minute)) return false;
            const int elapsed = int(lab.lastUtc - source.lastUtc);
            virtualUsed += minute.virtualUsed;
            for (std::size_t i = 0; i < rows.size(); ++i)
            {
                auto& row = rows[i];
                const auto made = minute.made[i];
                const auto used = before[i] + made - lab.stock[i];
                const bool full = before[i] + made >= minute.limits[i];
                row.made += made;
                row.used += used;
                if (!(m % 60)) row.hourly[m / 60] = lab.stock[i];
                if (full && row.full < 0) row.full = elapsed;
                if (!lab.stock[i] && row.empty < 0) row.empty = elapsed;
                if (used && lab.stock[i] < batch[i] && row.low < 0) row.low = elapsed;
                if (i == Chalksalt) continue;

                // As in skylab_forecast.gd, diagnose only the last two hours.
                // This filters normal start-up delays in the refinery chain.
                const auto rate = minute.rates[Plants[i]];
                row.potential += rate * 60;
                if (m <= (Hours - 2) * 60 || rate * 60 <= made * Unit) continue;
                if (full) ++row.blocked[Space];
                else for (std::size_t input = 0; input < rows.size(); ++input)
                {
                    if (input == Chalksalt && minute.rates[Catalyst] >= rate) continue;
                    if (lab.stock[input] < Recipes[i][input]) ++row.blocked[input];
                }
            }
        }
        finalPower = lab.power();
        finalCapacity = lab.capacities();
        return true;
    }
};
}
