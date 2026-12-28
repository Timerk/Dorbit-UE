#pragma once

// Map One authority rules. Only progression survives a reconnect. The caller
// owns identity, one writer per profile, the current ship life and the drop.
#include "FlightCore.h"
#include "Cargo.h"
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
constexpr std::uint32_t TernPrice = 10000, PulseBatch = 100, PulsePrice = 10;

struct StationProfile
{
    std::uint32_t credits = 0, ammo = 10000, owned = 1, fitted = 1, revision = 0;
    Cargo cargo{};
    SentinelHunt hunt{};
    std::uint32_t points = 0;
    Armory arms{};
    Foundry foundry{};
    Research skills{};
    RepairKit kit{};
    Generators generators{};
    LaserBay bay{};
    Shipment shipment{};
    ResourceBoosts boosts{};

    bool valid() const
    {
        return boosts.valid(revision) && generators.valid(revision) && kit.valid(revision) && skills.valid() && foundry.valid() &&
            arms.valid(revision) && credits <= ProfileLimit && ammo <= ProfileLimit && revision <= ProfileLimit &&
            bay.valid(owned, fitted, revision) &&
            shipment.valid(revision, skills.hold(), foundry.lastUtc) &&
            cargoUnits(cargo) <= (shipment.sequence ? 1u : 2u) * skills.hold() && hunt.valid(revision) && points <= 1000000;
    }
};

struct StationVisit
{
    bool docked = true, alive = true;
    double secondsSinceHit = 5.;

    bool canLaunch() const { return docked && alive; }

    bool canService(const Ship& ship) const
    {
        const Vector position{ship.x, ship.y, ship.z}, velocity{ship.vx, ship.vy, ship.vz};
        return alive && (position - Outpost01).squared() <= OutpostRadius * OutpostRadius &&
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
    IncompatibleBoost, ConfirmBoost, ReserveFull
};

inline std::uint32_t repairCost(double hull, std::uint32_t balance, double maximum = 116000.)
{
    const double missing = std::fmax(0., maximum - hull);
    return std::uint32_t(std::fmin(balance, std::ceil(missing / maximum * 14.4)));
}

// Stage on a copy when persistence is required. Only successful actions consume
// a sequence. Like station_desk.gd, trading requires life, fitting needs service.
inline StationResult applyStation(StationProfile& profile, const StationVisit& visit,
    const Ship& ship, StationAction action, std::uint32_t sequence, std::uint32_t batches = 1,
    std::uint32_t utc = 0, const Cargo& manifest = {})
{
    using Result = StationResult;
    if (!profile.valid() || sequence == 0 || !validOrderSize(action, batches)) return Result::Invalid;
    const auto rounds = batches * PulseBatch;
    if (sequence <= profile.revision) return Result::Duplicate;
    if (sequence != profile.revision + 1 || sequence > ProfileLimit) return Result::OutOfSequence;
    if (!visit.alive) return Result::Dead;
    switch (action)
    {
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
    case StationAction::BuyTern:
        if (profile.credits < TernPrice) return Result::InsufficientCredits;
        profile.credits -= TernPrice;
        ++profile.owned;
        break;
    case StationAction::FitTern:
        if (!visit.canService(ship)) return Result::OutOfService;
        if (profile.bay.installed() == WaymarkSlots) return Result::SlotsFull;
        if (profile.fitted == profile.owned) return Result::NoStoredLaser;
        for (auto& slot : profile.bay.slots)
            if (!slot) { slot = 1; break; }
        ++profile.fitted;
        break;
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
        if (!profile.arms.owned[model - 1]) return Result::MissingRack;
        if (profile.arms.fitted == model) return Result::RackFitted;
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
        if (model && !profile.kit.owned[model - 1]) return Result::MissingExtra;
        if (model == profile.kit.model) return model ? Result::ExtraFitted : Result::MissingExtra;
        if (model && profile.kit.model) return Result::SlotOccupied;
        profile.kit.model = model;
        break;
    }
    case StationAction::FitWatchdog:
    case StationAction::StoreWatchdog:
    {
        if (!visit.canService(ship)) return Result::OutOfService;
        const auto fit = action == StationAction::FitWatchdog;
        if (!profile.kit.owned[2]) return Result::MissingExtra;
        if (fit == bool(profile.kit.controller)) return fit ? Result::ExtraFitted : Result::MissingExtra;
        profile.kit.controller = fit;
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
        if (units + cargoUnits(profile.cargo) > profile.skills.hold()) return Result::NoSpace;
        if (!lab.power().admitted[FoundryBalance::Transport]) return Result::NoTransport;
        const bool express = action == StationAction::Express;
        const auto fee = express ? Shipment::Fee : 0u;
        if (profile.credits < fee) return Result::InsufficientCredits;
        const auto delay = express ? 0u : Shipment::duration(std::uint32_t(units));
        if (utc > UINT32_MAX - delay) return Result::Invalid;
        profile.credits -= fee;
        for (std::size_t i = 0; i < manifest.size(); ++i) lab.stock[i] -= manifest[i];
        profile.shipment = {manifest, sequence, utc, utc + delay};
        if (express) profile.shipment.deliver(profile.cargo);
        break;
    }
    case StationAction::FinishShipment:
        if (!profile.shipment.sequence) return Result::NoShipment;
        if (profile.credits < Shipment::Fee) return Result::InsufficientCredits;
        profile.credits -= Shipment::Fee;
        profile.shipment.deliver(profile.cargo);
        break;
    case StationAction::AcceptHunt:
        if (profile.hunt.run) return Result::HuntActive;
        profile.hunt = {sequence, 0, 2, 4500, 2};
        break;
    case StationAction::AbandonHunt:
        // Exactly the next revision is required above, so a delayed abandon
        // cannot clear another run accepted in a later revision.
        if (!profile.hunt.run) return Result::NoHunt;
        profile.hunt = {};
        break;
    default:
    {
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
        if (action >= StationAction::BuyLaser && action <= StationAction::LastLaser)
        {
            auto& bay = profile.bay;
            const auto code = std::uint32_t(action);
            if (action < StationAction::FitLaser)
            {
                const auto model = code - std::uint32_t(StationAction::BuyLaser);
                const auto price = LaserCatalog[model].price;
                if (!price) return Result::RewardLaser;
                if (profile.credits < price) return Result::InsufficientCredits;
                profile.credits -= price;
                if (!model) ++profile.owned;
                else ++bay.owned[model - 1];
                break;
            }
            if (!visit.canService(ship)) return Result::OutOfService;
            if (action >= StationAction::StoreLaser)
            {
                auto& slot = bay.slots[code - std::uint32_t(StationAction::StoreLaser)];
                if (!slot) return Result::EmptySlot;
                if (slot == 1) --profile.fitted;
                slot = 0;
                break;
            }
            const auto choice = code - std::uint32_t(StationAction::FitLaser);
            const auto model = choice % 5 + 1;
            auto& slot = bay.slots[choice / 5];
            if (slot) return Result::SlotOccupied;
            const auto total = model == 1 ? profile.owned : bay.owned[model - 2];
            if (bay.count(model) >= total) return Result::NoStoredLaser;
            if (model == 1) ++profile.fitted;
            slot = model;
            break;
        }
        if (action >= StationAction::BuyGenerator && action <= StationAction::LastGenerator)
        {
            auto& equipment = profile.generators;
            const auto code = std::uint32_t(action);
            GeneratorResult outcome;
            if (action < StationAction::FitGenerator)
                outcome = equipment.buy(code - std::uint32_t(StationAction::BuyGenerator), profile.credits);
            else
            {
                if (!visit.canService(ship)) return Result::OutOfService;
                if (action >= StationAction::StoreGenerator)
                    outcome = equipment.store(code - std::uint32_t(StationAction::StoreGenerator));
                else
                {
                    const auto choice = code - std::uint32_t(StationAction::FitGenerator);
                    const auto slot = choice / GeneratorCatalog.size();
                    if (equipment.slots[slot] != Generators::Empty) return Result::SlotOccupied;
                    outcome = equipment.fit(choice % GeneratorCatalog.size(), slot);
                }
            }
            switch (outcome)
            {
            case GeneratorResult::Ok: break;
            case GeneratorResult::Unavailable: return Result::UnavailableGenerator;
            case GeneratorResult::InsufficientCredits: return Result::InsufficientCredits;
            case GeneratorResult::NoStored: return Result::NoGenerator;
            case GeneratorResult::AlreadyFitted: return Result::SlotOccupied;
            case GeneratorResult::Empty: return Result::EmptySlot;
            default: return Result::Invalid;
            }
            break;
        }
        if (action >= StationAction::Learn && action <= StationAction::ResetSkills)
        {
            if (action == StationAction::ResetSkills && profile.skills.spent() &&
                profile.credits >= profile.skills.price() && cargoUnits(profile.cargo) <= WaymarkHold &&
                cargoUnits(profile.shipment.manifest) > WaymarkHold) return Result::InTransit;
            const auto outcome = action == StationAction::ResetSkills ?
                profile.skills.reset(profile.points, profile.credits, profile.cargo) :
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
    profile.hunt.settle(profile.credits, profile.points);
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
    std::uint32_t magic = 0x50524244, version = 11; // DBRP
    ProfileKind kind;
    StationProfile profile;
    std::uint32_t checksum = 0;

    std::uint32_t digest() const
    {
        auto bytes = reinterpret_cast<const unsigned char*>(this);
        return digestBytes(bytes, sizeof(Record) - sizeof(checksum));
    }
};
static_assert(sizeof(StationProfile) == 704 && sizeof(Record) == 720);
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
// Verify old records at their exact length before extending them in memory.
// V1 ended at cargo, v2 at research points and v3 at the armory. V4 added industry, v5 research and v6 repair gear.
inline Result decode(const unsigned char* data, size_t count, Record& record)
{
    if (count == sizeof(Record))
    {
        std::memcpy(&record, data, count);
        return Result::Ok;
    }
    constexpr std::size_t lengths[] = {0, 56, 80, 128, 288, 300, 324, 404, 436, 492, 672};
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
    if (record.version == 10)
    {
        // The entire v10 payload is an unchanged prefix of v11.
        std::memcpy(dest, data, payload);
        record.version = Record{}.version;
        record.checksum = record.digest();
        return Result::Ok;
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
    record.version = Record{}.version;
    record.checksum = record.digest();
    return Result::Ok;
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
        // The only shipment change outside a command is a timed delivery.
        if (next.revision == current.revision &&
            std::memcmp(&current.shipment, &next.shipment, sizeof(Shipment)) != 0)
        {
            auto expected = current.cargo;
            auto due = current.shipment;
            if (!due.sequence || due.arrival > next.foundry.lastUtc || next.shipment.sequence)
                return Result::Invalid;
            due.deliver(expected);
            if (next.cargo != expected) return Result::Invalid;
        }
        if (next.revision < current.revision || next.revision > current.revision + 1 ||
            (next.revision == current.revision &&
                (!next.boosts.spentFrom(current.boosts) || next.owned != current.owned || next.fitted != current.fitted ||
                 next.arms.fitted != current.arms.fitted || next.arms.owned != current.arms.owned ||
                 next.skills.levels != current.skills.levels || next.skills.resets != current.skills.resets ||
                 std::memcmp(&next.kit, &current.kit, sizeof(RepairKit)) != 0 ||
                 next.generators.owned != current.generators.owned ||
                 next.generators.slots != current.generators.slots ||
                 next.bay.owned != current.bay.owned || next.bay.slots != current.bay.slots))) return Result::Invalid;
        const auto result = save(next, true);
        if (result == Result::Ok || result == Result::DurabilityUnknown) current = next;
        return result;
    }

    StationResult transact(StationProfile& current, const StationVisit& visit, const Ship& ship,
        StationAction action, std::uint32_t sequence) const
    {
        auto next = current;
        const auto result = applyStation(next, visit, ship, action, sequence);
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
