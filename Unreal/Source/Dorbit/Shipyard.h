#pragma once

#include "Generators.h"
#include "Utilities.h"
#include "EngineeringState.h"
#include "Research.h"
#include "Shipment.h"
#include <algorithm>
#include <string_view>

namespace DorbitFlight
{
// Dorbit 8f50b76e assets/ships/catalog.json in saved index order. Speeds are
// already converted to m/s. Every hull also has one launcher slot.
struct ShipSpec
{
    const char* id;
    const char* name;
    std::uint32_t hull, speed, lasers, generators, extras, cargo, price;
};
inline constexpr std::array<ShipSpec, 12> ShipCatalog{{
    {"phoenix",   "Pinhole",    104000, 32,  1,  1, 1,  100,       0},
    {"liberator", "Waymark",    116000, 33,  4,  6, 2,  400,   40000},
    {"piranha",   "Longwake",   164000, 36,  6,  8, 2,  600,  100000},
    {"nostromo",  "Crosswind",  220000, 34,  7, 10, 3,  700,  195000},
    {"bigboy",    "Ballast",    260000, 26,  8, 15, 3,  700,  285000},
    {"leonov",    "Farreach",   164000, 36,  6,  6, 1, 1000, 1500000},
    {"vengeance", "Breakline",  280000, 38, 10, 10, 2, 1000, 3000000},
    {"spearhead", "Parallax",   200000, 37,  5, 12, 2,  500, 4500000},
    {"goliath",   "Longspan",   356000, 30, 15, 15, 3, 1500, 8000000},
    {"aegis",     "Havenframe", 375000, 30, 10, 15, 3, 2000, 8000000},
    {"defcom",    "Watchpost",  250000, 34, 12,  8, 2,  800,  150000},
    {"yamato",    "Driftward",  260000, 26,  8, 12, 2, 1000,  150000}
}};
constexpr std::uint32_t Waymark = 1, MaxLasers = 15, MaxGenerators = 15;
static_assert(ShipCatalog.size() == Utilities::State{}.hulls.size());
static_assert(ShipCatalog.size() == Engineering::Storage && MaxLasers == Engineering::Slots && MaxGenerators == Engineering::Slots);
static_assert(ShipCatalog[Waymark].cargo == WaymarkHold && ShipCatalog[Waymark].lasers == WaymarkSlots);
static_assert(ShipCatalog[Waymark].generators == Generators{}.slots.size());
static_assert([] {
    for (const auto& spec : ShipCatalog)
        if (spec.lasers > MaxLasers || spec.generators > MaxGenerators) return false;
    return ShipCatalog.size() < 32;
}());

inline constexpr std::uint32_t shipModel(std::string_view id)
{
    if (id == "pathfinder") return Waymark;
    for (std::uint32_t i = 0; i < ShipCatalog.size(); ++i)
        if (id == ShipCatalog[i].id) return i;
    return std::uint32_t(ShipCatalog.size());
}

inline std::uint32_t shipHold(std::uint32_t model, const Research& skills, bool expanded = false)
{
    return model < ShipCatalog.size() ?
        ShipCatalog[model].cargo * (expanded ? 2 : 1) * (100 + skills.bonus(Skill::Compression)) / 100 : 0;
}

template<std::size_t N>
constexpr std::array<std::uint32_t, N> emptyGenerators()
{
    std::array<std::uint32_t, N> slots{};
    for (auto& slot : slots) slot = Generators::Empty;
    return slots;
}

struct ShipLoadout
{
    Cargo cargo{};
    std::array<std::uint32_t, MaxLasers> lasers{};
    std::array<std::uint32_t, MaxGenerators> generators = emptyGenerators<MaxGenerators>();
    std::uint32_t rack = 0, robot = 0, controller = 0, enabled = 1;

    ResourceBoosts boosts{};

    bool empty() const
    {
        return cargo == Cargo{} && lasers == decltype(lasers){} && generators == emptyGenerators<MaxGenerators>()
            && !rack && !robot && !controller && enabled == 1 && boosts.groups == ResourceBoosts{}.groups;
    }
};

// Append to the v11 profile. Default construction migrates the old Waymark
// in place, including any shipment in flight. Only inactive ships occupy
// parked records. The active ship uses the original profile fields plus
// these extra slots. Ammunition, research and total ownership stay global.
struct Shipyard
{
    std::uint32_t active = Waymark, owned = 1u << Waymark, recipient = Waymark;
    std::array<std::uint32_t, MaxLasers - WaymarkSlots> lasers{};
    std::array<std::uint32_t, MaxGenerators - ShipCatalog[Waymark].generators> generators =
        emptyGenerators<MaxGenerators - ShipCatalog[Waymark].generators>();
    std::array<ShipLoadout, ShipCatalog.size()> parked{};

    bool owns(std::uint32_t model) const
    {
        return model < ShipCatalog.size() && (owned & (1u << model));
    }
};
static_assert(sizeof(ShipLoadout) == 216 && sizeof(Shipyard) == 2684 && std::is_trivially_copyable<Shipyard>::value);

// Profile is the station authority's inventory, including its Shipyard yard.
// Keep the rules independent of station action numbers and disk I/O.
template<class Profile>
inline ShipLoadout shipLoadout(const Profile& p, std::uint32_t model)
{
    if (!p.yard.owns(model)) return {};
    if (model != p.yard.active) return p.yard.parked[model];
    ShipLoadout result;
    result.cargo = p.cargo;
    result.boosts = p.boosts;
    auto laser = std::copy(p.bay.slots.begin(), p.bay.slots.end(), result.lasers.begin());
    std::copy(p.yard.lasers.begin(), p.yard.lasers.end(), laser);
    auto generator = std::copy(p.generators.slots.begin(), p.generators.slots.end(), result.generators.begin());
    std::copy(p.yard.generators.begin(), p.yard.generators.end(), generator);
    result.rack = p.arms.fitted;
    result.robot = p.kit.model;
    result.controller = p.kit.controller;
    result.enabled = p.kit.enabled;
    return result;
}

template<class Profile>
inline std::uint32_t shipHold(const Profile& p, std::uint32_t model)
{
    return model < ShipCatalog.size() ? shipHold(model, p.skills, p.utilities.hulls[model].fitted & Utilities::Hold) : 0;
}
template<class Profile>
inline std::uint32_t shipHold(const Profile& p) { return shipHold(p, p.yard.active); }

struct ShipStats
{
    double hull = 0., damage = 0.; // Damage against aliens including targeting.
    std::uint32_t hold = 0, lasers = 0;
    GeneratorStats generators{0., 0.};
};

template<class Profile>
inline ShipStats shipStats(const Profile& p, std::uint32_t model)
{
    if (!p.yard.owns(model)) return {};
    const auto& spec = ShipCatalog[model];
    const auto fit = shipLoadout(p, model);
    ShipStats result;
    result.hull = p.skills.hull(spec.hull);
    result.hold = shipHold(p, model);
    for (auto laser : fit.lasers) if (laser) ++result.lasers;
    const auto& grades = p.engineering.fitted[model];
    result.damage = LaserBay::damage(fit.lasers, p.skills.bonus(Skill::Targeting), {}, grades.lasers);
    result.generators = Generators::stats(fit.generators, spec.speed,
        p.skills.bonus(Skill::Capacitors), p.skills.bonus(Skill::Harmonics), grades.generators);
    return result;
}

template<class Profile>
inline ShipStats shipStats(const Profile& p) { return shipStats(p, p.yard.active); }

// Subtract every fitted unit, including parked gear. The active inventory
// alone cannot tell whether a second ship can use the last stored item.
struct ShipStock
{
    std::array<std::uint32_t, LaserCatalog.size()> lasers{};
    std::array<std::uint32_t, GeneratorCatalog.size()> generators{};
    std::array<std::uint32_t, 2> racks{};
    std::array<std::uint32_t, 3 + Utilities::Catalog.size()> extras{};

    std::array<std::uint32_t, Utilities::NoCopy> controllers{};

    // Cycle over available settings, skipping every fitted or traded unit.
    unsigned selectController(unsigned extra, unsigned selected = 0, bool next = false) const
    {
        selected = selected < controllers.size() ? selected : 0;
        if (Utilities::Controllers[selected].extra != extra || !controllers[selected])
            selected = 0;
        else if (next) ++selected;
        for (unsigned offset = 0; offset < controllers.size(); ++offset)
        {
            const unsigned i = (selected + offset) % Utilities::NoCopy;
            if (Utilities::Controllers[i].extra == extra && controllers[i]) return i;
        }
        return Utilities::NoCopy;
    }

    template<std::size_t N>
    static bool take(std::array<std::uint32_t, N>& counts, std::uint32_t model)
    {
        if (model >= N || !counts[model]) return false;
        --counts[model];
        return true;
    }

    bool reserve(const ShipLoadout& fit, const ShipSpec& spec, const Utilities::Fitting& utilities)
    {
        for (std::size_t i = 0; i < fit.lasers.size(); ++i)
            if (fit.lasers[i] && (i >= spec.lasers || !take(lasers, fit.lasers[i] - 1))) return false;
        for (std::size_t i = 0; i < fit.generators.size(); ++i)
            if (fit.generators[i] != Generators::Empty &&
                (i >= spec.generators || !take(generators, fit.generators[i]))) return false;
        for (unsigned i = 0; i < Utilities::Catalog.size(); ++i)
            if ((utilities.fitted & (1u << i)) && !take(extras, 3 + i)) return false;
        return fit.enabled <= 1 && fit.controller <= 1 && fit.robot <= 2 &&
            utilities.valid(spec.extras, fit.robot, fit.controller) &&
            (!fit.robot || take(extras, fit.robot - 1)) && (!fit.controller || take(extras, 2)) &&
            (!fit.rack || take(racks, fit.rack - 1));
    }

    template<class Profile>
    bool load(const Profile& p)
    {
        lasers[0] = p.owned;
        std::copy(p.bay.owned.begin(), p.bay.owned.end(), lasers.begin() + 1);
        generators = p.generators.owned;
        racks = p.arms.owned;
        std::copy(p.kit.owned.begin(), p.kit.owned.end(), extras.begin());
        std::copy(p.utilities.owned.begin(), p.utilities.owned.end(), extras.begin() + 3);
        for (std::uint32_t i = 0; i < ShipCatalog.size(); ++i)
            if (p.yard.owns(i) && !reserve(shipLoadout(p, i), ShipCatalog[i], p.utilities.hulls[i])) return false;
        // Subtract before accepting each count to avoid overflow on corrupt saves.
        for (unsigned i = 0; i < Utilities::Defaults; ++i)
            controllers[i] = extras[Utilities::Controllers[i].extra];
        for (unsigned i = Utilities::Defaults; i < controllers.size(); ++i)
        {
            const auto quantity = p.controllers[i - Utilities::Defaults];
            const unsigned extra = Utilities::Controllers[i].extra;
            for (unsigned j = 0; j < Utilities::Defaults; ++j)
                if (Utilities::Controllers[j].extra == extra)
                {
                    if (quantity > controllers[j]) return false;
                    controllers[j] -= quantity;
                }
            controllers[i] = quantity;
        }
        return true;
    }
};

template<class Profile>
inline std::uint32_t storedLaser(const Profile& p, std::uint32_t model)
{
    ShipStock stock;
    return model && model <= stock.lasers.size() && stock.load(p) ? stock.lasers[model - 1] : 0;
}
template<class Profile>
inline std::uint32_t storedGenerator(const Profile& p, std::uint32_t model)
{
    ShipStock stock;
    return model < stock.generators.size() && stock.load(p) ? stock.generators[model] : 0;
}
template<class Profile>
inline std::uint32_t storedRack(const Profile& p, std::uint32_t model)
{
    ShipStock stock;
    return model && model <= stock.racks.size() && stock.load(p) ? stock.racks[model - 1] : 0;
}
template<class Profile>
inline std::uint32_t storedExtra(const Profile& p, std::uint32_t model)
{
    ShipStock stock;
    return model < stock.extras.size() && stock.load(p) ? stock.extras[model] : 0;
}

template<class Profile>
inline bool validShipyard(const Profile& p)
{
    const auto& yard = p.yard;
    if (p.revision > ProfileLimit || p.credits > ProfileLimit || !p.skills.valid() ||
        !yard.owns(Waymark) || !yard.owns(yard.active) || (yard.owned >> ShipCatalog.size()) ||
        !yard.owns(yard.recipient) || (!p.shipment.sequence && yard.recipient != Waymark) ||
        !p.shipment.valid(p.revision, shipHold(p, yard.recipient), p.foundry.lastUtc)) return false;

    ShipStock stock;
    if (!stock.load(p)) return false;
    std::uint64_t required = 0;
    for (auto quantity : p.utilities.owned) required += quantity;
    for (unsigned model = 1; model <= Engineering::Models; ++model)
    {
        auto remaining = Engineering::laser(model) ? stock.lasers[model - 1] : stock.generators[Engineering::generator(model)];
        for (unsigned grade = 1; grade <= Engineering::Grades; ++grade)
        {
            const auto quantity = p.engineering.stored[model - 1][grade - 1];
            if (quantity > remaining) return false;
            remaining -= quantity;
            required += std::uint64_t(quantity) * Engineering::level(grade);
        }
    }
    for (std::uint32_t i = 0; i < ShipCatalog.size(); ++i)
    {
        const auto fit = shipLoadout(p, i);
        const auto& grades = p.engineering.fitted[i];
        for (unsigned slot = 0; slot < Engineering::Slots; ++slot)
        {
            const auto l = grades.lasers[slot], g = grades.generators[slot];
            if (l > Engineering::Grades || g > Engineering::Grades ||
                (l && !fit.lasers[slot]) || (g && fit.generators[slot] == Generators::Empty)) return false;
            required += Engineering::level(l) + Engineering::level(g);
        }
        if ((!yard.owns(i) || i == yard.active) && !yard.parked[i].empty()) return false;
        const auto& utilities = p.utilities.hulls[i];
        if (!yard.owns(i))
        {
            if (utilities.fitted || utilities.expanded || utilities.enabled || utilities.pulse) return false;
            continue;
        }
        required += Utilities::count(utilities.fitted);
        if (!fit.boosts.valid(p.revision)) return false;
        const auto limit = shipHold(p, i);
        if (cargoUnits(fit.cargo) > (p.shipment.sequence && i == yard.recipient ? 1u : 2u) * limit)
            return false;
        if (i == yard.active && std::uint32_t(std::count(fit.lasers.begin(), fit.lasers.end(), 1u)) != p.fitted)
            return false;
        if (i == Waymark) continue;
        ++required; // Purchase, including the free Pinhole.
        if (i == yard.active || !fit.empty() || utilities.fitted || i == yard.recipient) ++required; // At least one switch.
        for (auto laser : fit.lasers) if (laser) ++required;
        for (auto generator : fit.generators) if (generator != Generators::Empty) ++required;
        required += (fit.rack != 0) + (fit.robot != 0) + fit.controller;
    }
    if (required > p.revision) return false;

    // Apply the original starter and acquisition checks to the actual
    // Waymark, even when parked. A new ship never gets free equipment.
    const auto starter = shipLoadout(p, Waymark);
    auto bay = p.bay;
    auto generators = p.generators;
    auto arms = p.arms;
    auto kit = p.kit;
    std::copy_n(starter.lasers.begin(), bay.slots.size(), bay.slots.begin());
    std::copy_n(starter.generators.begin(), generators.slots.size(), generators.slots.begin());
    arms.fitted = starter.rack;
    kit.model = starter.robot;
    kit.controller = starter.controller;
    kit.enabled = starter.enabled;
    const auto budget = p.revision - std::uint32_t(required);
    // A single equipment order cannot acquire both a laser and a generator.
    auto equipmentBudget = budget;
    return bay.reserveRevisions(p.owned, bay.count(1), equipmentBudget) && generators.valid(equipmentBudget, true) &&
        arms.valid(budget) && kit.valid(budget);
}

enum class ShipyardResult
{
    Ok, Invalid, AlreadyOwned, InsufficientCredits, NotOwned, AlreadyActive,
    SlotOccupied, EmptySlot, NoStored
};

// As for the other station rules, the caller checks life, sequence and
// service (switch and fitting only), then advances revision once on success.
template<class Profile>
inline ShipyardResult buyShip(Profile& p, std::uint32_t model)
{
    if (model >= ShipCatalog.size() || p.revision >= ProfileLimit || !validShipyard(p)) return ShipyardResult::Invalid;
    if (p.yard.owns(model)) return ShipyardResult::AlreadyOwned;
    const auto price = ShipCatalog[model].price;
    if (p.credits < price) return ShipyardResult::InsufficientCredits;
    p.credits -= price;
    p.yard.owned |= 1u << model;
    return ShipyardResult::Ok;
}

namespace ShipyardDetail
{
template<class Profile>
inline void install(Profile& p, const ShipLoadout& next)
{
    p.cargo = next.cargo;
    p.boosts = next.boosts;
    std::copy_n(next.lasers.begin(), p.bay.slots.size(), p.bay.slots.begin());
    std::copy_n(next.generators.begin(), p.generators.slots.size(), p.generators.slots.begin());
    std::copy(next.lasers.begin() + p.bay.slots.size(), next.lasers.end(), p.yard.lasers.begin());
    std::copy(next.generators.begin() + p.generators.slots.size(), next.generators.end(), p.yard.generators.begin());
    p.fitted = std::uint32_t(std::count(next.lasers.begin(), next.lasers.end(), 1u));
    p.arms.fitted = next.rack;
    p.kit.model = next.robot;
    p.kit.controller = next.controller;
    p.kit.enabled = next.enabled;
}

template<class Profile>
inline ShipyardResult changeSlot(Profile& p, bool laser, std::uint32_t slot, std::uint32_t model,
    unsigned selection = Engineering::Grades + 1)
{
    if (p.revision >= ProfileLimit || !validShipyard(p)) return ShipyardResult::Invalid;
    const auto& spec = ShipCatalog[p.yard.active];
    if (slot >= (laser ? spec.lasers : spec.generators)) return ShipyardResult::Invalid;
    auto next = shipLoadout(p, p.yard.active);
    auto& item = laser ? next.lasers[slot] : next.generators[slot];
    const auto empty = laser ? 0u : std::uint32_t(Generators::Empty);
    auto& grades = p.engineering.fitted[p.yard.active];
    auto& grade = laser ? grades.lasers[slot] : grades.generators[slot];
    if (model == empty)
    {
        if (item == empty) return ShipyardResult::EmptySlot;
        if (grade) ++p.engineering.stored[Engineering::modelId(laser, item) - 1][grade - 1];
        grade = 0;
    }
    else
    {
        if (item != empty) return ShipyardResult::SlotOccupied;
        const auto total = laser ? storedLaser(p, model) : storedGenerator(p, model);
        if (!total) return ShipyardResult::NoStored;
        const auto id = Engineering::modelId(laser, model);
        if (selection == Engineering::Grades + 1) selection = p.engineering.best(id);
        if (selection > Engineering::Grades || !p.engineering.count(id, selection, total)) return ShipyardResult::NoStored;
        grade = std::uint8_t(selection);
        if (grade) --p.engineering.stored[id - 1][grade - 1];
    }
    item = model;
    install(p, next);
    return ShipyardResult::Ok;
}
}

template<class Profile>
inline ShipyardResult switchShip(Profile& p, std::uint32_t model)
{
    auto& yard = p.yard;
    if (model >= ShipCatalog.size() || p.revision >= ProfileLimit || !validShipyard(p)) return ShipyardResult::Invalid;
    if (!yard.owns(model)) return ShipyardResult::NotOwned;
    if (model == yard.active) return ShipyardResult::AlreadyActive;
    yard.parked[yard.active] = shipLoadout(p, yard.active);
    ShipyardDetail::install(p, yard.parked[model]);
    yard.parked[model] = {};
    yard.active = model;
    return ShipyardResult::Ok;
}

template<class Profile>
inline ShipyardResult fitLaser(Profile& p, std::uint32_t model, std::uint32_t slot)
{
    if (!model || model > LaserCatalog.size()) return ShipyardResult::Invalid;
    return ShipyardDetail::changeSlot(p, true, slot, model);
}
template<class Profile>
inline ShipyardResult storeLaser(Profile& p, std::uint32_t slot)
{
    return ShipyardDetail::changeSlot(p, true, slot, 0);
}
template<class Profile>
inline ShipyardResult fitGenerator(Profile& p, std::uint32_t model, std::uint32_t slot)
{
    if (model >= GeneratorCatalog.size()) return ShipyardResult::Invalid;
    return ShipyardDetail::changeSlot(p, false, slot, model);
}
template<class Profile>
inline ShipyardResult storeGenerator(Profile& p, std::uint32_t slot)
{
    return ShipyardDetail::changeSlot(p, false, slot, Generators::Empty);
}

// Dispatch sets recipient to the active model. Deliver to that same hold
// even after a switch, and restore the canonical idle recipient.
template<class Profile>
inline bool deliverShipment(Profile& p)
{
    const auto model = p.yard.recipient;
    if (!p.shipment.sequence || !p.yard.owns(model)) return false;
    auto& cargo = model == p.yard.active ? p.cargo : p.yard.parked[model].cargo;
    const auto capacity = shipHold(p, model);
    const auto units = cargoUnits(p.shipment.manifest);
    if (!units || units > capacity || cargoUnits(cargo) > capacity) return false;
    p.shipment.deliver(cargo);
    p.yard.recipient = Waymark;
    return true;
}

template<class Profile>
inline bool canResetCargo(const Profile& p)
{
    for (std::uint32_t i = 0; i < ShipCatalog.size(); ++i)
        if (p.yard.owns(i) && cargoUnits(i == p.yard.active ? p.cargo : p.yard.parked[i].cargo) >
            shipHold(i, Research{}, p.utilities.hulls[i].fitted & Utilities::Hold))
            return false;
    return true; // Check the pending manifest separately for an InTransit response.
}
}
