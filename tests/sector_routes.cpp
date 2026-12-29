#include "../Unreal/Source/Dorbit/SectorRoutes.h"
#include "../Unreal/Source/Dorbit/SectorTransfer.h"
#include "../Unreal/Source/Dorbit/FlightAutopilot.h"
#include "../Unreal/Source/Dorbit/FlightPrediction.h"
#include "../Unreal/Source/Dorbit/SectorGeometry.h"
#include "../Unreal/Source/Dorbit/SectorWorld.h"
#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include <cassert>

using namespace DorbitFlight;
using namespace DorbitFlight::SectorRoutes;

namespace
{
void separateMaps()
{
    SectorWorld world;
    world.seed(35);
    Snapshot snapshot{};
    auto& a = snapshot.ships[0];
    auto& b = snapshot.ships[1];
    a.id = 1;
    b.id = 2;
    world.bind(0, a.id);
    world.bind(1, b.id);
    place(a, OuterPatrolGate);
    PilotAccount account{};
    assert(account.open({}, ProfileKind::Offline, PilotStart::Automation));
    account.equip(world.pilot(0), true);
    Input commands[Capacity]{};
    auto& jump = commands[0];
    jump.action = std::uint32_t(StationAction::Jump);
    jump.request = 1;
    jump.batches = 2;
    assert(jump.valid());
    assert(account.request(jump, a, world.pilot(0), 0, 0));
    assert(a.map == 1 && account.handled == 1 && account.result == StationResult::Ok);
    // Both pilots occupy the same local coordinates. Only the one in
    // Outpost 01 can see or collect this sector's cargo.
    place(b, a.position());
    auto& home = world.fight(1);
    home.boxes.front() = {a.position(), {4, 3}, 60, 1};
    world.pilot(0).contributed = 1;
    world.pilot(0).shares[0] = 50;
    world.advance(snapshot.ships, commands, {});
    assert(&world.fight(0) != &home && !world.pilot(0).contributed && !world.pilot(0).shares[0]);
    assert(world.pilot(0).credits == 18000 && !home.pilots[0].id);
    assert(!observe(world.fight(0), 0).loot);
    Snapshot remote = snapshot;
    restrictToSector(remote, 1);
    assert(remote.ships[0].id == 1 && !remote.ships[1].id);
    remote = snapshot;
    restrictToSector(remote, 0);
    assert(!remote.ships[0].id && remote.ships[1].id == 2);
    for (int tick = 0; tick < 15; ++tick)
    {
        assert(account.request(jump, a, world.pilot(0), 0, 0));
        world.advance(snapshot.ships, commands, {});
    }
    assert(!cargoUnits(world.pilot(0).cargo) && cargoUnits(world.pilot(1).cargo) == 7);
    // A buffered command from before the jump cannot use services or
    // fire at an enemy with a matching local identity on the new map.
    jump.action = Dock;
    jump.request = 2;
    assert(account.request(jump, a, world.pilot(0), 0, 0));
    assert(account.handled == 1);
    place(a, Outpost01);
    assert(!StationVisit{}.canService(a));
    jump.life = a.life;
    assert(account.request(jump, a, world.pilot(0), 0, 0));
    assert(!a.docked && account.result == StationResult::OutOfService);
    world.pilot(0).respawn = 1;
    world.advance(snapshot.ships, commands, {});
    assert(!a.map && !a.jumpCooldown && &world.fight(0) == &home);
    assert(world.pilot(0).credits == 18000 && a.life == 2 && !a.rescue);
    // A disconnect in the outer system must free the slot and the next
    // connection starts from home, with no inherited combat state.
    place(a, OuterPatrolGate);
    assert(transfer(a, world.pilot(0), 0, 1) == StationResult::Ok);
    world.advance(snapshot.ships, commands, {});
    auto& outer = world.fight(0);
    assert(outer.pilots[0].id == 1);
    a = {};
    world.advance(snapshot.ships, commands, {});
    assert(!outer.pilots[0].id);
    world.bind(0, 3);
    assert(&world.fight(0) == &home && world.pilot(0).id == 3 && !world.pilot(0).credits);
}

void remoteBerth()
{
    SectorWorld world;
    Snapshot snapshot{};
    auto& ship = snapshot.ships[0];
    ship.id = 1;
    world.bind(0, ship.id);
    PilotAccount account{};
    assert(account.open({}, ProfileKind::Offline, PilotStart::Automation));
    account.equip(world.pilot(0), true);
    ship.map = 2;
    world.locate(0, ship.map);
    auto& pilot = world.pilot(0);
    ship.energy = 31.f;
    ship.locked = 272;
    ship.jumpCooldown = 78;
    ship.cooldown = 120;
    ship.vx = 15000.f;
    pilot.hull -= 800.;
    pilot.shield = 0.;
    pilot.shieldDelay = 321;
    pilot.reload = 12;
    pilot.contributed = 3;
    pilot.rockets.pendingCount = 1;
    const auto before = pilot;
    Input order{};
    order.action = std::uint32_t(StationAction::ReturnToStation);
    order.request = 1;
    order.batches = 2;
    assert(!order.valid());
    order.batches = 1;
    order.manifest[0] = 1;
    assert(!order.valid());
    order.manifest = {};
    assert(order.valid() && account.request(order, ship, pilot, 0, 600, &world.gates));
    assert(account.result == StationResult::Ok && !ship.map && ship.docked && ship.life == 1);
    assert(!ship.velocity().squared() && ship.energy == 31.f && ship.jumpCooldown == 78);
    assert(ship.locked == 272 && ship.cooldown == 120);
    assert(pilot.hull == before.hull && !pilot.shield && pilot.shieldDelay == 321 && pilot.reload == 12);
    assert(!pilot.rockets.pendingCount && !pilot.contributed && pilot.rockets.ammo == before.rockets.ammo);
    assert(pilot.credits == before.credits && pilot.cargo == before.cargo && pilot.rounds == before.rounds);
    Input idle[Capacity]{};
    world.advance(snapshot.ships, idle, {});
    auto& home = world.pilot(0);
    assert(home.id == 1 && home.hull == before.hull && home.cargo == before.cargo);
    order.action = Launch;
    order.request = 2;
    assert(account.request(order, ship, home, 0, 600, &world.gates) && account.handled == 1 && ship.docked);
    order.life = ship.life;
    while (account.wait) assert(account.request({}, ship, home, 0, 600, &world.gates));
    assert(account.request(order, ship, home, 0, 600, &world.gates));
    assert(!ship.docked && ship.life == 2 && ship.locked && ship.jumpCooldown && ship.energy == 31.f);
    assert(home.hull == before.hull && !home.shield && home.credits == before.credits && home.rounds == before.rounds);
}

void fleetTransfer()
{
    using Action = StationAction;
    using Result = StationResult;
    constexpr auto pinhole = shipModel("phoenix");
    PilotAccount account;
    assert(account.open({}, ProfileKind::Server, PilotStart::Automation));
    auto& p = account.profile;
    p.cargo[6] = 2;
    p.revision = 1;
    p.boosts.groups[EngineBoost] = {FoundryBalance::Jadesteel, 10, 23};
    const auto parked = shipLoadout(p, Waymark);
    assert(applyStation(p, {}, {}, Action::BuyShip, 2) == Result::Ok);
    assert(applyStation(p, {}, {}, Action::SwitchShip, 3) == Result::Ok);
    assert(applyStation(p, {}, {}, Action::BuyTern, 4) == Result::Ok);
    assert(applyStation(p, {}, {}, Action::FitTern, 5) == Result::Ok);
    p.cargo[0] = 99;
    p.boosts.groups[EngineBoost] = {FoundryBalance::Sunsteel, 1, 58};
    assert(p.valid());

    SectorWorld world;
    world.bind(0, 1);
    account.equip(world.pilot(0), true);
    Ship ships[Capacity]{{1}};
    auto& ship = ships[0];
    place(ship, OuterPatrolGate);
    Input commands[Capacity]{};
    auto& cmd = commands[0];
    cmd.action = std::uint32_t(Action::Jump);
    cmd.request = 1;
    cmd.batches = 2;
    assert(account.request(cmd, ship, world.pilot(0), 0, 0) && account.result == Result::Ok);
    world.advance(ships, commands, {});
    assert(account.settle(world.pilot(0)));
    auto view = observe(world.fight(0), 0);
    account.describe(view);
    assert(validOwner(view, ship) && ship.model == pinhole && ship.map == 1 && ship.speed == 3840);
    assert(view.contacts[0].species == Species::Skirmisher && view.yard.active == pinhole);
    assert(view.hold == p.cargo && view.lasers == 1 && view.boosts.groups[EngineBoost].elapsed == 59);

    // Both sides consume the final boosted tick in the destination's field.
    Prediction prediction;
    cmd = {};
    cmd.forward = cmd.boost = 1;
    cmd.life = ship.life;
    prediction.predict(cmd, {});
    assert(prediction.reconcile(ship, 0, sectorField(ship.map, {}), view.boosts.groups[EngineBoost]));
    world.advance(ships, commands, {});
    assert(account.settle(world.pilot(0)));
    assert(ship.speed == 3200 && ship.speed == prediction.ship.speed && ship.vx == prediction.ship.vx);
    assert(ship.x == prediction.ship.x && ship.jumpCooldown == prediction.ship.jumpCooldown);
    assert(!p.boosts.groups[EngineBoost].remaining);

    // Local coordinates alone cannot grant Outpost service on another map.
    place(ship, Outpost01);
    account.wait = 0;
    cmd.action = std::uint32_t(Action::SwitchShip) + Waymark;
    cmd.request = 2;
    cmd.transaction = 6;
    assert(account.request(cmd, ship, world.pilot(0), 0, 0) && account.result == Result::OutOfService);
    world.pilot(0).respawn = 1;
    world.pilot(0).hull = 0;
    cmd = {};
    world.advance(ships, commands, {});
    view = observe(world.fight(0), 0);
    account.describe(view);
    assert(validOwner(view, ship) && !ship.map && ship.model == pinhole && ship.life == 2);
    assert(view.pilotHull == 104000 && view.hold[0] == 99 && view.contacts[0].species == Species::Sentinel);
    assert(view.yard.parked[Waymark].boosts.groups == parked.boosts.groups);
    assert(view.yard.parked[Waymark].cargo == parked.cargo);
}

void flyNetwork()
{
    using Result = StationResult;
    Ship ship{1};
    SentinelPilot pilot{};
    pilot.id = ship.id;
    ship.energy = 71.f;
    assert(transfer(ship, pilot, 0, LastLight) == Result::Invalid);
    assert(transfer(ship, pilot, 0, 1) == Result::OutOfRange);
    ship.docked = 1;
    assert(transfer(ship, pilot, 0, 1) == Result::Docked);
    ship.docked = 0;
    pilot.respawn = 1;
    assert(transfer(ship, pilot, 0, 1) == Result::Dead);
    pilot.respawn = 0;
    // The full Map One flight path with the exported colliders has a
    // separate regression in flight_autopilot. Start here at its exit.
    place(ship, OuterPatrolGate);
    pilot.contributed = true;
    pilot.rockets.pendingCount = 1;
    pilot.rockets.loaded = 2;
    pilot.shield = 614.;
    assert(transfer(ship, pilot, 0, 1) == Result::Ok);
    assert(!pilot.contributed && !pilot.rockets.pendingCount && !pilot.rockets.loaded);
    assert(ship.map == 1 && ship.life == 1 && pilot.life == 1 && ship.energy == 71.f && pilot.shield == 614.);
    assert(transfer(ship, pilot, 0, 0) == Result::Stabilizing);
    const auto position = ship.position();
    Input stale{};
    stale.forward = 1;
    simulate(ship, stale, {});
    assert((position - ship.position()).squared() == 0.);
    for (unsigned destination : {2u, 3u, LastLight, 3u, 1u, 0u})
    {
        const auto* exit = SectorRoutes::link(ship.map, destination);
        assert(exit);
        const Field field = sectorField(ship.map, {});
        FlightAutopilot planner;
        planner.start(ship, int(destination));
        for (int tick = 0; tick < 6000 && planner.enabled(); ++tick)
        {
            const auto cmd = planner.command(ship, field, int(destination), exit->position);
            simulate(ship, cmd, field);
        }
        assert(planner.status() == FlightAutopilot::Status::Arrived);
        // Turning around at Last Light leaves the pilot beside the same gate.
        for (int tick = 0; tick < 120 && ship.jumpCooldown; ++tick)
        {
            Input idle;
            idle.life = ship.life;
            simulate(ship, idle, field);
        }
        assert(transfer(ship, pilot, 0, destination) == Result::Ok);
        assert(ship.map == destination && ship.life == pilot.life);
    }
    assert(!ship.map && ship.life == 7);
}
}

int main()
{
    separateMaps();
    remoteBerth();
    fleetTransfer();
    flyNetwork();
    assert(!find(4) && !find(5) && !find(6) && !find(None));
    assert(!firstHop(4, 0) && !firstHop(0, 5) && !firstHop(None, 0));
    assert(!link(0, 3) && !link(1, LastLight));
    assert(protectedArea(0, Outpost01) && !protectedArea(1, Outpost01));
    // Godot network_maps order. Each entry is the expected first gate.
    constexpr std::uint32_t expected[][5] = {
        {None, 1, 1, 1, 1}, {0, None, 2, 3, 3}, {1, 1, None, 3, 3},
        {1, 1, 2, None, LastLight}, {3, 3, 3, 3, None}
    };
    for (std::size_t i = 0; i < Sectors.size(); ++i)
        for (std::size_t j = 0; j < Sectors.size(); ++j)
        {
            const auto* hop = firstHop(Sectors[i].id, Sectors[j].id);
            assert((hop ? hop->destination : None) == expected[i][j]);
        }
    for (const auto& gate : Gates)
    {
        const auto* entry = link(gate.destination, gate.source);
        assert(entry && link(gate.source, gate.destination) == &gate);
        assert(nearby(gate.source, gate.position + Vector{5000., 0, 0}) == &gate);
        assert(!nearby(gate.source, gate.position + Vector{5000.01, 0, 0}));
        assert(protectedArea(gate.source, gate.position + Vector{7500., 0, 0}));
        assert(!protectedArea(gate.source, gate.position + Vector{7500.01, 0, 0}));
        for (int slot = 0; slot < Capacity; ++slot)
        {
            Ship ship{std::uint32_t(slot + 1)};
            ship.vx = 4000.f;
            ship.energy = 34.f;
            ship.boost = 1;
            place(ship, arrival(*entry, slot));
            assert(ship.energy == 34.f && !ship.boost && !ship.velocity().squared());
            assert(nearby(gate.destination, ship.position()) == entry);
            assert(protectedArea(gate.destination, ship.position()));
            const auto inward = MapOneOrigin - ship.position();
            assert(rotate(ship, {1, 0, 0}).dot(inward) / std::sqrt(inward.squared()) > .99999);
            for (int other = 0; other < slot; ++other)
                assert((ship.position() - arrival(*entry, other)).squared() > 599. * 599.);
        }
    }
}
