// Portable authority checks. No platform server, assets or engine required.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include <cassert>
#include <chrono>
#include <fstream>

namespace
{
using namespace DorbitFlight;
namespace U = Utilities;
using A = StationAction;
using R = StationResult;
using namespace FoundryBalance;

void order(StationProfile& p, A action, R expected = R::Ok, Ship ship = {})
{
    const auto before = p;
    assert(applyStation(p, {}, ship, action, p.revision + 1, 1, 800) == expected);
    if (expected != R::Ok) assert(!std::memcmp(&before, &p, sizeof(p)));
    assert(p.valid());
}

StationProfile shop()
{
    StationProfile p;
    assert(p.foundry.advance(800));
    order(p, A::BuyUtility, R::InsufficientCredits);
    p.credits = 10000000;
    for (unsigned i = 0; i < 4; ++i)
    {
        const auto buy = A(unsigned(A::BuyUtility) + i);
        order(p, buy);
        assert(storedExtra(p, i + 3) == 1);
        assert(applyStation(p, {}, {}, buy, p.revision) == R::Duplicate);
    }
    assert(p.credits == 5400000);
    return p;
}

void fitting()
{
    auto p = shop();
    const auto& fit = p.utilities.hulls[Waymark];
    order(p, A::EnableAmmo, R::MissingExtra);
    order(p, A::SelectPulseIII, R::MissingExtra);
    order(p, A::EnableBoost, R::MissingExtra);
    Ship away;
    away.x = 30000;
    order(p, A(585), R::OutOfService, away);
    order(p, A(585)); // Junction
    order(p, A(585), R::ExtraFitted);
    order(p, A::BuyMenderI);
    order(p, A::FitMenderI);
    order(p, A::BuyWatchdog);
    order(p, A::FitWatchdog);
    order(p, A::FitUtility);
    assert(fit.expanded == (U::Watchdog | U::Hold) && shipHold(p) == 800);
    order(p, A(586), R::SlotOccupied);
    order(p, A::StoreMender); // Base slot now free. No implicit reassignment.
    p.cargo[0] = 401;
    order(p, A::StoreUtility, R::HoldFull);
    order(p, A(589), R::HoldFull);
    p.cargo = {};
    p.shipment = {{800}, p.revision, 800, 2400};
    order(p, A(589), R::InTransit);
    order(p, A::StoreUtility, R::InTransit);
    order(p, A::BuyShip);
    order(p, A::SwitchShip);
    assert(shipHold(p) == 100 && shipStats(p, Waymark).hold == 800);
    order(p, A::FitUtility, R::MissingExtra);
    order(p, A::FinishShipment);
    assert(p.yard.parked[Waymark].cargo[0] == 800);
    p.skills.levels[unsigned(Skill::Compression)] = 5;
    assert(shipHold(p, Waymark) == 1000 && shipHold(p) == 125);
    order(p, A::ResetSkills);
    order(p, A(284));
    order(p, A::SellAll);
    order(p, A(589));
    assert(!p.kit.controller && !fit.fitted && !fit.expanded && shipHold(p) == 400);
    assert(storedExtra(p, 2) && storedExtra(p, 3) && storedExtra(p, 4));
    order(p, A(586));
    order(p, A(587));
    order(p, A::EnableAmmo, R::Ok, away);
    order(p, A::SelectPulseIII, R::Ok, away);
    order(p, A::EnableBoost, R::Ok, away);
    order(p, A::SwitchShip);
    assert(!U::supply(p));
    order(p, A(586), R::MissingExtra);
    order(p, A(582)); // Spare for the Pinhole
    order(p, A(586));
    assert(!p.utilities.hulls[0].enabled && !p.utilities.hulls[0].pulse);
    order(p, A::FitMenderI, R::SlotOccupied);
    order(p, A(284));
    assert(fit.enabled == (U::Ammo | U::Boost) && fit.pulse == 2);
    order(p, A(590));
    order(p, A(591));
    assert(!fit.enabled && !fit.pulse);
    order(p, A(585));
    order(p, A::FitWatchdog);
    order(p, A::FitMenderI);
    order(p, A(586));
    order(p, A::EnableAmmo);
    order(p, A(589));
    assert(!fit.enabled && !fit.fitted && p.kit.controller && !p.kit.model);
}

void controllers()
{
    auto p = shop();
    // Two copies. Put a spending controller and a disabled Watchdog in
    // Junction slots, leaving the spare Quartermaster untouched.
    for (auto action : {582u, 585u, 587u, 595u, 586u, 593u, 598u, 108u, 111u, 115u})
        order(p, A(action));
    auto& fit = p.utilities.hulls[Waymark];
    assert(fit.expanded == (U::Watchdog | U::Ammo));
    order(p, A(589));
    order(p, A(591));
    ShipStock stock;
    assert(stock.load(p));
    assert(stock.controllers[1] == 1 && stock.controllers[8] == 1 && stock.controllers[9] == 1);
    assert(stock.controllers[3] == 1 && !stock.controllers[0]);
    assert(stock.selectController(5) == 1 && stock.selectController(5, 1, true) == 8);
    assert(stock.selectController(5, 8, true) == 1);
    order(p, A(610), R::MissingExtra);
    order(p, A(616), R::MissingExtra);
    order(p, A(611));
    assert(fit.fitted == U::Ammo && !fit.pulse && !fit.enabled);
    order(p, A(619));
    assert(fit.enabled == U::Boost);
    order(p, A::BuyShip);
    order(p, A::SwitchShip);
    order(p, A(611), R::MissingExtra); // Default is parked.
    order(p, A(613));
    assert(p.kit.controller && !p.kit.enabled);
    order(p, A(618), R::SlotOccupied);
    order(p, A::StoreWatchdog);
    assert(p.kit.enabled && p.controllers[0] == 1);
    order(p, A(618));
    assert(p.utilities.hulls[0].enabled == U::Ammo && p.utilities.hulls[0].pulse == 2);
    assert(U::supply(p) && p.arms.pulse[1] == 10000 && !p.arms.pulse[0]);
    order(p, A(590));
    order(p, A(284));
    order(p, A(590));
    order(p, A(591));
    PilotAccount account;
    account.profile = p;
    EncounterView view{};
    account.describe(view);
    assert(ownerProfile(view).controllers == p.controllers);
    auto invalid = p;
    invalid.controllers[1] = UINT32_MAX;
    assert(!invalid.valid());
    invalid.controllers[1] = 2;
    assert(!invalid.valid()); // Three configured copies, two owned.
    invalid.controllers[1] = 1;
    assert(invalid.valid() && ProfileFile::checkChange(p, invalid) == R::Invalid);

    // Every exact setting must survive a full fit and store, even while disabled.
    for (unsigned i = 0; i < U::NoCopy; ++i)
    {
        auto copy = shop();
        order(copy, A::BuyWatchdog);
        if (i >= U::Defaults) copy.controllers[i - U::Defaults] = 1;
        const auto expected = copy.controllers;
        const auto& c = U::Controllers[i];
        Input in;
        in.action = unsigned(A::FitController) + i;
        in.request = in.transaction = 1;
        assert(in.valid());
        order(copy, A(in.action));
        assert(copy.controllers == U::StoredControllers{});
        const auto& active = copy.utilities.hulls[Waymark];
        if (c.bit == U::Watchdog) assert(copy.kit.controller && copy.kit.enabled == c.enabled);
        else assert(unsigned(bool(active.enabled & c.bit)) == c.enabled && active.pulse == c.pulse);
        order(copy, c.bit == U::Watchdog ? A::StoreWatchdog : A(588 + c.extra - 3));
        assert(copy.controllers == expected);
    }
}

void migrateControllers()
{
    StationStorage::Record old{}, saved{};
    old.kind = ProfileKind::Server;
    old.version = 21;
    auto& p = old.profile;
    p = shop();
    for (auto action : {582u, 586u, 593u, 598u, 108u, 111u, 115u, 271u, 283u}) order(p, A(action));
    p.premium = 1;
    order(p, A::Dispatch, R::NoManifest);
    assert(applyStation(p, {}, {}, A::Dispatch, p.revision + 1, 1, 800, {40}) == R::Ok);
    unsigned char bytes[5504];
    std::memcpy(bytes, &old, 5500);
    const auto sum = StationStorage::digestBytes(bytes, 5500);
    std::memcpy(bytes + 5500, &sum, sizeof(sum));
    assert(StationStorage::decode(bytes, sizeof(bytes), saved) == R::Ok);
    assert(saved.version == 22 && saved.checksum == saved.digest() && saved.profile.valid());
    assert(!std::memcmp(&saved.profile, &p, sizeof(p)));
    assert(saved.profile.shipment.arrival == 840);
    order(saved.profile, A(611));
    assert(!saved.profile.utilities.hulls[0].enabled && saved.profile.utilities.hulls[Waymark].pulse == 2);
    bytes[5500] ^= 1;
    assert(StationStorage::decode(bytes, sizeof(bytes), saved) == R::Corrupt);
}

void validation()
{
    Input in;
    in.request = in.transaction = 1;
    for (unsigned code = 580; code <= 598; ++code)
    {
        in.action = code;
        assert(in.valid());
        in.batches = 2;
        assert(!in.valid());
        in.batches = 1;
        in.manifest[0] = 1;
        assert(!in.valid());
        in.manifest = {};
    }
    in.action = 599; // No Pulse IV.
    assert(!in.valid());
    const auto p = shop();
    for (U::Fitting fit : {U::Fitting{16}, {7}, {2,2}, {4,4}, {4,0,8}, {4,0,4,3}, {8,0,8,2}, {2,16}})
    {
        auto bad = p;
        bad.revision = 100;
        bad.utilities.hulls[Waymark] = fit;
        assert(!bad.valid());
    }
    auto bad = p;
    bad.utilities.hulls[0].fitted = U::Hold;
    assert(!bad.valid());
    bad = p;
    bad.utilities.owned[0] = UINT32_MAX;
    assert(!bad.valid());
    bad = p;
    bad.utilities.hulls[Waymark].fitted = U::Hold; // No revision budget for the fit.
    assert(!bad.valid());
}

void automatic()
{
    auto p = shop();
    order(p, A(586));
    order(p, A(587));
    p.ammo = 0;
    p.cargo = {0,0,0,0,2,0,2,2};
    assert(!U::supply(p));
    order(p, A::EnableAmmo);
    for (unsigned i = 0; i < 3; ++i)
    {
        order(p, A(unsigned(A::SelectPulseI) + i));
        auto& ammo = i ? p.arms.pulse[i - 1] : p.ammo;
        const unsigned price = i == 0 ? 1000 : i == 1 ? 5000 : 10000;
        p.credits = price;
        ammo = 1000;
        assert(!U::supply(p));
        ammo = 999;
        --p.credits;
        assert(!U::supply(p) && ammo == 999);
        ++p.credits;
        assert(U::supply(p) && ammo == 10999 && !p.credits && !U::supply(p));
    }
    order(p, A::DisableAmmo);
    order(p, A::EnableBoost);
    auto& shield = p.boosts.groups[ShieldBoost];
    auto& engine = p.boosts.groups[EngineBoost];
    assert(U::supply(p) && shield.resource == Violetite && engine.resource == Sunsteel);
    assert(shield.remaining == 600 && engine.remaining == 600 && p.cargo[Violetite] == 1 && p.cargo[Sunsteel] == 1);
    engine = {Jadesteel, 1, 59};
    assert(!U::supply(p) && engine.elapsed == 59);
    assert(engine.tick() && U::supply(p) && engine.resource == Sunsteel);
    shield = engine = {};
    p.cargo[Violetite] = 0;
    p.cargo[Sunsteel] = 1;
    assert(U::supply(p) && shield.resource == Sunsteel && engine.resource == Jadesteel);
    shield = engine = {};
    order(p, A::StoreGenerator);
    order(p, A(215));
    assert(!U::supply(p) && p.cargo[Jadesteel] == 1);
}

void persistence(ProfileKind kind)
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = "utilities-" + std::to_string(nonce) + ".profile";
    StationStorage::Record old{};
    old.kind = kind;
    old.version = 19;
    old.profile.credits = 4000000;
    old.profile.revision = 2;
    old.profile.engineering.fitted[Waymark].lasers[0] = 2;
    old.profile.ammo = 0;
    old.profile.cargo[Sunsteel] = 2;
    assert(old.profile.foundry.advance(800));
    const auto checksum = StationStorage::digestBytes(reinterpret_cast<const unsigned char*>(&old), 5432);
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(&old), 5432);
    out.write(reinterpret_cast<const char*>(&checksum), 4);
    out.close();

    PilotAccount account;
    assert(account.open(path, kind) && !std::memcmp(&account.profile, &old.profile, sizeof(old.profile)));
    Encounter scene;
    scene.fight.bind(0, 1);
    auto& pilot = scene.fight.pilots[0];
    account.equip(pilot, true);
    Ship ships[Capacity]{{1}};
    auto& ship = ships[0];
    Input input;
    for (auto action : {A(582), A(583), A(586), A(587), A::EnableAmmo, A::EnableBoost})
    {
        input.action = unsigned(action);
        ++input.request;
        input.transaction = account.profile.revision + 1;
        account.wait = 0;
        input.life = 1;
        assert(account.request(input, ship, pilot, 0, 800) && account.handled < input.request);
        input.life = 0;
        assert(account.request(input, ship, pilot, 0, 800) && account.result == R::Ok);
    }
    const auto before = account.profile;
    assert(before.credits == 1000000 && before.revision == 8);
    ProfileFile file{path.c_str(), kind};
    auto fake = before;
    assert(U::supply(fake));
    ++fake.cargo[Sunsteel];
    assert(file.commit(account.profile, fake) == R::Invalid);
    fake = before;
    fake.ammo = 10000;
    assert(file.commit(account.profile, fake) == R::Invalid);
    fake = before;
    fake.utilities.hulls[Waymark].enabled = 0;
    assert(file.commit(account.profile, fake) == R::Invalid);
    ship.docked = 1;
    for (int i = 0; i < 60; ++i) assert(account.request({}, ship, pilot, 0, 800));
    ship.docked = 0;
    pilot.respawn = 1;
    assert(account.request({}, ship, pilot, 0, 800) && !pilot.rounds);
    pilot.respawn = 0;
    const auto speed = ship.speed;
    account.path = path + ".missing";
    assert(!account.request({}, ship, pilot, 0, 800));
    assert(!pilot.rounds && pilot.credits == before.credits && pilot.cargo == before.cargo &&
        pilot.boosts.groups == before.boosts.groups && ship.speed == speed && pilot.generators.shield == 1000);
    assert(!std::memcmp(&before, &account.profile, sizeof(before)));
    account.path = path;
    for (int i = 0; i < 59; ++i) assert(account.request({}, ship, pilot, 0, 800) && !pilot.rounds);
    ship.x = 17000;
    Input actions[Capacity]{};
    actions[0].fire = actions[0].target = actions[0].encounter = 1;
    assert(account.request(actions[0], ship, pilot, 0, 800));
    StationProfile disk;
    assert(file.load(disk) == R::Ok && disk.ammo == 10000 && disk.credits == 999000 &&
        disk.cargo == Cargo{} && disk.revision == before.revision && disk.boosts.groups == pilot.boosts.groups);
    assert(ship.speed == 4920 && pilot.shield == 1000 && pilot.generators.shield == 1200);
    scene.advance(ships, actions, {});
    assert(pilot.rounds == 9999 && pilot.shots == 1 && account.settle(pilot, true));
    auto view = observe(scene.fight, 0);
    account.describe(view);
    assert(validOwner(view, ship));
    view.utilities.hulls[Waymark].pulse = 3;
    assert(!validOwner(view, ship));
    PilotAccount restarted;
    assert(restarted.open(path, kind));
    assert(!std::memcmp(&restarted.profile, &account.profile, sizeof(before)));
    assert(std::remove(path.c_str()) == 0);
}
}

int main()
{
    fitting();
    validation();
    controllers();
    migrateControllers();
    automatic();
    persistence(ProfileKind::Offline);
    persistence(ProfileKind::Server);
}
