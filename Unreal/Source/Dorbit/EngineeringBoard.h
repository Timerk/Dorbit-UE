#pragma once

#include "Engineering.h"

namespace DorbitFlight::Engineering
{
// Stable keys for browsing, independent of how many other models are owned.
// Fitted items appear first (active hull first), then nonempty storage rows.
constexpr unsigned key(const Item& item)
{
    return item.ship == Storage ? Storage * 2 * Slots + (item.model - 1) * (Grades + 1) + item.grade :
        item.ship * 2 * Slots + (laser(item.model) ? 0 : Slots) + item.slot;
}

struct Board
{
    unsigned selected = Waymark * 2 * Slots, preview = MaxLevel;
    bool alternate = false;

    template<class Profile>
    Item find(const Profile& p, int direction = 0) const
    {
        Item first{}, previous{}, result{};
        bool after = false;
        const auto visit = [&](Item item)
        {
            if (!first.model) first = item;
            if (after) result = item;
            after = false;
            if (key(item) == selected)
            {
                if (direction > 0) after = true;
                else result = direction < 0 ? previous : item;
            }
            previous = item;
        };
        for (unsigned i = 0; i < Storage; ++i)
        {
            const unsigned hull = (p.yard.active + i) % Storage;
            if (!p.yard.owns(hull)) continue;
            const auto fit = shipLoadout(p, hull);
            const auto& grades = p.engineering.fitted[hull];
            for (unsigned s = 0; s < Slots; ++s)
                if (fit.lasers[s]) visit({fit.lasers[s], hull, s, grades.lasers[s], 1});
            for (unsigned s = 0; s < Slots; ++s)
                if (fit.generators[s] != Generators::Empty)
                    visit({modelId(false, fit.generators[s]), hull, s, grades.generators[s], 1});
        }
        ShipStock stock;
        if (!stock.load(p)) return {};
        for (unsigned model = 1; model <= Models; ++model)
        {
            const auto total = laser(model) ? stock.lasers[model - 1] : stock.generators[generator(model)];
            if (!total) continue;
            for (unsigned grade = 0; grade <= Grades; ++grade)
                if (auto count = p.engineering.count(model, grade, total))
                    visit({model, Storage, 0, grade, count});
        }
        return result.model ? result : direction < 0 ? previous : first;
    }

    bool second(const Item& item) const { return item.grade ? item.grade > MaxLevel : alternate; }
    unsigned target(const Item& item) const { return level(item.grade) + 1 + (second(item) ? MaxLevel : 0); }
    unsigned rank(const Item& item) const { return (std::min)(MaxLevel, (std::max)(preview, level(item.grade) + 1)); }

    template<class Profile>
    unsigned freeSlot(const Profile& p, const Item& item) const
    {
        const auto fit = shipLoadout(p, p.yard.active);
        const auto& spec = ShipCatalog[p.yard.active];
        const bool weapon = laser(item.model);
        for (unsigned s = 0; s < (weapon ? spec.lasers : spec.generators); ++s)
            if (weapon ? !fit.lasers[s] : fit.generators[s] == Generators::Empty) return s;
        return Slots;
    }
};

// Remember the exact next step shown on the HUD, including the selected
// copy count, permanent path, fee and recipe. Eligibility is checked again
// against the current owner snapshot before issuing a station command.
struct Offer
{
    Cargo order{};
    unsigned life = 0, revision = 0;
    Bill bill{};
    bool ready = false;

    bool accepts(const Offer& current) const
    {
        return ready && current.ready && order == current.order && life == current.life &&
            revision == current.revision && bill.credits == current.bill.credits && bill.stock == current.bill.stock;
    }
};

template<class Profile>
Offer quote(const Profile& p, const Board& menu, unsigned life)
{
    const auto item = menu.find(p);
    Offer out;
    if (!item.model || level(item.grade) >= MaxLevel) return out;
    out.order = item.order(menu.target(item));
    out.life = life;
    out.revision = p.revision;
    out.ready = review(p,item,out.order[5],out.bill) == Result::Ok;
    return out;
}

// A direction, plan change or digit change owns its input tick. Even if
// Buy is also down, the new quote must be shown before it can be accepted.
inline bool navigate(Board& menu, const Item& item, bool left, bool right, bool plan, bool digit)
{
    if (!item.grade && left != right) menu.alternate = right;
    if (plan && level(item.grade) < MaxLevel)
        menu.preview = menu.rank(item) == MaxLevel ? level(item.grade)+1 : menu.rank(item)+1;
    return left || right || plan || digit;
}

// Ignore paused reserves on parked hulls. Show only the item's own
// contribution in storage. Use the combat formulas for every projection.
struct Metrics
{
    double damage = 0.;
    GeneratorStats generators{0., 0.};
};

template<class Profile>
Metrics metrics(const Profile& p, const Item& item, unsigned grade)
{
    if (item.ship == Storage)
    {
        const std::array<std::uint8_t, 1> grades{std::uint8_t(grade)};
        if (laser(item.model))
            return {LaserBay::damage(std::array<unsigned, 1>{item.model}, 0, {}, grades)};
        auto stats = Generators::stats(std::array<unsigned, 1>{generator(item.model)}, 0., 0, 0, grades);
        stats.boost -= 42.; // Remove the empty hull's boost margin.
        return {0., stats};
    }
    const auto fit = shipLoadout(p, item.ship);
    const auto boosts = item.ship == p.yard.active ? p.boosts : ResourceBoosts{};
    auto grades = p.engineering.fitted[item.ship];
    (laser(item.model) ? grades.lasers : grades.generators)[item.slot] = std::uint8_t(grade);
    return {LaserBay::damage(fit.lasers, p.skills.bonus(Skill::Targeting), boosts, grades.lasers),
        boosts.stats(Generators::stats(fit.generators, ShipCatalog[item.ship].speed,
            p.skills.bonus(Skill::Capacitors), p.skills.bonus(Skill::Harmonics), grades.generators))};
}
}
