#include "../Unreal/Source/Dorbit/SectorWorld.h"
#include "../Unreal/Source/Dorbit/GateNavigation.h"
#include "../Unreal/Source/Dorbit/OfflineWingman.h"
#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>

using namespace DorbitFlight;
namespace G = GalaxyGates;
using S = StationResult;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "gate_play:%d %s\n", __LINE__, #__VA_ARGS__); std::exit(1); } } while (false)

namespace
{
struct Trial
{
    SectorWorld world;
    Ship ships[Capacity]{};
    Input commands[Capacity]{};
    PilotAccount accounts[2]{};

    Trial() { world.seed(701); }

    void join(int slot, unsigned id, const char* file = "")
    {
        ships[slot] = Ship{id};
        world.bind(slot, id, {100u + unsigned(slot), 42});
        auto& a = accounts[slot];
        a = {};
        REQUIRE(a.open(file, slot ? ProfileKind::Server : ProfileKind::Offline, PilotStart::Automation));
        a.equip(world.pilot(slot), true);
    }

    void tick(int count = 1)
    {
        while (count-- > 0)
        {
            world.advance(ships, commands, {});
            for (int i = 0; i < 2; ++i)
            {
                if (!ships[i].id) continue;
                auto& p = world.pilot(i);
                accounts[i].progress(ships[i], p);
                REQUIRE(accounts[i].settle(p));
                if (accounts[i].wait) --accounts[i].wait;
            }
            commands[0] = commands[1] = {};
        }
    }

    EncounterView view(int slot = 0)
    {
        auto result = world.view(slot);
        accounts[slot].describe(result);
        REQUIRE(validOwner(result, ships[slot]) && validRoster(result, ships[slot].map));
        return result;
    }

    void order(int slot, unsigned action, S expected, unsigned batches = 1)
    {
        auto& a = accounts[slot];
        tick(a.wait);
        auto& ship = ships[slot];
        Input input;
        input.life = ship.life;
        input.request = a.handled + 1;
        input.transaction = a.profile.revision + 1;
        input.action = action;
        input.batches = batches;
        REQUIRE(input.valid() && a.request(input, ship, world.pilot(slot), slot, 600, &world.gates));
        REQUIRE(a.result == expected);
        tick();
    }

    void enter(int slot, const G::Definition& gate)
    {
        SectorRoutes::place(ships[slot], gate.portal);
        order(slot, 270, S::Ok, gate.map + 1);
        REQUIRE(ships[slot].map == gate.map && ships[slot].jumpCooldown == 119);
        REQUIRE(view(slot).gate.entered);
        REQUIRE((ships[slot].position() - G::Exit).squared() < 3500. * 3500.);
    }

    // Place a test pilot at a live contact. Use normal movement, locks and awards.
    void aim(int slot, unsigned index)
    {
        auto& p = world.pilot(slot);
        auto& unit = world.fight(slot).enemies[index];
        auto& ship = ships[slot];
        SectorRoutes::place(ship, unit.position - Vector{500.,0.,0.});
        ship.yaw = ship.pitch = 0;
        p.reload = 0;
        auto& cmd = commands[slot];
        cmd.life = ship.life;
        cmd.target = index + 1;
        cmd.encounter = unit.life;
        cmd.fire = 1;
        REQUIRE(cmd.valid(rosterSize(ship.map)));
    }

    void shoot(int slot, unsigned index)
    {
        aim(slot, index);
        tick();
        REQUIRE(world.pilot(slot).volley == Volley::Fired);
    }

    void destroy(unsigned index, int slot = 0)
    {
        auto& p = world.pilot(slot);
        const auto kills = p.kills;
        p.fittedDamage = 2000000.;
        shoot(slot, index);
        REQUIRE(p.kills == kills + 1 && world.fight(slot).enemies[index].respawn);
    }

    void die(int slot)
    {
        SectorRoutes::place(ships[slot], {130000,0,0});
        world.pilot(slot).shield = 0;
        world.pilot(slot).hull = 1;
        tick();
        REQUIRE(ships[slot].rescue && !ships[slot].map);
    }
};

void protocol()
{
    Input cmd;
    cmd.request = cmd.transaction = 1;
    for (unsigned id : {529u, 536u, UINT32_MAX})
    {
        cmd.action = id;
        REQUIRE(!cmd.valid());
    }
    for (unsigned id = 530; id <= 535; ++id)
    {
        cmd.action = id;
        REQUIRE(cmd.valid());
        cmd.batches = 2;
        REQUIRE(!cmd.valid());
        cmd.batches = 1;
    }
    cmd.target = 20;
    REQUIRE(cmd.valid() && !cmd.valid(rosterSize(0)) && !cmd.valid(rosterSize(5)));
    cmd.rocketTarget = 21;
    REQUIRE(!cmd.valid());
    G::View view{};
    REQUIRE(view.valid(0, false) && !view.valid(4, false));
    view.phase = G::Phase::Waiting;
    view.map = 4;
    view.lives = 3;
    view.ticks = 720;
    view.builder = 5;
    REQUIRE(view.valid(1, false) && !view.valid(4, false));
    view.entered = view.pilots = 1;
    REQUIRE(view.valid(4, false) && !view.valid(5, false));
    view.progress.gates[1].parts = 1000;
    REQUIRE(!view.valid(4, false));
}

void signalAndMigration()
{
    const char* file = "gate-legacy.profile";
    StationStorage::Record old{};
    old.version = 14;
    old.kind = ProfileKind::Offline;
    old.profile.campaign = {3,1};
    old.profile.jobs = {1, {2, 3, 4}, {1, 0, 2}};
    old.profile.credits = 2000;
    const auto* bytes = reinterpret_cast<const unsigned char*>(&old);
    const auto checksum = StationStorage::digestBytes(bytes, 3412);
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes), 3412);
    out.write(reinterpret_cast<const char*>(&checksum), sizeof(checksum));
    out.close();

    Trial t;
    t.join(0, 1, file);
    REQUIRE(!(t.view().jobs.state != old.profile.jobs));
    REQUIRE(t.view().campaign.state.step == 3 && !t.view().gate.progress.gates[0].parts);
    t.order(0, 533, S::NeedParts);
    t.order(0, 530, S::Ok);
    t.order(0, 530, S::SignalActive);
    auto& ship = t.ships[0];
    SectorRoutes::place(ship, OuterPatrolGate);
    t.order(0, 270, S::Ok, 2);
    auto& p = t.world.pilot(0);
    p.cargo[0] = p.holdCapacity();
    t.destroy(0);
    auto& box = t.world.fight(0).boxes[0];
    REQUIRE(box.parts[0] && box.ticks && p.credits == 2900);
    // The guaranteed operation part must remain visible even with a full hold
    // and a closer ordinary crate from another life of the same patrol.
    const auto source = box.source - 1;
    auto& ordinary = t.world.fight(0).boxes[1];
    ordinary = {ship.position(), {1}, 600, box.source};
    const auto shown = t.view();
    REQUIRE(shown.drops.parts[source] == 1 && shown.contacts[source].loot == box.units());
    REQUIRE(shown.contacts[source].drop.x == float(box.position.x));
    auto invalid = shown;
    invalid.drops.parts[source] = 8;
    REQUIRE(!validRoster(invalid, ship.map));
    invalid = shown;
    invalid.contacts[source].loot = 0;
    REQUIRE(!validRoster(invalid, ship.map));
    ordinary.parts = {0, 1, 1};
    REQUIRE(t.view().drops.parts[source] == 6);
    REQUIRE(std::string_view(G::DropView::names(6)) == "Korrath + Sylith");
    ordinary = {};
    SectorRoutes::place(ship, box.position);
    t.tick(12);
    REQUIRE(!box.parts[0] && box.ticks && p.gates.gates[0].progress >= 1);
    REQUIRE(!t.view().drops.parts[source] && t.view().contacts[source].loot);
    REQUIRE(p.cargo[0] == p.holdCapacity());
    box.parts[0] = 8 - p.gates.gates[0].progress;
    t.tick(12);
    REQUIRE(p.points == 2 && p.credits == 12900);
    t.join(0, 2, file);
    const auto stock = t.view().gate.progress.gates[0];
    REQUIRE(!(t.view().jobs.state != old.profile.jobs));
    REQUIRE(stock.parts == 12 && stock.signal == G::SignalState::Done && !stock.progress);
    REQUIRE(!std::remove(file));
}

void blockedFlagship(const G::Definition& gate)
{
    SentinelRules fight;
    fight.sector = gate.map;
    fight.enemies.clear();
    for (unsigned i = 0; i < gate.size(); ++i)
        fight.enemies.emplace_back(i + 1, rosterSlot(gate.map, i)).respawn = 1;
    auto& boss = fight.enemies.back();
    boss.respawn = 0;
    SentinelInput inputs[Capacity]{};
    inputs[0].id = 42;
    inputs[0].position = {18000, 0, 0};
    int blocked = 0;
    for (int tick = 0; tick < 120 && !blocked; ++tick)
        fight.step(inputs, [&](Vector, Vector) { ++blocked; return false; });
    REQUIRE(blocked == 1 && boss.boss.canFire && !boss.shots);
    REQUIRE(!boss.tactics.sidestep && boss.tactics.focus == inputs[0].id);

    // Stay exactly 300 m away until the normal special cooldown elapses.
    // The flagship never runs the ordinary patrol sidestep countdown.
    for (int tick = 0; tick < 600 && !boss.launches; ++tick)
    {
        inputs[0].position = boss.position + Vector{30000, 0, 0};
        fight.step(inputs, [](Vector, Vector) { return true; });
    }
    REQUIRE(boss.launches == 1 && boss.travel > 0.);
    auto& escort = fight.enemies.front();
    escort.respawn = 0;
    escort.position = boss.position + Vector{0, 6800, 0};
    fight.step(inputs, [](Vector, Vector) { return true; });
    REQUIRE(escort.tactics.screen.squared() > 0.);
}

void offlineEscort()
{
    Trial t;
    t.join(0, 1);
    const auto& gate = G::Catalog[0];
    t.world.pilot(0).gates.gates[0].parts = gate.cost;
    t.tick();
    t.order(0, 533, S::Ok);
    OfflineWingman wing;
    auto tick = [&]() { wing.advance(t.world, t.ships, t.commands, {}); };
    tick();
    REQUIRE(wing.flying());
    auto& ship = t.ships[0];
    SectorRoutes::place(ship, gate.portal);
    REQUIRE(t.world.gates.jump(ship, t.world.pilot(0), 0, gate.map) == S::Ok);
    for (int i = 0; i < 120; ++i) tick();
    REQUIRE(!wing.flying() && !t.ships[wing.Slot].id && t.view().gate.pilots == 1);
    REQUIRE(t.world.gates.jump(ship, t.world.pilot(0), 0, 0) == S::Ok);
    tick();
    REQUIRE(wing.flying() && !wing.ship.map && !t.view().gate.pilots);

    // An AI ship at the centre of a drop must leave the parts for a real pilot.
    SentinelRules fight;
    fight.sector = 1;
    fight.bind(1, 2);
    fight.pilots[1].escort = true;
    SentinelInput inputs[Capacity]{};
    inputs[1].id = 2;
    fight.boxes[0] = {{}, {}, 60, 1, {1, 0, 0}};
    for (int i = 0; i < 12; ++i) fight.step(inputs, [](Vector, Vector) { return true; });
    REQUIRE(fight.boxes[0].parts[0] == 1 && !fight.pilots[1].gates.gates[0].parts);
}

void completedRun(const G::Definition& gate, std::ofstream& snapshots)
{
    const char* file = "gate-victory.profile";
    Trial t;
    t.join(0, 3, file);
    t.join(1, 4);
    // Keep distinct private M5 survey records through arena entry and exit.
    for (int i = 0; i < 2; ++i)
    {
        auto& chart = t.world.pilot(i).expedition;
        chart.signals = chart.archive = Expedition::State::bit(4, i);
    }
    t.tick();
    t.order(0, 511, S::Ok);
    t.order(1, 512, S::Ok);
    t.order(1, 530, S::Ok);
    Ship observer{99};
    SectorRoutes::place(observer, gate.portal);
    REQUIRE(!G::departure(observer, 0));
    REQUIRE(G::departure(observer, gate.map)->destination == gate.map);
    const auto offset = gate.map - G::Vashar;
    REQUIRE(offset < t.world.pilot(0).gates.gates.size());
    t.world.pilot(0).gates.gates[offset] = {gate.cost, G::SignalState::Done, 0};
    t.tick();
    t.order(0, 533 + offset, S::Ok);
    REQUIRE(t.view().gate.progress.gates[offset].parts == 0);
    REQUIRE(t.view().gate.progress.gates[offset].signal == G::SignalState::Available);
    t.order(1, 533 + offset, S::GateBusy);
    t.order(0, 270, S::OutOfRange, gate.map + 1);
    REQUIRE(t.view().gate.ticks == G::FirstDelay);
    REQUIRE(t.world.gates.run.protects(0, gate.portal));
    t.enter(1, gate);
    t.enter(0, gate);
    REQUIRE(!G::departure(t.ships[0], gate.map)->destination);
    REQUIRE(!t.world.gates.run.protects(gate.map, G::Exit));
    t.order(0, 270, S::Stabilizing);
    REQUIRE(t.view().gate.pilots == 2);
    auto invalid = t.view();
    invalid.contacts[gate.size() - 1].respawn = 0;
    REQUIRE(!validRoster(invalid, gate.map));
    invalid = t.view();
    invalid.jobs.activity.reserved = 1;
    REQUIRE(!validOwner(invalid, t.ships[0]));
    invalid = t.view();
    invalid.gate.map = 0;
    REQUIRE(!validOwner(invalid, t.ships[0]));
    invalid = t.view();
    invalid.expedition.slot = 0;
    invalid.expedition.ticks = 1;
    REQUIRE(!validOwner(invalid, t.ships[0]));
    t.order(0, 270, S::GateClosed, gate.map + 1);
    REQUIRE(t.ships[0].map == gate.map && !t.view().expedition.ticks);
    const auto field = sectorField(gate.map, {});
    REQUIRE(field.count == 24 && !clearSegment(field, field.shapes[0].position, G::Exit));
    t.tick(120);
    t.order(1, 270, S::Ok);
    REQUIRE(!t.ships[1].map && t.view(1).gate.entered && t.view(1).gate.pilots == 1);
    auto& fight = t.world.fight(0);
    unsigned bounties = 0;
    for (unsigned wave = 1; wave <= gate.waves; ++wave)
    {
        t.tick(t.view().gate.ticks);
        const auto view = t.view();
        REQUIRE(view.gate.wave == wave && view.gate.phase == G::Phase::Fighting);
        REQUIRE(!view.gate.canMark(gate.map) && t.view(1).gate.canMark(0));
        const auto counts = gate.counts(wave, 1);
        unsigned live = 0;
        for (auto& unit : fight.enemies)
        {
            if (unit.respawn) continue;
            ++live;
            REQUIRE(unit.life == t.world.gates.run.life(unit.id - 1));
            REQUIRE(G::clear(field, unit.position, unit.flagship() ? 4000. : 1500.));
            unit.reload = 600;
        }
        REQUIRE(live == counts.runners + counts.guards + counts.boss);
        if (counts.boss)
        {
            // Exercise the Python TCP reader with the actual final-wave
            // layouts for the fighter and the entrant who returned to M1.
            for (int i = 0; i < 2; ++i)
            {
                Snapshot packet{};
                packet.owner = t.ships[i].id;
                std::copy_n(t.ships, Capacity, packet.ships);
                restrictToSector(packet, t.ships[i].map);
                packet.encounter = t.view(i);
                if (snapshots.is_open())
                    REQUIRE(snapshots.write(reinterpret_cast<const char*>(&packet), sizeof(packet)));
            }
            const auto& boss = view.contacts[gate.size() - 1];
            REQUIRE(boss.id == gate.size() && boss.life && !boss.respawn);
            invalid = view;
            invalid.contacts[gate.size() - 1].species = Species::Sentinel;
            REQUIRE(!validRoster(invalid, gate.map));
            invalid = view;
            invalid.gate.phase = G::Phase::Interval;
            REQUIRE(!validRoster(invalid, gate.map));
        }
        if (wave == 1) t.order(0, 270, S::Sealed);
        for (unsigned i = 0; i < fight.enemies.size(); ++i)
        {
            if (fight.enemies[i].respawn) continue;
            bounties += fight.enemies[i].stats().reward;
            t.destroy(i);
        }
        REQUIRE(t.view().gate.phase == (wave == gate.waves ? G::Phase::Victory : G::Phase::Interval));
    }
    for (int i = 0; i < 2; ++i)
    {
        const auto view = t.view(i);
        REQUIRE(view.credits == 18000 + gate.reward.credits + (i ? 0 : bounties));
        REQUIRE(view.points == gate.reward.research && view.pulse[2] == gate.reward.pulseIV);
    }
    REQUIRE(t.view().gate.canMark(gate.map) && !t.view(1).gate.canMark(0));
    t.tick(G::VictoryTime);
    REQUIRE(!t.ships[0].map && !t.view().gate.map && !fight.boxes[0].ticks && !t.view().drops.closed);
    const auto returned = t.view();
    REQUIRE(returned.shotTarget == gate.size() && !returned.contacts[gate.size() - 1].id);
    invalid = returned;
    invalid.projectileTarget = gate.size();
    REQUIRE(!validRoster(invalid, 0));
    const auto earned = returned.credits;
    t.join(0, 22, file);
    REQUIRE(t.view().credits == earned && t.view().pulse[2] == gate.reward.pulseIV);
    REQUIRE(t.view().expedition.state.archive == Expedition::State::bit(4, 0));
    REQUIRE(!std::remove(file));
}

enum class AfterRescue { Dock, Disconnect, SimultaneousKills };

void sharedRescue(AfterRescue next)
{
    Trial t;
    t.join(0, 1);
    t.join(1, 2);
    if (next == AfterRescue::SimultaneousKills)
    {
        t.world.pilot(1).campaign = {std::uint8_t(Campaign::index("first_contact"))};
        for (auto action : {541u, 542u, 540u}) t.order(1, action, S::Ok);
    }
    const auto& gate = G::Catalog[0];
    t.world.pilot(0).gates.gates[0].parts = gate.cost;
    t.tick();
    t.order(0, 533, S::Ok);
    t.enter(0, gate);
    t.enter(1, gate);
    t.tick(t.view().gate.ticks);
    for (unsigned i = 0; i < 3; ++i) t.shoot(1, i);
    REQUIRE(t.world.pilot(1).contributed == 7);
    t.die(1);
    REQUIRE(t.view(1).gate.lives == 2 && t.view().gate.pilots == 1);
    REQUIRE(!t.world.pilot(1).contributed);
    t.destroy(0);
    REQUIRE(t.ships[1].rescue && t.view(1).kills == 1 && t.view(1).credits == 18000 - 10 + 750);
    REQUIRE(t.world.pilot(1).arenaContributed == 6);
    REQUIRE(t.view().credits == 18750 && t.view().contacts[0].share == 750);
    REQUIRE(!t.view(1).share && !t.view(1).contacts[0].share);
    if (next == AfterRescue::Disconnect)
    {
        t.ships[1] = {};
        t.tick();
        t.join(1, 9); // Same key and slot, fresh combat identity.
        t.destroy(1);
        REQUIRE(!t.view(1).kills && t.view(1).credits == 18000 && t.view().contacts[1].share == 1500);
        return;
    }
    t.tick(180);
    REQUIRE(!t.ships[1].rescue);
    if (next == AfterRescue::SimultaneousKills)
    {
        // Kill the M1 Scout and the arena Shardling at the same index on one tick.
        t.world.pilot(1).fittedDamage = 2000000.;
        t.aim(1, 1);
        t.destroy(1);
        const auto home = t.view(1);
        REQUIRE(home.kills == 3 && home.credits == 18000 - 10 + 1500 + 300);
        REQUIRE(home.share == 300 && home.contacts[1].share == 300);
        REQUIRE(t.view().contacts[1].share == 750 && t.world.pilot(1).arenaContributed == 4);
        REQUIRE(home.campaign.state.progress == 1 && Hunts::count(home) == 3);
        REQUIRE(!home.hunt.progress && !Hunts::at(home, 1).progress && Hunts::at(home, 2).progress == 1);
        const auto& saved = t.accounts[1].profile;
        REQUIRE(saved.credits == home.credits && Hunts::at(saved, 2).progress == 1);
        return;
    }
    t.shoot(1, 1); // The M1 Scout and arena Shardling have the same roster index.
    t.destroy(1);
    REQUIRE(t.world.pilot(1).contributed == 2 && !t.view(1).contacts[1].share);
    REQUIRE(t.view(1).kills == 2 && t.accounts[1].profile.credits == 18000 - 10 + 1500);
    SectorRoutes::place(t.ships[1], Outpost01);
    t.tick(360);
    t.order(1, Dock, S::Ok);
    t.destroy(2);
    REQUIRE(t.view(1).kills == 2 && t.view().contacts[2].share == 1500);
}

void launchRoute()
{
    Trial t;
    t.join(0, 1);
    auto& ship = t.ships[0];
    const auto& gate = G::Catalog[0];
    t.world.pilot(0).gates.gates[0].parts = gate.cost;
    t.tick();
    REQUIRE(!t.view().gate.canMark(ship.map));
    t.order(0, Dock, S::Ok);
    t.order(0, 533, S::Ok);
    REQUIRE(ship.docked && t.view().gate.canMark(ship.map));
    t.order(0, Launch, S::Ok);
    REQUIRE(!ship.docked && G::portal(ship.map, t.view().gate.openMap())->destination == gate.map);
    t.enter(0, gate);
    REQUIRE(t.view().gate.canMark(ship.map));
}

void abandoned(const G::Definition& gate)
{
    Trial t;
    t.join(0, 1);
    const auto index = gate.map - G::Vashar;
    t.world.pilot(0).gates.gates[index].parts = gate.cost * 2;
    t.tick();
    t.order(0, 533 + index, S::Ok);
    t.tick(G::AbandonTime - 2);
    REQUIRE(t.view().gate.openMap() == gate.map && !t.view().drops.closed);
    t.tick(5);
    REQUIRE(!t.view().gate.map && t.view().drops.closed == G::DropView::Abandoned);
    REQUIRE(!G::portal(0, t.view().gate.openMap()));
    auto broken = t.view();
    broken.drops.closed = 3;
    REQUIRE(!validRoster(broken, 0));
    REQUIRE(t.view().gate.progress.gates[index].parts == gate.cost);
    t.order(0, 533 + index, S::Ok);
    REQUIRE(!t.view().gate.progress.gates[index].parts);
    REQUIRE(t.view().gate.openMap() == gate.map && !t.view().drops.closed);
    broken = t.view();
    broken.drops.closed = G::DropView::Exhausted;
    REQUIRE(!validRoster(broken, 0));
}

void returnToStation()
{
    constexpr auto withdraw = unsigned(StationAction::ReturnToStation);
    static_assert(withdraw == 572);
    Trial t;
    t.join(0, 1);
    t.join(1, 2);
    const auto& gate = G::Catalog[0];
    t.world.pilot(0).gates.gates[0].parts = gate.cost;
    t.tick();
    t.order(0, 533, S::Ok);
    t.enter(0, gate);
    t.enter(1, gate);
    t.tick(t.view().gate.ticks);
    t.shoot(1, 0);
    REQUIRE(t.world.pilot(1).contributed == 1);
    auto& ship = t.ships[1];
    const auto before = t.view(1);
    const auto life = ship.life;
    t.order(1, withdraw, S::Ok);
    REQUIRE(!ship.map && ship.docked && ship.life == life + 1);
    REQUIRE(t.view(1).gate.lives == G::Lives - 1 && t.view().gate.pilots == 1);
    REQUIRE(t.view(1).rounds == before.rounds && t.view(1).credits == before.credits);
    t.order(1, withdraw, S::Invalid);
    t.destroy(0);
    REQUIRE(t.view(1).gate.lives == G::Lives - 1 && t.view(1).kills == before.kills);
    REQUIRE(t.view(1).credits == before.credits);
    t.order(1, Launch, S::Ok);
    REQUIRE(!ship.docked && ship.life == life + 2);
    t.enter(1, gate);
    t.die(1);
    REQUIRE(ship.rescue && !ship.map && t.view(1).gate.lives == G::Lives - 2);
    t.order(1, withdraw, S::Ok);
    REQUIRE(ship.rescue && ship.docked && t.view(1).gate.lives == G::Lives - 2);
    t.order(1, Launch, S::OutOfService);
    t.tick(180);
    REQUIRE(!ship.rescue && ship.docked && t.view(1).gate.lives == G::Lives - 2);
    t.order(1, Launch, S::Ok);
    REQUIRE(!ship.docked && !ship.map);
}

void retreatAndRescue(const G::Definition& gate)
{
    Trial t;
    t.join(1, 2);
    const auto index = gate.map - G::Vashar;
    t.world.pilot(1).gates.gates[index].parts = gate.cost;
    t.tick();
    t.order(1, 533 + index, S::Ok);
    t.enter(1, gate);
    t.tick(t.view(1).gate.ticks);
    t.ships[1] = {};
    t.tick();
    t.join(1, 9);
    REQUIRE(t.view(1).gate.lives == 2);
    t.enter(1, gate);
    auto& ship = t.ships[1];
    t.shoot(1, 0);
    const auto life = t.view(1).contacts[0].life;
    t.die(1);
    REQUIRE(t.view(1).gate.lives == 1 && !t.view(1).gate.pilots);
    t.tick(180);
    REQUIRE(!ship.rescue && t.view(1).gate.lives == 1);
    REQUIRE(!t.world.pilot(1).arenaContributed);
    t.enter(1, gate);
    REQUIRE(t.view(1).contacts[0].life == life && !t.view(1).contacts[0].respawn);
    for (unsigned i = 0; i < gate.counts(1, 1).runners; ++i) t.destroy(i, 1);
    REQUIRE(t.view(1).gate.phase == G::Phase::Interval && !t.world.gates.run.life(0));
    t.tick(G::WaveDelay);
    REQUIRE(t.view(1).gate.wave == 2 && t.view(1).contacts[0].life != life);
    REQUIRE(!t.world.pilot(1).contributed && !t.view(1).contacts[0].share);
    t.ships[1] = {};
    t.tick();
    REQUIRE(!t.world.gates.run.openMap());
    t.join(1, 10);
    REQUIRE(t.view(1).drops.closed == G::DropView::Exhausted);
}
}

int main(int argc, char** argv)
{
    std::ofstream snapshots;
    if (argc == 2)
    {
        snapshots.open(argv[1], std::ios::binary);
        REQUIRE(snapshots);
    }
    protocol();
    signalAndMigration();
    offlineEscort();
    for (const auto& gate : G::Catalog)
    {
        blockedFlagship(gate);
        completedRun(gate, snapshots);
        abandoned(gate);
        retreatAndRescue(gate);
    }
    sharedRescue(AfterRescue::Dock);
    sharedRescue(AfterRescue::Disconnect);
    sharedRescue(AfterRescue::SimultaneousKills);
    launchRoute();
    returnToStation();
    std::puts("Gate arena authority passed");
}
