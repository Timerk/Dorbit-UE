#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include <cassert>
#include <cmath>

using namespace DorbitFlight;
using A = StationAction;
using R = StationResult;

int main()
{
    PilotAccount account;
    assert(account.open("", ProfileKind::Server));
    account.profile.credits = 1074000;
    Encounter scene;
    scene.fight.bind(0, 1);
    auto& pilot = scene.fight.pilots[0];
    account.equip(pilot);
    Ship ships[Capacity]{Ship{1}};
    auto& ship = ships[0];
    Input commands[Capacity]{};
    auto& input = commands[0];
    auto press = [&](std::uint32_t action, R expected)
    {
        input.action = action;
        ++input.request;
        input.transaction = account.profile.revision + 1;
        account.wait = 0;
        assert(account.request(input, ship, pilot, 0, 800));
        assert(account.result == expected);
    };
    auto send = [&](A action, R expected = R::Ok) { press(std::uint32_t(action), expected); };
    auto tick = [&]() { scene.advance(ships, commands, {}); };
    send(A::FitMenderI, R::MissingExtra);
    send(A::EnableWatchdog, R::MissingExtra);
    send(A::BuyMenderI);
    send(A::FitMenderI);
    send(A::FitMenderI, R::ExtraFitted);
    send(A::BuyMenderII);
    send(A::BuyWatchdog);
    assert(pilot.credits == 0 && pilot.kit.seconds(0) == 165.);
    // Exercise field repair outside both the outpost and Scout detection.
    ship.x = -55000;
    ship.vx = 900;
    send(A::FitMenderII, R::OutOfService);
    press(Repair, R::Repaired);
    pilot.hull = 70000;
    ship.locked = 1;
    press(Repair, R::CombatLock);
    tick();
    press(Repair, R::RobotStarted);
    assert(account.request(input, ship, pilot, 0, 800) && pilot.requested);
    tick();
    assert(pilot.repairing && std::abs(pilot.hull - 70000 - 116000. / (60 * 165)) < 1e-8);
    assert(ship.vx > 0 && observe(scene.fight, 0).repairing);
    press(Repair, R::RobotStopped);
    tick();
    assert(!pilot.repairing);
    press(Repair, R::RobotStarted);
    input.fire = 1;
    tick();
    input.fire = 0;
    tick();
    assert(!pilot.repairing && !pilot.requested);
    press(Repair, R::RobotStarted);
    ship.x = 410000;
    tick();
    assert(!pilot.repairing && !pilot.requested && ship.locked == 300);
    ship.x = ship.vx = 0;
    send(A::FitMenderII, R::OutOfService);
    for (int i = 0; i < 300; ++i) tick();
    send(A::FitMenderII, R::SlotOccupied);
    send(A::StoreMender);
    send(A::FitMenderII);
    ship.x = -55000;
    press(Repair, R::RobotStarted);
    ship.x = 0;
    send(A::FitWatchdog);
    assert(!pilot.requested);
    assert(pilot.kit.automatic() && pilot.kit.seconds(0) == 120.);
    ship.x = -55000;
    ship.locked = 300;
    for (int i = 0; i < 299; ++i) tick();
    assert(!pilot.repairing);
    const auto hull = pilot.hull;
    tick();
    assert(pilot.repairing && std::abs(pilot.hull - hull - 116000. / 7200.) < 1e-8);
    send(A::DisableWatchdog);
    tick();
    assert(!pilot.repairing);
    send(A::EnableWatchdog);
    pilot.skills.levels = {5, 5, 5};
    const auto previous = pilot.hull;
    tick();
    assert(pilot.repairing && std::abs(pilot.hull - previous - 166000. * 1.3 / 7200.) < 1e-8);
    pilot.hull = pilot.skills.hull() - 1;
    tick();
    assert(!pilot.repairing && pilot.hull == pilot.skills.hull());
    ship.x = 0;
    send(A::StoreMender);
    pilot.hull = 70000;
    tick();
    assert(!pilot.repairing && !pilot.kit.model && pilot.kit.owned[1] == 1);
    send(A::StoreWatchdog);
    assert(!pilot.kit.automatic() && account.profile.valid());
    auto broken = pilot.kit;
    broken.model = 3;
    assert(!broken.valid(100));
    broken.model = 1;
    assert(!broken.valid(2));
    broken.owned[0] = 0;
    assert(!broken.valid(100));
}
