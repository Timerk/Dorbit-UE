#pragma once

// Map One authority rules. Only progression survives a reconnect. The caller
// owns identity, one writer per profile, the current ship life and the drop.
#include "FlightCore.h"
#include "GalaxyGates.h"
#include "CampaignRules.h"
#include "Expedition.h"
#include "RollCall.h"
#include "Cargo.h"
#include "HuntBoard.h"
#include "Armory.h"
#include "Research.h"
#include "RepairKit.h"
#include "Generators.h"
#include "LaserBay.h"
#include "Shipment.h"
#include "ShipRefining.h"
#include "ResourceBoosts.h"
#include <cstdio>
#include <cstring>
#include <string>

#ifdef _WIN32
#if __has_include("Windows/WindowsHWrapper.h")
#include "Windows/WindowsHWrapper.h"
#else
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#else
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace DorbitFlight
{
constexpr std::uint32_t TernPrice = LaserCatalog[0].price, PulseBatch = 100, PulsePrice = 10;

struct StationProfile
{
    std::uint32_t credits = 0, ammo = 10000, owned = 1, fitted = 1, revision = 0;
    Cargo cargo{};
    Hunts::Run hunt{};
    std::uint32_t points = 0;
    Armory arms{};
    Foundry foundry{};
    Research skills{};
    RepairKit kit{};
    Generators generators{};
    LaserBay bay{};
    Shipment shipment{};
    ResourceBoosts boosts{};
    Shipyard yard{};
    Campaign::State campaign{};
    RollCall::State jobs{};
    GalaxyGates::Progress gates{};
    Hunts::Slots hunts{};
    Expedition::State expedition{};
    Engineering::State engineering{};
    Utilities::State utilities{};
    std::uint32_t premium = 0;
    Utilities::StoredControllers controllers{};

    Campaign::Ledger ledger() { return {campaign, credits, points, cargo, foundry}; }

    bool valid() const
    {
        return premium <= 1 && expedition.valid() && gates.valid() && jobs.valid() && campaign.valid() &&
            ammo <= ProfileLimit && foundry.valid() && Hunts::valid(*this) && points <= 1000000 && validShipyard(*this);
    }
};

namespace Utilities
{
inline std::uint32_t refillPrice(unsigned pulse)
{
    return (pulse ? Armory::BatchPrices[pulse - 1] : PulsePrice) * 100;
}

// Called on a private copy. A due check can buy ammo and refill both
// generator groups in one write, without advancing the command sequence.
inline bool supply(StationProfile& p)
{
    const auto& fit = p.utilities.hulls[p.yard.active];
    bool changed = false;
    if (fit.enabled & Ammo)
    {
        auto& rounds = fit.pulse ? p.arms.pulse[fit.pulse - 1] : p.ammo;
        const auto cost = refillPrice(fit.pulse);
        if (rounds < 1000 && p.credits >= cost)
        {
            rounds += PulseBatch * 100;
            p.credits -= cost;
            changed = true;
        }
    }
    if (fit.enabled & Boost)
    {
        const auto stats = shipStats(p).generators;
        for (auto group : {ShieldBoost, EngineBoost})
        {
            auto& reserve = p.boosts.groups[group];
            if (reserve.remaining || (group == ShieldBoost ? !stats.shield :
                stats.speed <= ShipCatalog[p.yard.active].speed)) continue;
            for (auto ore : {FoundryBalance::Violetite, FoundryBalance::Sunsteel, FoundryBalance::Jadesteel})
            {
                if (!p.cargo[ore] || !boostPercent(group, ore)) continue;
                --p.cargo[ore];
                reserve = {std::uint32_t(ore), boostUnits(group), 0};
                changed = true;
                break;
            }
        }
    }
    return changed;
}
}

struct StationVisit
{
    bool docked = true, alive = true;
    double secondsSinceHit = 5.;

    bool canLaunch() const { return docked && alive; }

    bool canService(const Ship& ship) const
    {
        const Vector position{ship.x, ship.y, ship.z}, velocity{ship.vx, ship.vy, ship.vz};
        return alive && !ship.map && (position - Outpost01).squared() <= OutpostRadius * OutpostRadius &&
            velocity.squared() <= 800. * 800. && secondsSinceHit >= 5.;
    }

    bool canDock(const Ship& ship) const { return !docked && canService(ship); }
};

enum class StationResult
{
    Ok, Duplicate, OutOfSequence, Invalid, Dead, OutOfService, Empty, WalletFull,
    InsufficientCredits, AmmoFull, NoStoredLaser, SlotsFull,
    Busy, Missing, Corrupt, WrongKind, Stale, IoError, DurabilityUnknown, Docked, HuntActive, NoHunt, MissingRack, RackFitted,
    CatchingUp, FixedModule, Building, MaxLevel, NeedBasic, NeedOre, NoJob, Unbuilt,
    SkillMax, SkillLocked, ResearchCap, NeedPoint, NeedStock, NoSkills, HoldFull,
    MissingExtra, ExtraFitted, RobotStarted, RobotStopped, Repaired, CombatLock, UnavailableGenerator, SlotOccupied, NoGenerator, EmptySlot, RewardLaser,
    InTransit, NoShipment, NoTransport, NoManifest, NoSpace, QueueFull, NeedCargo, NoRecipe, NeedIngredients,
    IncompatibleBoost, ConfirmBoost, ReserveFull, OutOfRange, Stabilizing, ShipOwned, ShipMissing, ShipActive, StoryChanged, JobChanged, RewardFull,
    SignalActive, SignalDone, GateBusy, NeedParts, GateClosed, NoLives, Sealed, HuntsFull, HuntChanged,
    RelayOffline, RelayJammed, RelayRange, CopyChanged, PathLocked, GradeMax, NeedSurveys
};

inline StationResult fitController(StationProfile& p, unsigned extra, unsigned selection = Utilities::NoCopy)
{
    using namespace Utilities;
    using R = StationResult;
    const auto hull = p.yard.active;
    auto& fit = p.utilities.hulls[hull];
    if (extra != 2 && extra != 5 && extra != 6) return R::Invalid;
    if (extra == 2 ? p.kit.controller != 0 : (fit.fitted & (1u << (extra - 3))) != 0) return R::ExtraFitted;
    ShipStock stock;
    if (!stock.load(p)) return R::Invalid;
    if (selection == NoCopy) selection = stock.selectController(extra);
    if (selection >= NoCopy || Controllers[selection].extra != extra || !stock.controllers[selection])
        return R::MissingExtra;
    const auto& c = Controllers[selection];
    if (!fit.install(c.bit, ShipCatalog[hull].extras, p.kit.model, p.kit.controller)) return R::SlotOccupied;
    if (selection >= Defaults) --p.controllers[selection - Defaults];
    if (c.bit == Watchdog)
    {
        p.kit.controller = 1;
        p.kit.enabled = c.enabled;
    }
    else
    {
        if (c.enabled) fit.enabled |= std::uint8_t(c.bit);
        if (c.bit == Ammo) fit.pulse = std::uint8_t(c.pulse);
    }
    return R::Ok;
}

inline void storeControllers(StationProfile& p, unsigned removed)
{
    using namespace Utilities;
    const auto& fit = p.utilities.hulls[p.yard.active];
    if (removed & Ammo) store(p.controllers, 5, bool(fit.enabled & Ammo), fit.pulse);
    if (removed & Boost) store(p.controllers, 6, bool(fit.enabled & Boost));
    if (removed & Watchdog)
    {
        store(p.controllers, 2, p.kit.enabled);
        p.kit.controller = 0;
        p.kit.enabled = 1;
    }
}

inline StationResult utilityTransaction(StationProfile& p, StationAction action, bool service)
{
    using namespace Utilities;
    using A = StationAction;
    using R = StationResult;
    const auto hull = p.yard.active;
    auto& fit = p.utilities.hulls[hull];
    if (action >= A::FitController)
    {
        const auto selection = unsigned(action) - unsigned(A::FitController);
        if (selection >= NoCopy) return R::Invalid;
        return service ? fitController(p, Controllers[selection].extra, selection) : R::OutOfService;
    }
    if (action >= A::DisableAmmo)
    {
        const auto bit = action == A::DisableBoost || action == A::EnableBoost ? Boost : Ammo;
        if (!(fit.fitted & bit)) return R::MissingExtra;
        if (action >= A::SelectPulseI)
            fit.pulse = std::uint8_t(unsigned(action) - unsigned(A::SelectPulseI));
        else if (action == A::EnableAmmo || action == A::EnableBoost) fit.enabled |= bit;
        else fit.enabled &= ~bit;
        return R::Ok;
    }
    const auto index = (unsigned(action) - unsigned(A::BuyUtility)) % Catalog.size();
    if (action < A::FitUtility)
    {
        if (p.credits < Catalog[index].price) return R::InsufficientCredits;
        p.credits -= Catalog[index].price;
        ++p.utilities.owned[index];
        return R::Ok;
    }
    if (!service) return R::OutOfService;
    const auto bit = 1u << index;
    if (action < A::StoreUtility)
    {
        if (bit == Ammo || bit == Boost) return fitController(p, 3 + unsigned(index));
        if (fit.fitted & bit) return R::ExtraFitted;
        if (!storedExtra(p, 3 + unsigned(index))) return R::MissingExtra;
        return fit.install(bit, ShipCatalog[hull].extras, p.kit.model, p.kit.controller) ? R::Ok : R::SlotOccupied;
    }
    if (!(fit.fitted & bit)) return R::MissingExtra;
    const auto removed = bit | (bit == Junction ? fit.expanded : 0u);
    if (removed & Hold)
    {
        const auto limit = shipHold(hull, p.skills);
        if (cargoUnits(p.cargo) > limit) return R::HoldFull;
        if (p.yard.recipient == hull && cargoUnits(p.shipment.manifest) > limit) return R::InTransit;
    }
    if (removed & Robot) p.kit.model = 0;
    storeControllers(p, removed);
    fit.remove(removed);
    return R::Ok;
}

inline std::uint32_t repairCost(double hull, std::uint32_t balance, double maximum = 116000.)
{
    const double missing = std::fmax(0., maximum - hull);
    return std::uint32_t(std::fmin(balance, std::ceil(missing / maximum * 14.4)));
}

inline StationResult yardResult(ShipyardResult result, bool laser = false)
{
    using R = StationResult;
    switch (result)
    {
    case ShipyardResult::Ok: return R::Ok;
    case ShipyardResult::AlreadyOwned: return R::ShipOwned;
    case ShipyardResult::InsufficientCredits: return R::InsufficientCredits;
    case ShipyardResult::NotOwned: return R::ShipMissing;
    case ShipyardResult::AlreadyActive: return R::ShipActive;
    case ShipyardResult::SlotOccupied: return R::SlotOccupied;
    case ShipyardResult::EmptySlot: return R::EmptySlot;
    case ShipyardResult::NoStored: return laser ? R::NoStoredLaser : R::NoGenerator;
    default: return R::Invalid;
    }
}

inline StationResult changeFitting(StationProfile& profile, StationAction action)
{
    using A = StationAction;
    const bool extended = action >= A::FitMoreLasers;
    const bool laser = extended ? action < A::FitMoreGenerators : action >= A::FitLaser;
    const auto store = laser ? (extended ? A::StoreMoreLasers : A::StoreLaser) :
        (extended ? A::StoreMoreGenerators : A::StoreGenerator);
    const auto fit = laser ? (extended ? A::FitMoreLasers : A::FitLaser) :
        (extended ? A::FitMoreGenerators : A::FitGenerator);
    const auto first = extended ? (laser ? WaymarkSlots : ShipCatalog[Waymark].generators) : 0u;
    if (action >= store)
    {
        const auto slot = first + std::uint32_t(action) - std::uint32_t(store);
        return yardResult(laser ? storeLaser(profile, slot) : storeGenerator(profile, slot));
    }
    const auto choice = std::uint32_t(action) - std::uint32_t(fit);
    const auto count = std::uint32_t(laser ? LaserCatalog.size() : GeneratorCatalog.size());
    const auto slot = first + choice / count;
    return yardResult(laser ? fitLaser(profile, choice % count + 1, slot) :
        fitGenerator(profile, choice % count, slot), laser);
}

// Stage on a copy when persistence is required. Only successful actions consume
// a sequence. Like station_desk.gd, trading requires life, fitting needs service.
inline StationResult applyStation(StationProfile& profile, const StationVisit& visit,
    const Ship& ship, StationAction action, std::uint32_t sequence, std::uint32_t batches = 1,
    std::uint32_t utc = 0, const Cargo& manifest = {})
{
    using Result = StationResult;
    if (!profile.valid() || sequence == 0 || !validOrderSize(action, batches)) return Result::Invalid;
    if (engineeringOrder(action))
    {
        if (!Engineering::validOrder(manifest, action == StationAction::FitCopy)) return Result::Invalid;
    }
    else if ((action >= StationAction::BuyShip || acceptHunt(action) || abandonHunt(action) ||
        equipmentPurchase(action)) && manifest != Cargo{}) return Result::Invalid;
    const auto rounds = abandonHunt(action) ? 0u : batches * PulseBatch;
    if (sequence <= profile.revision) return Result::Duplicate;
    if (sequence != profile.revision + 1 || sequence > ProfileLimit) return Result::OutOfSequence;
    if (!visit.alive) return Result::Dead;
    switch (action)
    {
    case StationAction::FitCopy:
    {
        if (!visit.canService(ship)) return Result::OutOfService;
        const auto item = Engineering::Item::read(manifest);
        if (!item.owned(profile)) return Result::CopyChanged;
        const bool weapon = Engineering::laser(item.model);
        const auto outcome = ShipyardDetail::changeSlot(profile, weapon, manifest[5],
            weapon ? item.model : Engineering::generator(item.model), item.grade);
        if (outcome != ShipyardResult::Ok) return yardResult(outcome, weapon);
        break;
    }
    case StationAction::Engineer:
    {
        const auto item = Engineering::Item::read(manifest);
        Engineering::Bill bill;
        using E = Engineering::Result;
        switch (Engineering::review(profile, item, manifest[5], bill))
        {
        case E::Changed: return Result::CopyChanged;
        case E::Locked: return Result::PathLocked;
        case E::Maximum: return Result::GradeMax;
        case E::Survey: return Result::NeedSurveys;
        case E::Credits: return Result::InsufficientCredits;
        case E::Stock: return Result::NeedStock;
        case E::Ok: break;
        }
        profile.credits -= bill.credits;
        for (unsigned i = 0; i < bill.stock.size(); ++i) profile.foundry.stock[i] -= bill.stock[i];
        item.replace(profile, manifest[5]);
        break;
    }
    case StationAction::DeliverStory:
    case StationAction::SkipFoothold:
    case StationAction::SkipGroundwork:
    {
        auto book = profile.ledger();
        const auto outcome = action == StationAction::DeliverStory ?
            book.deliver(int(ship.map), ship, visit.secondsSinceHit) :
            book.skip(action == StationAction::SkipFoothold ? 0 : 1);
        switch (outcome)
        {
        case Campaign::Result::Ok: break;
        case Campaign::Result::WalletFull: return Result::WalletFull;
        case Campaign::Result::OutOfService: return Result::OutOfService;
        case Campaign::Result::NeedCargo: return Result::NeedCargo;
        case Campaign::Result::NeedFoundry: return Result::CatchingUp;
        default: return Result::StoryChanged;
        }
        break;
    }
    case StationAction::SellAll:
    case StationAction::SellAmount:
    case StationAction::SellResource:
    {
        Cargo sold{};
        if (action == StationAction::SellAll)
        {
            if (manifest != Cargo{}) return Result::Invalid;
            sold = profile.cargo;
        }
        else
        {
            const auto i = cargoSelection(action, manifest);
            if (batches != 1 || i == manifest.size()) return Result::Invalid;
            sold[i] = action == StationAction::SellResource ? profile.cargo[i] : manifest[i];
            if (!sold[i] || sold[i] > profile.cargo[i]) return Result::NeedCargo;
        }
        const auto value = cargoValue(sold);
        if (!value) return Result::Empty;
        if (value > ProfileLimit - profile.credits) return Result::WalletFull;
        profile.credits += std::uint32_t(value);
        for (std::size_t i = 0; i < sold.size(); ++i) profile.cargo[i] -= sold[i];
        break;
    }
    case StationAction::Refine:
    {
        const auto i = cargoSelection(action, manifest);
        if (batches != 1 || i == manifest.size() || manifest[i] > MaxRefineOrder) return Result::Invalid;
        if (shipRecipe(i) == Cargo{}) return Result::NoRecipe;
        const RefiningPlan plan(profile.cargo, i, manifest[i]);
        if (!plan.possible) return Result::NeedIngredients;
        for (std::size_t j = 0; j < plan.consumed.size(); ++j) profile.cargo[j] -= plan.consumed[j];
        profile.cargo[i] += manifest[i];
        break;
    }
    case StationAction::FitTern:
    {
        if (!visit.canService(ship)) return Result::OutOfService;
        const auto fit = shipLoadout(profile, profile.yard.active);
        const auto end = fit.lasers.begin() + ShipCatalog[profile.yard.active].lasers;
        const auto slot = std::find(fit.lasers.begin(), end, 0u);
        if (slot == end) return Result::SlotsFull;
        const auto outcome = fitLaser(profile, 1, std::uint32_t(slot - fit.lasers.begin()));
        if (outcome != ShipyardResult::Ok) return yardResult(outcome, true);
        break;
    }
    case StationAction::BuyPulse:
        if (profile.credits < PulsePrice * batches) return Result::InsufficientCredits;
        if (profile.ammo > ProfileLimit - rounds) return Result::AmmoFull;
        profile.credits -= PulsePrice * batches;
        profile.ammo += rounds;
        break;
    case StationAction::BuyPulseII:
    case StationAction::BuyPulseIII:
    case StationAction::BuyKiteI:
    case StationAction::BuyKiteII:
    case StationAction::BuyKiteIII:
    case StationAction::BuyKiteIV:
    case StationAction::BuyRookS:
    case StationAction::BuyRookH:
    {
        const auto i = std::uint32_t(action) - std::uint32_t(StationAction::BuyPulseII);
        auto& store = i < 2 ? profile.arms.pulse[i] : profile.arms.rockets[i - 2];
        // The largest order costs 2.5 billion. Compare in 64 bits before narrowing.
        const auto price = std::uint64_t(batches) * (i < 2 ? Armory::BatchPrices[i] : RocketCatalog[i - 2].price);
        if (profile.credits < price) return Result::InsufficientCredits;
        if (store > ProfileLimit - rounds) return Result::AmmoFull;
        profile.credits -= std::uint32_t(price);
        store += rounds;
        break;
    }
    case StationAction::BuyRackI:
    case StationAction::BuyRackII:
    {
        const int i = action == StationAction::BuyRackI ? 0 : 1;
        const auto price = Armory::RackPrices[i];
        if (profile.credits < price) return Result::InsufficientCredits;
        profile.credits -= price;
        ++profile.arms.owned[i];
        break;
    }
    case StationAction::FitRackI:
    case StationAction::FitRackII:
    {
        if (!visit.canService(ship)) return Result::OutOfService;
        const auto model = action == StationAction::FitRackI ? 1u : 2u;
        if (profile.arms.fitted == model) return Result::RackFitted;
        if (!storedRack(profile, model)) return Result::MissingRack;
        if (profile.arms.fitted) return Result::SlotOccupied;
        profile.arms.fitted = model;
        break;
    }
    case StationAction::StoreRack:
        if (!visit.canService(ship)) return Result::OutOfService;
        if (!profile.arms.fitted) return Result::EmptySlot;
        profile.arms.fitted = 0;
        break;
    case StationAction::BuyMenderI:
    case StationAction::BuyMenderII:
    case StationAction::BuyWatchdog:
    {
        const auto i = std::uint32_t(action) - std::uint32_t(StationAction::BuyMenderI);
        if (profile.credits < RepairKit::Price[i]) return Result::InsufficientCredits;
        profile.credits -= RepairKit::Price[i];
        ++profile.kit.owned[i];
        break;
    }
    case StationAction::FitMenderI:
    case StationAction::FitMenderII:
    case StationAction::StoreMender:
    {
        if (!visit.canService(ship)) return Result::OutOfService;
        const auto model = action == StationAction::StoreMender ? 0u :
            (action == StationAction::FitMenderI ? 1u : 2u);
        if (model == profile.kit.model) return model ? Result::ExtraFitted : Result::MissingExtra;
        if (model && !storedExtra(profile, model - 1)) return Result::MissingExtra;
        auto& fit = profile.utilities.hulls[profile.yard.active];
        if (model && !fit.install(Utilities::Robot, ShipCatalog[profile.yard.active].extras,
            profile.kit.model, profile.kit.controller)) return Result::SlotOccupied;
        if (!model) fit.remove(Utilities::Robot);
        profile.kit.model = model;
        break;
    }
    case StationAction::FitWatchdog:
    case StationAction::StoreWatchdog:
    {
        if (!visit.canService(ship)) return Result::OutOfService;
        if (action == StationAction::FitWatchdog)
        {
            const auto result = fitController(profile, 2);
            if (result != Result::Ok) return result;
        }
        else
        {
            if (!profile.kit.controller) return Result::MissingExtra;
            storeControllers(profile, Utilities::Watchdog);
            profile.utilities.hulls[profile.yard.active].remove(Utilities::Watchdog);
        }
        break;
    }
    case StationAction::EnableWatchdog:
    case StationAction::DisableWatchdog:
        if (!profile.kit.controller) return Result::MissingExtra;
        profile.kit.enabled = action == StationAction::EnableWatchdog;
        break;
    case StationAction::Dispatch:
    case StationAction::Express:
    {
        auto& lab = profile.foundry;
        if (!lab.started() || lab.lastUtc != utc) return Result::CatchingUp;
        if (profile.shipment.sequence) return Result::InTransit;
        const auto units = cargoUnits(manifest);
        if (!units) return Result::NoManifest;
        for (std::size_t i = 0; i < manifest.size(); ++i)
            if (manifest[i] > lab.stock[i]) return Result::NeedStock;
        if (units + cargoUnits(profile.cargo) > shipHold(profile)) return Result::NoSpace;
        if (!lab.power().admitted[FoundryBalance::Transport]) return Result::NoTransport;
        const bool express = action == StationAction::Express;
        const auto fee = express ? Shipment::Fee : 0u;
        if (profile.credits < fee) return Result::InsufficientCredits;
        const auto delay = express ? 0u : Shipment::duration(std::uint32_t(units), profile.premium != 0);
        if (utc > UINT32_MAX - delay) return Result::Invalid;
        profile.credits -= fee;
        for (std::size_t i = 0; i < manifest.size(); ++i) lab.stock[i] -= manifest[i];
        profile.shipment = {manifest, sequence, utc, utc + delay};
        profile.yard.recipient = profile.yard.active;
        if (express) deliverShipment(profile);
        break;
    }
    case StationAction::FinishShipment:
        if (!profile.shipment.sequence) return Result::NoShipment;
        if (profile.credits < Shipment::Fee) return Result::InsufficientCredits;
        profile.credits -= Shipment::Fee;
        deliverShipment(profile);
        break;
    default:
    {
        if (utilityOrder(action))
        {
            const auto outcome = utilityTransaction(profile, action, visit.canService(ship));
            if (outcome != Result::Ok) return outcome;
            break;
        }
        if (acceptHunt(action) || abandonHunt(action))
        {
            switch (Hunts::transact(profile, action, sequence, batches))
            {
            case Hunts::Result::Active: return Result::HuntActive;
            case Hunts::Result::Full: return Result::HuntsFull;
            case Hunts::Result::Missing: return Result::NoHunt;
            case Hunts::Result::Changed: return Result::HuntChanged;
            case Hunts::Result::Ok: break;
            }
            break;
        }
        if (jobOrder(action))
        {
            const bool atStation = !ship.map && !ship.rescue && visit.canService(ship);
            switch (RollCall::transact(profile.jobs, action, atStation, profile.credits, profile.points))
            {
            case RollCall::Result::Changed: return Result::JobChanged;
            case RollCall::Result::NeedStation: return Result::OutOfService;
            case RollCall::Result::NoRoom: return Result::RewardFull;
            case RollCall::Result::Ok: break;
            }
            break;
        }
        if (action >= StationAction::ApplyBoost && action <= StationAction::LastBoost)
        {
            const auto i = cargoSelection(action, manifest);
            if (batches != 1 || i == manifest.size() || manifest[i] > MaxRefineOrder) return Result::Invalid;
            const auto group = (std::uint32_t(action) - std::uint32_t(StationAction::ApplyBoost)) % BoostCount;
            if (!boostPercent(group, i)) return Result::IncompatibleBoost;
            if (manifest[i] > profile.cargo[i]) return Result::NeedCargo;
            auto& current = profile.boosts.groups[group];
            const bool replace = current.remaining && current.resource != i;
            if (replace && action < StationAction::ReplaceBoost) return Result::ConfirmBoost;
            const auto added = manifest[i] * boostUnits(group);
            if (!replace && current.remaining > ProfileLimit - added) return Result::ReserveFull;
            if (replace) current = {};
            current.resource = std::uint32_t(i);
            current.remaining += added;
            profile.cargo[i] -= manifest[i];
            break;
        }
        if (action >= StationAction::BuyShip && action < StationAction::FitMoreLasers)
        {
            const bool purchase = action < StationAction::SwitchShip;
            if (!purchase && !visit.canService(ship)) return Result::OutOfService;
            const auto model = std::uint32_t(action) - std::uint32_t(purchase ? StationAction::BuyShip : StationAction::SwitchShip);
            const auto outcome = purchase ? buyShip(profile, model) : switchShip(profile, model);
            if (outcome != ShipyardResult::Ok) return yardResult(outcome);
            break;
        }
        if ((action >= StationAction::FitLaser && action <= StationAction::LastLaser) ||
            (action >= StationAction::FitGenerator && action <= StationAction::LastGenerator) ||
            (action >= StationAction::FitMoreLasers && action <= StationAction::LastShipyard))
        {
            if (!visit.canService(ship)) return Result::OutOfService;
            const auto outcome = changeFitting(profile, action);
            if (outcome != Result::Ok) return outcome;
            break;
        }
        if (action == StationAction::BuyTern || (action >= StationAction::BuyLaser && action < StationAction::FitLaser))
        {
            const auto model = action == StationAction::BuyTern ? 0u :
                std::uint32_t(action) - std::uint32_t(StationAction::BuyLaser);
            const auto price = LaserCatalog[model].price;
            if (!price) return Result::RewardLaser;
            auto& owned = model ? profile.bay.owned[model - 1] : profile.owned;
            const auto bill = Equipment::quote(price, batches, profile.credits);
            if (!bill.total || batches > Equipment::capacity(!model) - owned) return Result::Invalid;
            if (!bill.affordable()) return Result::InsufficientCredits;
            profile.credits = bill.remaining;
            owned += batches;
            break;
        }
        if (action >= StationAction::BuyGenerator && action < StationAction::FitGenerator)
        {
            const auto outcome = profile.generators.buy(std::uint32_t(action) - std::uint32_t(StationAction::BuyGenerator),
                profile.credits, true, batches);
            if (outcome == GeneratorResult::Unavailable) return Result::UnavailableGenerator;
            if (outcome == GeneratorResult::InsufficientCredits) return Result::InsufficientCredits;
            if (outcome != GeneratorResult::Ok) return Result::Invalid;
            break;
        }
        if (action >= StationAction::Learn && action <= StationAction::ResetSkills)
        {
            if (action == StationAction::ResetSkills && profile.skills.spent() &&
                profile.credits >= profile.skills.price())
            {
                if (!canResetCargo(profile)) return Result::HoldFull;
                if (cargoUnits(profile.shipment.manifest) > shipHold(profile.yard.recipient, Research{},
                    profile.utilities.hulls[profile.yard.recipient].fitted & Utilities::Hold)) return Result::InTransit;
            }
            const auto outcome = action == StationAction::ResetSkills ?
                profile.skills.reset(profile.points, profile.credits, profile.cargo,
                    shipHold(profile.yard.active, Research{}, profile.utilities.hulls[profile.yard.active].fitted & Utilities::Hold)) :
                profile.skills.learn(std::uint32_t(action) - std::uint32_t(StationAction::Learn),
                    profile.points, profile.foundry.stock);
            switch (outcome)
            {
            case ResearchResult::Ok: break;
            case ResearchResult::MaxLevel: return Result::SkillMax;
            case ResearchResult::Locked: return Result::SkillLocked;
            case ResearchResult::Full: return Result::ResearchCap;
            case ResearchResult::NeedPoint: return Result::NeedPoint;
            case ResearchResult::NeedStock: return Result::NeedStock;
            case ResearchResult::Empty: return Result::NoSkills;
            case ResearchResult::Expensive: return Result::InsufficientCredits;
            case ResearchResult::HoldFull: return Result::HoldFull;
            default: return Result::Invalid;
            }
            break;
        }
        if (!utc) return Result::Invalid;
        FoundryResult outcome;
        if (collectorOrder(action))
        {
            const auto offset = std::uint32_t(action) - std::uint32_t(StationAction::BuyCreditRobot);
            const auto kind = offset < 3 ? RobotKind::Credit : RobotKind::Advanced;
            outcome = profile.foundry.buyRobots(FoundryBalance::CinderCollector + offset % 3,
                kind, batches, profile.credits, utc);
        }
        else
        {
            if (action < StationAction::Build || action > StationAction::LastModule) return Result::Invalid;
            constexpr FoundryAction actions[] = {FoundryAction::Upgrade, FoundryAction::Instant,
                FoundryAction::Rush, FoundryAction::Cancel, FoundryAction::Enable, FoundryAction::Disable};
            const auto offset = std::uint32_t(action) - std::uint32_t(StationAction::Build);
            outcome = profile.foundry.command(actions[offset / 12], offset % 12, profile.credits, utc);
        }
        switch (outcome)
        {
        case FoundryResult::Ok: break;
        case FoundryResult::QueueFull: return Result::QueueFull;
        case FoundryResult::CatchingUp: return Result::CatchingUp;
        case FoundryResult::Fixed: return Result::FixedModule;
        case FoundryResult::Busy: return Result::Building;
        case FoundryResult::MaxLevel: return Result::MaxLevel;
        case FoundryResult::NeedBasic: return Result::NeedBasic;
        case FoundryResult::NeedOre: return Result::NeedOre;
        case FoundryResult::NeedCredits: return Result::InsufficientCredits;
        case FoundryResult::NoJob: return Result::NoJob;
        case FoundryResult::Unbuilt: return Result::Unbuilt;
        default: return Result::Invalid;
        }
        break;
    }
    }
    profile.ledger().afterStation(action);
    Hunts::settle(profile);
    profile.revision = sequence;
    return Result::Ok;
}

enum class ProfileKind : std::uint32_t { Offline = 1, Server = 2 };

namespace StationStorage
{
// Fixed little-endian records on both x86-64 targets. FNV-1a detects accidental
// damage. This is a private authority file, never a client-supplied credential.
inline std::uint32_t digestBytes(const unsigned char* bytes, size_t count)
{
    std::uint32_t hash = 2166136261u;
    for (size_t i = 0; i < count; ++i) hash = (hash ^ bytes[i]) * 16777619u;
    return hash;
}

struct Record
{
    std::uint32_t magic = 0x50524244, version = 22; // DBRP
    ProfileKind kind;
    StationProfile profile;
    std::uint32_t checksum = 0;

    std::uint32_t digest() const
    {
        auto bytes = reinterpret_cast<const unsigned char*>(this);
        return digestBytes(bytes, sizeof(Record) - sizeof(checksum));
    }
};
static_assert(sizeof(StationProfile) == 5516 && sizeof(Record) == 5532);
static_assert(offsetof(Record, profile) + offsetof(StationProfile, hunt) == 64);

using Result = StationResult;
static_assert(offsetof(Record, profile) + offsetof(StationProfile, arms) == 88);
static_assert(offsetof(Record, profile) + offsetof(StationProfile, foundry) == 136);
static_assert(offsetof(Record, profile) + offsetof(StationProfile, foundry) + offsetof(Foundry, robots) == 296);
static_assert(offsetof(Record, profile) + offsetof(StationProfile, skills) == 476);
static_assert(offsetof(Record, profile) + offsetof(StationProfile, kit) == 488);
static_assert(offsetof(Record, profile) + offsetof(StationProfile, generators) == 512);
static_assert(offsetof(Record, profile) + offsetof(StationProfile, bay) == 592);
static_assert(offsetof(Record, profile) + offsetof(StationProfile, shipment) == 624);
static_assert(offsetof(Record, profile) + offsetof(StationProfile, boosts) == 668);
static_assert(offsetof(Record, profile) + offsetof(StationProfile, yard) == 716);
static_assert(offsetof(Record, profile) + offsetof(StationProfile, campaign) == 3400);
static_assert(offsetof(Record, profile) + offsetof(StationProfile, jobs) == 3404);
static_assert(offsetof(Record, profile) + offsetof(StationProfile, gates) == 3412);
static_assert(offsetof(Record, profile) + offsetof(StationProfile, hunts) == 3448);
static_assert(offsetof(Record, profile) + offsetof(StationProfile, expedition) == 3500);
static_assert(offsetof(Record, profile) + offsetof(StationProfile, engineering) == 3552);
static_assert(offsetof(Record, profile) + offsetof(StationProfile, utilities) == 5432);
static_assert(offsetof(Record, profile) + offsetof(StationProfile, premium) == 5496);
static_assert(offsetof(Record, profile) + offsetof(StationProfile, controllers) == 5500);
static_assert(offsetof(Record, checksum) == 5528);
// Verify old records at their exact length before extending them in memory.
// V1 ended at cargo, v2 at research points and v3 at the armory. V4 added industry, v5 research and v6 repair gear.
inline Result decode(const unsigned char* data, size_t count, Record& record)
{
    if (count == sizeof(Record))
    {
        std::memcpy(&record, data, count);
        return Result::Ok;
    }
    constexpr std::size_t lengths[] = {0, 56, 80, 128, 288, 300, 324, 404, 436, 492, 672, 720, 3404, 3408, 3416, 3452, 3504, 3552, 3556, 5436, 5500, 5504};
    if (count < lengths[1] || count >= sizeof(Record)) return Result::Corrupt;
    std::uint32_t checksum;
    const auto payload = count - sizeof(checksum);
    std::memcpy(&checksum, data + payload, sizeof(checksum));
    if (checksum != digestBytes(data, payload)) return Result::Corrupt;
    record = {};
    // v1 through v8 stored five resources. v9 added three more and a
    // shipment. Leave the v10 collector slots empty for all older pilots.
    auto* dest = reinterpret_cast<unsigned char*>(&record);
    std::memcpy(dest, data, 52);
    if (!record.version || record.version >= sizeof(lengths) / sizeof(lengths[0]) ||
        count != lengths[record.version]) return Result::Corrupt;
    auto upgrade = [&]()
    {
        // Before v21 only full-length trips could be on disk.
        const auto& job = record.profile.shipment;
        if (record.version < 21 && job.sequence && job.arrival - job.departure != Shipment::duration(std::uint32_t(cargoUnits(job.manifest))))
            return Result::Corrupt;
        record.version = Record{}.version;
        record.checksum = record.digest();
        return Result::Ok;
    };
    if (record.version >= 10)
    {
        // Versions 10 through 21 are unchanged prefixes. Fittings survive and spares default to purchase settings.
        std::memcpy(dest, data, payload);
        return upgrade();
    }
    const std::size_t cargoEnd = record.version < 9 ? 52 : 64;
    if (cargoEnd == 64) std::memcpy(dest + 52, data + 52, 12);
    const std::size_t afterLab = cargoEnd + (296 - 64);
    std::memcpy(dest + 64, data + cargoEnd, (std::min)(afterLab, payload) - cargoEnd);
    if (payload > afterLab) std::memcpy(dest + 476, data + afterLab, payload - afterLab);
    auto& p = record.profile;
    if (record.version < 9 && cargoUnits(p.cargo) > p.skills.hold()) return Result::Corrupt;
    if (record.version < 8)
    {
        if (!p.fitted || p.fitted > WaymarkSlots) return Result::Corrupt;
        for (std::size_t i = 0; i < p.bay.slots.size(); ++i) p.bay.slots[i] = i < p.fitted ? 1u : 0u;
    }
    return upgrade();
}
#ifdef _WIN32
inline std::wstring widePath(const char* path)
{
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, nullptr, 0);
    if (!size) return {};
    std::wstring wide(size, L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide.data(), size)) return {};
    wide.pop_back();
    return wide;
}

// An indexer can temporarily hold the profile without delete sharing.
// Bound retries to 14 ms and never replace a file we could not validate.
template<class Attempt>
inline bool retrySharing(Attempt attempt)
{
    for (int i = 0; ; ++i)
    {
        if (attempt()) return true;
        const DWORD error = GetLastError();
        if (i == 3 || (error != ERROR_SHARING_VIOLATION && error != ERROR_ACCESS_DENIED)) return false;
        ::Sleep(2u << i);
    }
}

inline Result readRecord(const char* path, Record& record)
{
    const auto wide = widePath(path);
    if (wide.empty()) return Result::IoError;
    HANDLE file = INVALID_HANDLE_VALUE;
    if (!retrySharing([&]()
    {
        file = CreateFileW(wide.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        return file != INVALID_HANDLE_VALUE;
    })) return GetLastError() == ERROR_FILE_NOT_FOUND ? Result::Missing : Result::IoError;
    DWORD count = 0;
    unsigned char data[sizeof(record) + 1];
    const bool ok = ReadFile(file, data, sizeof(data), &count, nullptr) != 0;
    CloseHandle(file);
    if (!ok) return Result::IoError;
    return decode(data, count, record);
}

inline Result publish(const char* path, const Record& record, bool replace)
{
    const auto wide = widePath(path);
    if (wide.empty()) return Result::IoError;
    const auto temp = wide + L".tmp." + std::to_wstring(GetCurrentProcessId()) +
        L"." + std::to_wstring(GetTickCount64());
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return Result::IoError;
    DWORD count = 0;
    const bool written = WriteFile(file, &record, sizeof(record), &count, nullptr) &&
        count == sizeof(record) && FlushFileBuffers(file);
    if (CloseHandle(file) && written && retrySharing([&]()
    {
        return MoveFileExW(temp.c_str(), wide.c_str(),
            MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0)) != 0;
    })) return Result::Ok;
    DeleteFileW(temp.c_str());
    return Result::IoError;
}
#else
inline Result readRecord(const char* path, Record& record)
{
    FILE* file = std::fopen(path, "rb");
    if (!file) return errno == ENOENT ? Result::Missing : Result::IoError;
    unsigned char data[sizeof(record) + 1];
    const auto count = std::fread(data, 1, sizeof(data), file);
    const bool error = std::ferror(file) != 0;
    if (std::fclose(file) != 0 || error) return Result::IoError;
    return decode(data, count, record);
}

inline Result publish(const char* path, const Record& record, bool replace)
{
    std::string temp(path);
    const auto slash = temp.rfind('/');
    const auto parent = slash == std::string::npos ? "." : temp.substr(0, slash + 1);
    const int directory = open(parent.c_str(), O_RDONLY | O_DIRECTORY);
    if (directory < 0) return Result::IoError;
    temp += ".tmp.XXXXXX";
    const int file = mkstemp(temp.data());
    Result result = Result::IoError;
    if (file >= 0)
    {
        const bool written = write(file, &record, sizeof(record)) == ssize_t(sizeof(record)) &&
            fsync(file) == 0;
        const bool closed = close(file) == 0;
        const bool published = written && closed && (replace ?
            std::rename(temp.c_str(), path) == 0 : link(temp.c_str(), path) == 0);
        if (!published || !replace) unlink(temp.c_str());
        if (published) result = fsync(directory) == 0 ? Result::Ok : Result::DurabilityUnknown;
    }
    close(directory);
    return result;
}
#endif
}

// Supply a distinct trusted UTF-8 path per pilot and kind, in an existing
// private directory. No implicit creation, fallback, migration or reset.
struct ProfileFile
{
    const char* path;
    ProfileKind kind;

    StationResult load(StationProfile& profile) const
    {
        using Result = StationResult;
        if (!path || !*path || (kind != ProfileKind::Offline && kind != ProfileKind::Server))
            return Result::Invalid;
        StationStorage::Record record{};
        const auto result = StationStorage::readRecord(path, record);
        if (result != Result::Ok) return result;
        if (record.magic != StationStorage::Record{}.magic || record.version != StationStorage::Record{}.version ||
            record.checksum != record.digest() || !record.profile.valid() ||
            (record.kind != ProfileKind::Offline && record.kind != ProfileKind::Server))
            return Result::Corrupt;
        if (record.kind != kind) return Result::WrongKind;
        profile = record.profile;
        return Result::Ok;
    }

    StationResult create(const StationProfile& initial) const
    {
        StationProfile existing;
        const auto result = load(existing);
        if (result == StationResult::Ok) return StationResult::Stale;
        if (result != StationResult::Missing) return result;
        return save(initial, false);
    }

    // Stage combat and pickup changes on a copy too. If directory sync fails
    // after publication, keep memory consistent and suspend further writes.
    StationResult commit(StationProfile& current, const StationProfile& next) const
    {
        using Result = StationResult;
        StationProfile disk;
        const auto read = load(disk);
        if (read != Result::Ok) return read;
        if (std::memcmp(&disk, &current, sizeof(disk)) != 0) return Result::Stale;
        const auto check = checkChange(current, next);
        if (check != Result::Ok) return check;
        const auto result = save(next, true);
        if (result == Result::Ok || result == Result::DurabilityUnknown) current = next;
        return result;
    }

    // Shared by individual saves and the final pre-award combat checkpoint.
    static StationResult checkChange(const StationProfile& current, const StationProfile& next)
    {
        using Result = StationResult;
        // Entitlements are changed only by the stopped authority's operator.
        if (next.premium != current.premium) return Result::Invalid;
        if (next.shipment.sequence && next.shipment.sequence == current.shipment.sequence &&
            std::memcmp(&next.shipment, &current.shipment, sizeof(Shipment))) return Result::Invalid;
        // A stale pilot snapshot must never reopen a paid objective or
        // change the ending. One flight tick can advance several objectives.
        const auto& before = current.campaign;
        const auto& after = next.campaign;
        if (after.step < before.step || (after.step == before.step &&
            (after.progress < before.progress || after.channel != before.channel))) return Result::Invalid;
        // A flight checkpoint may advance or pay a run. Only a fresh
        // acceptance can install terms in an empty slot.
        for (int i = 0; i < Hunts::Limit; ++i)
        {
            const auto& prior = Hunts::at(current, i);
            const auto& run = Hunts::at(next, i);
            if (!run.run) continue;
            if (!prior.run)
            {
                if (run.run != next.revision || next.revision == current.revision) return Result::Invalid;
            }
            else if (run.run != prior.run || run.progress < prior.progress || run.required != prior.required ||
                run.reward != prior.reward || run.research != prior.research ||
                next.hunts.species[i] != current.hunts.species[i]) return Result::Invalid;
        }
        if (!next.expedition.contains(current.expedition)) return Result::Invalid;
        // The only shipment change outside a command is a timed delivery.
        if (next.revision == current.revision)
        {
            auto expected = current;
            if (std::memcmp(&current.shipment, &next.shipment, sizeof(Shipment)) != 0)
            {
                if (current.shipment.arrival > next.foundry.lastUtc || next.shipment.sequence ||
                    !deliverShipment(expected) || next.cargo != expected.cargo) return Result::Invalid;
            }
            // Recompute automatic supplies, including every debit. Pulse IV
            // comes from gate victories and is never bought by a controller.
            if (!next.boosts.spentFrom(current.boosts) || next.ammo > current.ammo ||
                next.arms.pulse[0] > current.arms.pulse[0] || next.arms.pulse[1] > current.arms.pulse[1])
            {
                expected.foundry = next.foundry;
                if (!Utilities::supply(expected) || std::memcmp(&expected, &next, sizeof(next))) return Result::Invalid;
            }
            if (expected.controllers != next.controllers || std::memcmp(&expected.kit, &next.kit, sizeof(RepairKit)) ||
                std::memcmp(&expected.yard, &next.yard, sizeof(Shipyard)) ||
                std::memcmp(&expected.utilities, &next.utilities, sizeof(Utilities::State)) ||
                std::memcmp(&expected.engineering, &next.engineering, sizeof(Engineering::State))) return Result::Invalid;
        }
        for (int i = 0; i < RollCall::Count; ++i)
            if (next.jobs.steps[i] < current.jobs.steps[i] ||
                (next.jobs.endings[i] != current.jobs.endings[i] &&
                    (current.jobs.endings[i] || next.revision == current.revision || !current.jobs.ready(i))))
                return Result::Invalid;
        if (next.revision < current.revision || next.revision > current.revision + 1 ||
            (next.revision == current.revision &&
                (next.owned != current.owned || next.fitted != current.fitted ||
                 next.arms.fitted != current.arms.fitted || next.arms.owned != current.arms.owned ||
                 next.skills.levels != current.skills.levels || next.skills.resets != current.skills.resets ||
                 std::memcmp(&next.kit, &current.kit, sizeof(RepairKit)) != 0 ||
                 next.generators.owned != current.generators.owned ||
                 next.generators.slots != current.generators.slots ||
                 next.bay.owned != current.bay.owned || next.bay.slots != current.bay.slots))) return Result::Invalid;
        return Result::Ok;
    }

    StationResult transact(StationProfile& current, const StationVisit& visit, const Ship& ship,
        StationAction action, std::uint32_t sequence, std::uint32_t batches = 1) const
    {
        auto next = current;
        const auto result = applyStation(next, visit, ship, action, sequence, batches);
        return result == StationResult::Ok ? commit(current, next) : result;
    }

private:
    StationResult save(const StationProfile& profile, bool replace) const
    {
        if (!profile.valid()) return StationResult::Invalid;
        StationStorage::Record record{};
        record.kind = kind;
        record.profile = profile;
        record.checksum = record.digest();
        return StationStorage::publish(path, record, replace);
    }
};
}
