#pragma once

#include "EngineeringBoard.h"
#include "EquipmentOrder.h"

namespace DorbitFlight::Comparison
{
// Compare permanent hull fittings without mixing active and paused reserves.
// A fitting change on the active hull keeps its current boosts on both sides.
template<class Profile>
ShipStats stats(const Profile& p, unsigned hull, const ShipLoadout& fit,
    const Engineering::Fitting& grades, bool boosted)
{
    ShipStats out;
    out.hull = p.skills.hull(ShipCatalog[hull].hull);
    out.hold = shipHold(p,hull);
    for (auto item : fit.lasers) if (item) ++out.lasers;
    const auto boosts = boosted ? fit.boosts : ResourceBoosts{};
    out.damage = LaserBay::damage(fit.lasers,p.skills.bonus(Skill::Targeting),boosts,grades.lasers);
    out.generators = boosts.stats(Generators::stats(fit.generators,ShipCatalog[hull].speed,
        p.skills.bonus(Skill::Capacitors),p.skills.bonus(Skill::Harmonics),grades.generators));
    return out;
}

template<class Profile>
ShipStats hull(const Profile& p, unsigned model)
{
    return stats(p,model,shipLoadout(p,model),p.engineering.fitted[model],false);
}

struct Proposal
{
    ShipStats before, after;
    unsigned owned = 0, stored = 0, grade = 0;
    bool occupied = false, affordable = false;
    bool canFit() const { return stored && !occupied; }
};

// Replacing a model is a projection. The real operations remain two explicit
// actions, store then fit. Never silently purchase or remove a fitted unit.
template<class Profile>
Proposal propose(const Profile& p, bool laser, unsigned model, unsigned slot, unsigned quantity)
{
    const auto active = p.yard.active;
    auto fit = shipLoadout(p,active);
    auto grades = p.engineering.fitted[active];
    Proposal out;
    out.before = stats(p,active,fit,grades,true);
    const auto id = Engineering::modelId(laser,laser ? model+1 : model);
    out.owned = laser ? (model ? p.bay.owned[model-1] : p.owned) : p.generators.owned[model];
    out.stored = laser ? storedLaser(p,model+1) : storedGenerator(p,model);
    out.grade = out.stored ? p.engineering.best(id) : 0;
    const auto price = laser ? LaserCatalog[model].price : GeneratorCatalog[model].price;
    out.affordable = Equipment::quote(price,quantity,p.credits).affordable() &&
        std::uint64_t(out.owned)+quantity <= Equipment::capacity(model == 0);
    out.occupied = laser ? fit.lasers[slot] != 0 : fit.generators[slot] != Generators::Empty;
    (laser ? fit.lasers : fit.generators)[slot] = laser ? model+1 : model;
    (laser ? grades.lasers : grades.generators)[slot] = std::uint8_t(out.grade);
    out.after = stats(p,active,fit,grades,true);
    return out;
}
}
