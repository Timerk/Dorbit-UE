#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include <cassert>
#include <cstdio>

using namespace DorbitFlight;

int main()
{
    const std::string file = "temporary-server.profile";
    // Neither opening mode modifies a returning pilot. Standard and scripted
    // starts must also agree on gear and supplies for both kinds of store.
    for (auto kind : {ProfileKind::Offline, ProfileKind::Server})
    {
        PilotAccount fresh, returning;
        assert(fresh.open(file, kind));
        assert(!fresh.profile.credits && !fresh.profile.revision && fresh.profile.ammo == 10000);
        assert(fresh.profile.owned == 1 && fresh.profile.fitted == 1);
        assert(returning.open(file, kind, PilotStart::Automation) && !returning.profile.credits);
        assert(std::remove(file.c_str()) == 0);
        PilotAccount scripted, retained;
        assert(scripted.open(file, kind, PilotStart::Automation) && scripted.profile.credits == 18000);
        assert(retained.open(file, kind) && retained.profile.credits == 18000);
        assert(std::remove(file.c_str()) == 0);
    }
    PilotAccount account;
    assert(account.open(file, ProfileKind::Server, PilotStart::Automation));
    Encounter scene;
    scene.fight.bind(0, 1);
    auto& pilot = scene.fight.pilots[0];
    account.equip(pilot);
    Ship ship{1};
    Input input;
    input.action = Dock;
    input.request = 1;
    assert(account.request(input, ship, pilot, 0) && ship.docked);
    input.life = ship.life;
    input.action = static_cast<unsigned>(StationAction::BuyTern);
    input.request = 2;
    input.transaction = 1;
    account.wait = 0;
    assert(account.request(input, ship, pilot, 0));
    // Lost reply and a fresh connection after the authority has exited.
    PilotAccount resumed;
    assert(resumed.open(file, ProfileKind::Server));
    assert(resumed.request(input, ship, pilot, 0) && resumed.result == StationResult::Duplicate);
    assert(resumed.profile.credits == 8000 && resumed.profile.owned == 2);
    input.action = static_cast<unsigned>(StationAction::FitTern);
    input.request = 3;
    input.transaction = 2;
    resumed.wait = 0;
    assert(resumed.request(input, ship, pilot, 0) && pilot.lasers == 2);
    input.action = Launch;
    input.request = 4;
    resumed.wait = 0;
    assert(resumed.request(input, ship, pilot, 0) && !ship.docked);
    Ship ships[Capacity]{ship};
    ships[0].x = 16800;
    Input actions[Capacity]{};
    auto& attacker = actions[0];
    attacker.life = ship.life;
    attacker.target = attacker.encounter = attacker.fire = 1;
    for (int tick = 0; tick < 1400 && !pilot.kills; ++tick)
    {
        attacker.evade = scene.fight.enemies[0].phase == LancePhase::Locked;
        attacker.right = ships[0].y > 0 ? -1 : 1;
        if (!attacker.evade) attacker.right = 0;
        scene.advance(ships, actions, {});
        assert(resumed.settle(pilot));
    }
    assert(pilot.kills == 1 && pilot.credits == 9500);
    const auto drop = scene.fight.boxes[0].position;
    ships[0].x = float(drop.x);
    ships[0].y = float(drop.y);
    ships[0].z = float(drop.z);
    ships[0].vy = 0;
    attacker = {};
    attacker.life = ship.life;
    for (int i = 0; i < 12; ++i) scene.advance(ships, actions, {});
    assert(cargoUnits(pilot.cargo) >= 23 && resumed.settle(pilot));
    PilotAccount returned;
    assert(returned.open(file, ProfileKind::Server));
    assert(returned.profile.fitted == 2 && returned.profile.ammo == 9906 && returned.profile.cargo == pilot.cargo);
    PilotAccount guest;
    assert(!guest.open(file, ProfileKind::Offline));
    assert(std::remove(file.c_str()) == 0);
    // Ammo-only changes are coalesced offline. Purchases, rewards and
    // normal shutdown must never restore rounds spent since the last flush.
    PilotAccount offline;
    assert(offline.open(file, ProfileKind::Offline, PilotStart::Automation));
    SentinelPilot local;
    offline.equip(local);
    local.rounds -= 2;
    for (int i = 0; i < 59; ++i) assert(offline.settle(local));
    assert(offline.profile.ammo == 10000);
    assert(offline.settle(local) && offline.profile.ammo == 9998);
    local.rounds -= 2;
    assert(offline.settle(local));
    Ship player{1};
    Input buy;
    buy.action = static_cast<unsigned>(StationAction::BuyPulse);
    buy.transaction = buy.request = 1;
    assert(offline.request(buy, player, local, 0) && local.rounds == 10096);
    --local.rounds;
    local.credits += 750;
    assert(offline.settle(local) && offline.profile.ammo == 10095);
    --local.rounds;
    assert(offline.settle(local) && offline.settle(local, true));
    PilotAccount restart;
    assert(restart.open(file, ProfileKind::Offline));
    assert(restart.profile.ammo == 10094 && restart.profile.credits == 18740);
    assert(std::remove(file.c_str()) == 0);
    PilotAccount service;
    assert(service.open(file, ProfileKind::Server, PilotStart::Automation));
    SentinelPilot damaged;
    service.equip(damaged);
    damaged.hull = 58000;
    damaged.shield = 0;
    damaged.shieldDelay = 61;
    Ship berth{1};
    berth.energy = 10;
    berth.cooldown = 100;
    Input repair;
    repair.action = Repair;
    repair.transaction = 1;
    auto request = [&](StationResult expected)
    {
        ++repair.request;
        service.wait = 0;
        assert(service.request(repair, berth, damaged, 0) && service.result == expected);
    };
    damaged.respawn = 1;
    request(StationResult::Dead);
    damaged.respawn = 0;
    request(StationResult::OutOfService);
    damaged.shieldDelay = 60;
    berth.docked = 1;
    request(StationResult::Docked);
    berth.docked = 0;
    berth.vy = 801;
    request(StationResult::OutOfService);
    assert(damaged.credits == 18000 && damaged.hull == 58000 && !service.profile.revision);
    berth.vy = 800;
    request(StationResult::Ok);
    assert(damaged.credits == 17992 && damaged.hull == 116000 && damaged.shield == 1000);
    assert(berth.energy == 100 && !berth.cooldown && !berth.vy && !damaged.shieldDelay);
    damaged.hull = 50000;
    request(StationResult::Duplicate);
    assert(damaged.hull == 50000 && damaged.credits == 17992);
    PilotAccount restored;
    assert(restored.open(file, ProfileKind::Server) && restored.profile.credits == 17992);
    assert(!repairCost(116000, 40) && repairCost(1000, 3) == 3 && repairCost(1, 200) == 15);
    assert(std::remove(file.c_str()) == 0);
    // A repair fee creates enough room for a pending contract payout.
    // Save the debit and reward together, then reload and retry the request.
    StationProfile pending;
    pending.credits = ProfileLimit - 4499;
    pending.hunt = {1, 2, 2, 4500, 2};
    pending.revision = 1;
    ProfileFile storage{file.c_str(), ProfileKind::Server};
    assert(storage.create(pending) == StationResult::Ok);
    service = {};
    assert(service.open(file, ProfileKind::Server));
    service.equip(damaged);
    damaged.hull = 58000;
    repair.transaction = 2;
    request(StationResult::Ok);
    assert(!damaged.hunt.run && damaged.points == 2 && damaged.credits == ProfileLimit - 7);
    service = {};
    assert(service.open(file, ProfileKind::Server));
    service.equip(damaged);
    request(StationResult::Duplicate);
    assert(!damaged.hunt.run && damaged.points == 2 && damaged.credits == ProfileLimit - 7);
    assert(std::remove(file.c_str()) == 0);
    // Spend and refit through the authority. Launcher reservations never
    // enter the profile, only the ammunition actually fired does.
    StationProfile stocked;
    stocked.credits = 700000;
    assert(storage.create(stocked) == StationResult::Ok);
    service = {};
    assert(service.open(file, ProfileKind::Server));
    SentinelPilot gunner;
    service.equip(gunner);
    for (auto action : {StationAction::BuyRackI, StationAction::FitRackI,
                        StationAction::BuyRookS, StationAction::BuyPulseII})
    {
        Input order;
        order.action = std::uint32_t(action);
        order.transaction = order.request = service.profile.revision + 1;
        service.wait = 0;
        assert(service.request(order, berth, gunner, 0) && service.result == StationResult::Ok);
    }
    assert(gunner.credits == 49950 && gunner.rockets.capacity == 3 && gunner.pulse[0] == 100);
    gunner.rockets.loaded = 3;
    assert(!service.ammunitionChanged(gunner));
    gunner.rockets.ammo[4] -= 3;
    gunner.rockets.unload();
    --gunner.pulse[0];
    assert(service.settle(gunner));
    PilotAccount rearmed;
    assert(rearmed.open(file, ProfileKind::Server));
    SentinelPilot restoredGunner;
    rearmed.equip(restoredGunner);
    assert(restoredGunner.rockets.ammo[4] == 97 && !restoredGunner.rockets.loaded && restoredGunner.rockets.capacity == 3);
    assert(restoredGunner.credits == 49950 && restoredGunner.pulse[0] == 99);
    assert(std::remove(file.c_str()) == 0);
    // Use injected authority times so an offline construction can finish
    // between server sessions without changing the machine clock.
    PilotAccount plant;
    assert(plant.open(file, ProfileKind::Server, PilotStart::Automation));
    SentinelPilot operatorPilot;
    plant.equip(operatorPilot);
    Input build;
    build.request = build.transaction = 1;
    build.action = std::uint32_t(StationAction::Build);
    Ship atStation{1};
    assert(plant.request(build, atStation, operatorPilot, 0, 600));
    assert(plant.result == StationResult::Ok && operatorPilot.credits == 17500);
    assert(plant.profile.foundry.finish[0] == 720 && plant.profile.foundry.stock[1] == 1160);
    PilotAccount resumedPlant;
    assert(resumedPlant.open(file, ProfileKind::Server));
    resumedPlant.equip(operatorPilot);
    assert(resumedPlant.request(build, atStation, operatorPilot, 0, 720));
    assert(resumedPlant.result == StationResult::Duplicate && operatorPilot.credits == 17500);
    assert(resumedPlant.production.level[0] == 2 && !resumedPlant.production.finish[0]);
    assert(resumedPlant.request({}, atStation, operatorPilot, 0, 605));
    assert(resumedPlant.production.lastUtc == 720);
    assert(resumedPlant.request({}, atStation, operatorPilot, 0, 720 + 86400));
    assert(resumedPlant.production.lastUtc <= 720 + 64 * 60);
    for (int i = 0; i < 24; ++i)
        assert(resumedPlant.request({}, atStation, operatorPilot, 0, 720 + 86400));
    assert(resumedPlant.production.lastUtc == 720 + 86400);
    assert(std::remove(file.c_str()) == 0);
    std::puts("Pilot upgrade, hunt, armory, Foundry and reconnect passed");
}
