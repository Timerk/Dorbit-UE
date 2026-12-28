#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include "../Unreal/Source/Dorbit/FlightPrediction.h"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace
{
using namespace DorbitFlight;
using A = StationAction;
using S = StationResult;
#define REQUIRE(x) do { if (!(x)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #x); std::exit(1); } } while (false)

void orders()
{
    StationProfile p;
    Ship ship{1};
    auto command = [&](A action, S expected = S::Ok, Cargo manifest = {})
    {
        const auto before = p;
        REQUIRE(applyStation(p, {}, ship, action, p.revision + 1, 1, 100, manifest) == expected);
        if (expected != S::Ok) REQUIRE(!std::memcmp(&before, &p, sizeof(p)));
        REQUIRE(p.valid());
    };
    ship.x = 30000;
    command(A::SwitchShip, S::OutOfService);
    command(A::BuyShip);
    command(A::BuyShip, S::ShipOwned);
    command(A(273), S::InsufficientCredits);
    ship.x = 0;
    command(A(285), S::ShipMissing);
    command(A(284), S::ShipActive);
    p.credits = 100000000;
    command(A::BuyMenderI);
    command(A::FitMenderI);
    command(A::BuyRackI);
    command(A::FitRackI);
    command(A::BuyWatchdog);
    command(A::SwitchShip);
    command(A::FitRackI, S::MissingRack);
    command(A::FitMenderI, S::MissingExtra);
    command(A::FitWatchdog);
    command(A::BuyMenderII);
    command(A::FitMenderII, S::SlotOccupied);
    command(A::StoreWatchdog);
    command(A::FitMenderII);
    command(A::FitWatchdog, S::SlotOccupied);
    command(A::FitTern, S::NoStoredLaser);
    command(A(143), S::NoGenerator);
    command(A(230), S::Invalid);
    command(A(144), S::Invalid);
    command(A::StoreMoreLasers, S::Invalid);
    command(A::StoreMoreGenerators, S::Invalid);
    REQUIRE(p.foundry.advance(100));
    p.skills.levels[std::size_t(Skill::Compression)] = 5;
    command(A::Dispatch, S::NoSpace, {126});
    command(A::Dispatch, S::Ok, {125});
    command(A(284));
    command(A::ResetSkills, S::InTransit);
    command(A::FinishShipment);
    REQUIRE(p.cargo == Cargo{} && p.yard.parked[0].cargo[0] == 125);
    command(A::ResetSkills, S::HoldFull);
    command(A::SwitchShip);
    command(A::SellAll);
    command(A(279)); // Longspan
    command(A(291));
    command(A::Express, S::Ok, {600});
    command(A::ResetSkills);
    REQUIRE(p.cargo[0] == 600 && shipHold(p) == 1500);
    // Exercise every encoding at the boundary between the old and new ranges.
    for (unsigned i = 0; i < MaxLasers; ++i)
    {
        command(A::BuyTern);
        command(slotAction(true, i, false));
        command(A(128));
        command(slotAction(false, i, false, Generators::VectorVI));
    }
    REQUIRE(shipStats(p).generators.speed == 180 && p.fitted == 15);
    command(A::FitTern, S::SlotsFull);
    command(slotAction(true, 14, true));
    command(A::FitTern);
    command(slotAction(false, 14, true));
    command(A(284));
    REQUIRE(!storedLaser(p, 1) && storedGenerator(p, Generators::VectorVI) == 1);
    command(A::FitTern, S::NoStoredLaser);
    command(A(291));
    REQUIRE(p.fitted == 15 && shipStats(p).generators.speed == 170);
    for (unsigned i = 0; i < MaxLasers; ++i) command(slotAction(true, i, true));
    REQUIRE(!p.fitted && storedLaser(p, 1) == 15);
    Input input;
    input.request = 1;
    input.action = 495;
    REQUIRE(input.valid());
    ++input.action;
    REQUIRE(!input.valid());
}

void combat()
{
    PilotAccount account;
    auto& p = account.profile;
    p.credits = 9000000;
    p.revision = 100;
    p.owned += 15;
    p.generators.owned[Generators::VectorVI] = 15;
    REQUIRE(applyStation(p, {}, {}, A(279), 101) == S::Ok);
    REQUIRE(applyStation(p, {}, {}, A(291), 102) == S::Ok);
    for (unsigned i = 0; i < MaxLasers; ++i)
    {
        REQUIRE(applyStation(p, {}, {}, slotAction(true, i, false), p.revision + 1) == S::Ok);
        REQUIRE(applyStation(p, {}, {}, slotAction(false, i, false, Generators::VectorVI), p.revision + 1) == S::Ok);
    }
    p.boosts.groups[LaserBoost] = {FoundryBalance::Violetite, 8};
    p.boosts.groups[EngineBoost] = {FoundryBalance::Sunsteel, 1, 58};
    p.kit.owned[0] = p.kit.model = 1;
    p.cargo[0] = 1499;
    Encounter scene;
    scene.fight.bind(0, 1);
    auto& pilot = scene.fight.pilots[0];
    account.equip(pilot, true);
    REQUIRE(pilot.hull == 356000 && pilot.shield == 0 && pilot.lasers == 15);
    Ship ships[Capacity]{{1}};
    auto& ship = ships[0];
    ship.x = 17000;
    Input actions[Capacity]{};
    auto& cmd = actions[0];
    cmd.fire = cmd.encounter = cmd.target = 1;
    scene.fight.boxes[0] = {ship.position(), {4}, 120};
    scene.advance(ships, actions, {});
    REQUIRE(pilot.rounds == 9985 && pilot.shots == 1);
    REQUIRE(std::abs(scene.fight.enemies[0].hull - (4000. - .2 * 65 * (15 + .6 * 8))) < .001);
    REQUIRE(!pilot.boosts.groups[LaserBoost].remaining && ship.speed == 21600);
    REQUIRE(account.settle(pilot));
    auto view = observe(scene.fight, 0);
    account.describe(view);
    REQUIRE(validOwner(view, ship) && view.stored == 0 && ship.model == 8);
    auto bad = view;
    bad.yard.parked[Waymark].lasers[1] = 1;
    REQUIRE(!validOwner(bad, ship));
    bad = view;
    bad.yard.active = UINT32_MAX;
    REQUIRE(!validOwner(bad, ship));
    bad = view;
    ++bad.stored;
    REQUIRE(!validOwner(bad, ship));
    Prediction prediction;
    prediction.predict(cmd, {});
    cmd = {};
    cmd.forward = 1;
    prediction.predict(cmd, {});
    REQUIRE(prediction.reconcile(ship, 1, {}, view.boosts.groups[EngineBoost]));
    scene.advance(ships, actions, {});
    REQUIRE(ship.speed == 18000 && prediction.ship.speed == ship.speed && prediction.ship.x == ship.x);
    REQUIRE(prediction.ship.model == 8 && pilot.rounds == 9985);
    cmd = {};
    for (int tick = 2; tick < 12; ++tick) scene.advance(ships, actions, {});
    REQUIRE(pilot.cargo[0] == 1500 && scene.fight.boxes[0].cargo[0] == 3);
    pilot.hull = 100000;
    pilot.requested = true;
    pilot.repairTick(false, false, false);
    REQUIRE(std::abs(pilot.hull - (100000. + 356000. / 165. / 60.)) < .001);
    ship.x = 0;
    ship.vx = 0;
    cmd = {};
    cmd.action = Repair;
    cmd.request = 1;
    cmd.transaction = p.revision + 1;
    auto credits = p.credits;
    REQUIRE(account.request(cmd, ship, pilot, 0, 100));
    REQUIRE(account.result == S::OutOfService);
    cmd = {};
    for (int tick = 0; tick < 300; ++tick) scene.advance(ships, actions, {});
    cmd.action = Repair;
    cmd.request = 2;
    cmd.transaction = p.revision + 1;
    account.wait = 0;
    REQUIRE(account.request(cmd, ship, pilot, 0, 105));
    REQUIRE(account.result == S::Ok);
    REQUIRE(pilot.hull == 356000 && p.credits == credits - 11);
    pilot.respawn = 1;
    pilot.hull = 0;
    scene.advance(ships, actions, {});
    REQUIRE(pilot.hull == 356000 && ship.model == 8 && ship.life == 1 && ship.speed == 18000);
}

void migration(ProfileKind kind, const std::string& path)
{
    StationStorage::Record old{};
    old.version = 11;
    old.kind = kind;
    auto& p = old.profile;
    p.revision = 6;
    REQUIRE(p.foundry.advance(500));
    p.arms.owned[0] = p.arms.fitted = 1;
    p.arms.rockets[4] = 8;
    p.boosts.groups[EngineBoost] = {FoundryBalance::Jadesteel, 44, 13};
    p.shipment = {{400}, 6, 500, 1300};
    p.cargo[1] = 3;
    auto bytes = reinterpret_cast<const unsigned char*>(&old);
    auto checksum = StationStorage::digestBytes(bytes, 716);
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes), 716)
        .write(reinterpret_cast<const char*>(&checksum), sizeof(checksum));
    PilotAccount account;
    REQUIRE(account.open(path, kind));
    Ship ship{1};
    SentinelPilot pilot;
    account.equip(pilot, true);
    REQUIRE(pilot.model == Waymark && pilot.boosts.groups == p.boosts.groups);
    Input cmd;
    cmd.request = 1;
    cmd.transaction = 7;
    cmd.action = 271;
    REQUIRE(account.request(cmd, ship, pilot, 0, 501) && account.result == S::Ok);
    pilot.rockets.loaded = 3;
    pilot.rockets.launcherCooldown = 50;
    pilot.hull = 99000;
    pilot.rounds -= 3;
    pilot.tickBoosts();
    ship.energy = 17;
    ship.vx = 500;
    ship.cooldown = 120;
    cmd.action = 283;
    ++cmd.request;
    ++cmd.transaction;
    account.wait = 0;
    REQUIRE(account.request(cmd, ship, pilot, 0, 502) && account.result == S::Ok);
    REQUIRE(ship.life == 1 && pilot.life == 1 && ship.model == 0 && !ship.vx && ship.energy == 17 && ship.cooldown == 120);
    REQUIRE(!pilot.rockets.loaded && pilot.rockets.launcherCooldown == 50 && pilot.rockets.ammo[4] == 8);
    REQUIRE(pilot.hull == 99000 && pilot.shield == 0 && !pilot.lasers && pilot.rounds == 9997);
    REQUIRE(!pilot.boosts.groups[EngineBoost].remaining && pilot.cargo == Cargo{});
    REQUIRE(std::filesystem::file_size(path) == sizeof(StationStorage::Record));
    ++cmd.request;
    ++cmd.transaction;
    cmd.action = 284;
    REQUIRE(account.request(cmd, ship, pilot, 0, 503) && account.handled == 2); // stale life
    auto forged = account.profile;
    forged.yard.parked[Waymark].cargo[2] = 4;
    ProfileFile file{path.c_str(), kind};
    REQUIRE(file.commit(account.profile, forged) == S::Invalid);

    PilotAccount resumed;
    REQUIRE(resumed.open(path, kind));
    resumed.equip(pilot, true);
    REQUIRE(pilot.hull == 104000 && pilot.rounds == 9997);
    pilot.cargo[0] = 100;
    pilot.rockets.ammo[0] -= 1;
    REQUIRE(resumed.request({}, ship, pilot, 0, 1300));
    REQUIRE(!resumed.profile.shipment.sequence && pilot.cargo[0] == 100);
    const auto& parked = resumed.profile.yard.parked[Waymark];
    REQUIRE(parked.cargo[0] == 400 && parked.cargo[1] == 3 && parked.boosts.groups[EngineBoost].elapsed == 14);
    cmd.life = ship.life;
    REQUIRE(resumed.request(cmd, ship, pilot, 0, 1301) && resumed.result == S::Ok);
    REQUIRE(ship.speed == 4510 && pilot.hull == 104000 && !pilot.shield && pilot.rockets.ammo[0] == 99);
    REQUIRE(pilot.cargo[0] == 400 && pilot.cargo[1] == 3);
    StationProfile disk;
    REQUIRE(file.load(disk) == S::Ok && disk.yard.parked[0].cargo[0] == 100 && disk.cargo[1] == 3);
    REQUIRE(disk.boosts.groups[EngineBoost].elapsed == 14 && !disk.shipment.sequence);
    REQUIRE(std::filesystem::remove(path));
}
}

int main()
{
    orders();
    combat();
    for (auto kind : {ProfileKind::Offline, ProfileKind::Server})
        migration(kind, "yard-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
}
