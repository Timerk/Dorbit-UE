#pragma once

#include "Shipyard.h"

namespace DorbitFlight::Engineering
{
// One copy in a specific slot, or one of a known number of identical spares.
// Review the grade and quantity as well as the station revision before spending.
struct Item
{
    unsigned model = 0, ship = Storage, slot = 0, grade = 0, copies = 0;

    Cargo order(unsigned target) const { return {model, ship, slot, grade, copies, target}; }
    static Item read(const Cargo& data) { return {data[0], data[1], data[2], data[3], data[4]}; }
    bool valid() const
    {
        return model && model <= Models && ship <= Storage && slot < Slots && grade <= Grades && copies &&
            (ship == Storage ? !slot : copies == 1);
    }
    template<class Profile>
    bool owned(const Profile& p) const
    {
        if (!valid()) return false;
        const bool weapon = laser(model);
        if (ship == Storage)
        {
            const auto total = weapon ? storedLaser(p, model) : storedGenerator(p, generator(model));
            return p.engineering.count(model, grade, total) == copies;
        }
        const auto fit = shipLoadout(p, ship);
        const auto& grades = p.engineering.fitted[ship];
        return weapon ? fit.lasers[slot] == model && grades.lasers[slot] == grade :
            fit.generators[slot] == generator(model) && grades.generators[slot] == grade;
    }
    template<class Profile>
    void replace(Profile& p, unsigned target) const
    {
        if (ship == Storage)
        {
            auto& row = p.engineering.stored[model - 1];
            if (grade) --row[grade - 1];
            ++row[target - 1];
        }
        else
        {
            auto& grades = p.engineering.fitted[ship];
            (laser(model) ? grades.lasers : grades.generators)[slot] = std::uint8_t(target);
        }
    }
};

inline bool validOrder(const Cargo& data, bool fit)
{
    const auto item = Item::read(data);
    return item.valid() && data == item.order(data[5]) &&
        (fit ? item.ship == Storage && data[5] < Slots : data[5] && data[5] <= Grades);
}

struct Bill
{
    unsigned credits = 0;
    FoundryStock stock{};
};

// Each individual step rounds half up, even in a cumulative preview.
inline Bill cost(unsigned model, unsigned current, unsigned target, unsigned discount)
{
    using namespace FoundryBalance;
    auto price = laser(model) ? LaserCatalog[model - 1].price : GeneratorCatalog[generator(model)].price;
    if (!price) price = laser(model) ? 1000000 : generator(model) == Generators::Ion ? 100000 : 250000;
    const auto fee = (std::max)(250u, (price + 50) / 100);
    Bill bill;
    for (unsigned rank = current + 1; rank <= target; ++rank)
    {
        bill.credits += (fee * rank * (100 - discount) + 50) / 100;
        bill.stock[Emberglass] += 2 * rank;
        bill.stock[Jadesteel] += rank;
        if (rank >= 4) bill.stock[Sunsteel] += rank - 3;
        if (rank >= 6) bill.stock[Violetite] += rank - 5;
    }
    return bill;
}

inline unsigned sites(unsigned archive)
{
    unsigned count = 0;
    for (; archive; archive &= archive - 1) ++count;
    return count;
}

enum class Result { Ok, Changed, Locked, Maximum, Survey, Credits, Stock };

template<class Profile>
inline Result review(const Profile& p, const Item& item, unsigned target, Bill& bill)
{
    if (!item.owned(p)) return Result::Changed;
    if (level(item.grade) == MaxLevel) return Result::Maximum;
    if (target > Grades || level(target) != level(item.grade) + 1) return Result::Changed;
    if (item.grade && (item.grade > MaxLevel) != (target > MaxLevel)) return Result::Locked;
    bill = cost(item.model, level(item.grade), level(target), p.expedition.discount());
    if (level(target) >= 6 && sites(p.expedition.archive) < 3) return Result::Survey;
    if (p.credits < bill.credits) return Result::Credits;
    for (unsigned i = 0; i < bill.stock.size(); ++i)
        if (p.foundry.stock[i] < bill.stock[i]) return Result::Stock;
    return Result::Ok;
}
}
