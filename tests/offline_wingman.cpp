#include "../Unreal/Source/Dorbit/OfflineWingman.h"
#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include <cassert>

using namespace DorbitFlight;

namespace
{
struct Guest
{
    SectorWorld world;
    PilotAccount account;
    OfflineWingman wing;
    Ship ships[Capacity]{{1}};
    Ship& leader = ships[0];
    Input inputs[Capacity]{};
    Field field{};

    Guest()
    {
        world.bind(0, leader.id);
        assert(account.open({}, ProfileKind::Offline, PilotStart::Automation));
        account.equip(world.pilot(0), true);
    }

    SentinelPilot& bot() { return world.pilot(wing.Slot); }

    void tick(int count = 1)
    {
        while (count-- > 0)
        {
            inputs[0].life = leader.life;
            assert(account.request(inputs[0], leader, world.pilot(0), 0, 0));
            wing.advance(world, ships, inputs, field);
            assert(inputs[wing.Slot].valid());
            if (leader.id)
            {
                account.progress(leader, world.pilot(0));
                assert(account.settle(world.pilot(0)));
            }
        }
    }

    void quiet()
    {
        for (auto& enemy : world.fight(0).enemies) enemy.respawn = 10000;
    }
};

void steering()
{
    Ship leader{1}, ship{2};
    leader.yaw = 90;
    leader.pitch = 60;
    const Vector rotated{-3500, 2500, 300};
    assert((WingmanBrain::wing(leader) - rotated).squared() < 1.e-6);
    leader.yaw = leader.pitch = 0;
    WingmanBrain brain;
    SentinelRules fight;
    auto& a = fight.enemies[0];
    auto& b = fight.enemies[1];
    a.position = {25000, 0, 0};
    auto cmd = brain.think(ship, leader, fight);
    assert(cmd.fire && cmd.target == 1 && cmd.forward == 1 && !cmd.boost);
    b.position = {5000, 0, 0};
    a.position.x = 49000;
    cmd = brain.think(ship, leader, fight);
    assert(cmd.target == 1 && cmd.boost);
    a.position.x = 50001;
    cmd = brain.think(ship, leader, fight);
    assert(cmd.target == 2 && cmd.forward == -1);
    b.position.x = 20000;
    cmd = brain.think(ship, leader, fight);
    assert(cmd.right == 1 && !cmd.forward);
    b.respawn = 60;
    ship.x = 42000;
    assert(brain.think(ship, leader, fight).target == 1); // Self-defence.
    a.respawn = 60;
    ship.x = -20000;
    brain = {};
    for (int i = 0; i < 60; ++i)
    {
        cmd = brain.think(ship, leader, fight);
        assert(!cmd.fire && cmd.forward == 1 && cmd.boost);
    }
    for (int i = 0; i < 90; ++i)
    {
        cmd = brain.think(ship, leader, fight);
        assert(cmd.forward == -1 && cmd.up == 1 && !cmd.boost);
    }
    assert(brain.think(ship, leader, fight).forward == 1);
    leader.rescue = 1;
    cmd = brain.think(ship, leader, fight);
    assert(!cmd.forward && !cmd.fire && !brain.target && !brain.pace);
}

void flight()
{
    Guest g;
    g.quiet();
    g.leader.docked = 1;
    g.tick();
    assert(g.wing.enabled && !g.wing.flying() && !g.bot().id);
    g.leader.docked = 0;
    const Collider tower{WingmanBrain::wing(g.leader), {500, 500, 500}, 0};
    g.field = {&tower, 1};
    g.tick();
    assert(g.wing.flying() && g.wing.ship.y == -3500 && g.wing.ship.speed == 4700);
    g.bot().hull -= 20000;
    g.bot().rounds -= 100;
    g.leader.docked = 1;
    g.tick();
    assert(!g.wing.flying() && !g.bot().id);
    const Collider rock{{}, {}, 8000};
    g.field = {&rock, 1};
    g.leader.docked = 0;
    g.tick(20);
    assert(!g.wing.flying());
    g.field = {};
    g.tick();
    assert(g.wing.flying() && g.bot().hull == 96000 && g.bot().rounds == 9900);
    g.leader.x = 22000;
    const Collider wall{{5500, 3500, 0}, {100, 2000, 6000}, 0};
    g.field = {&wall, 1};
    g.tick(90);
    assert(g.wing.ship.x > 5000 && g.wing.ship.x <= 5180 && std::abs(g.wing.ship.vx) < 1.);
    g.field = {};
    g.tick(8 * 60);
    assert((WingmanBrain::wing(g.leader) - g.wing.ship.position()).squared() < 6000. * 6000.);
    g.leader.x = 180000;
    g.tick(359);
    assert(g.wing.ship.x < 100000);
    g.tick();
    assert(g.wing.ship.x == 182500 && g.wing.previous.x == g.wing.ship.x);
    g.wing.enabled = false;
    g.tick();
    assert(!g.wing.flying() && !g.bot().id);
    g.wing.enabled = true;
    g.tick();
    assert(g.bot().rounds == 10000 && g.bot().hull == 116000);
    g.leader = {};
    g.tick();
    assert(!g.wing.flying() && !g.bot().id);
}

void combat(bool assist)
{
    Guest g;
    g.leader.x = 18000;
    auto& fight = g.world.fight(0);
    auto& enemy = fight.enemies[0];
    auto& pilot = g.world.pilot(0);
    constexpr auto objective = Campaign::index("heavier_resistance");
    pilot.campaign.step = g.account.profile.campaign.step = objective;
    g.inputs[0].action = std::uint32_t(StationAction::AcceptHunt);
    g.inputs[0].request = g.inputs[0].transaction = 1;
    enemy.shield = 0;
    enemy.shieldDelay = 600;
    enemy.hull = assist ? 195 : 130;
    g.tick(2);
    assert(pilot.hunt.run == 1);
    g.inputs[0] = {};
    assert(enemy.lastAttacker == g.wing.Id && enemy.target == g.wing.Id);
    assert(g.bot().volley == Volley::Fired && g.bot().rounds == 9999 && !g.bot().contributed);
    assert(g.bot().hull < 116000 && pilot.hull == 116000 && g.wing.shots == 1);
    assert(!g.account.ammunitionChanged(pilot) && !g.account.inventoryChanged(pilot));
    if (assist)
    {
        auto& cmd = g.inputs[0];
        cmd.target = 1;
        cmd.encounter = enemy.life;
        cmd.fire = 1;
        g.tick();
        cmd.fire = 0;
        assert(pilot.contributed && pilot.rounds == 9999 && enemy.target == g.wing.Id);
    }
    for (int i = 0; i < 30 && !enemy.respawn; ++i) g.tick();
    assert(enemy.respawn && g.wing.shots == 2 && g.wing.receiptTicks);
    assert(!g.bot().kills && !g.bot().credits && !g.bot().points && !g.bot().share);
    assert(!pilot.contributed && pilot.kills == unsigned(assist));
    assert(g.account.profile.hunt.progress == unsigned(assist) && !g.account.profile.points);
    assert(g.account.profile.campaign.step == objective + int(assist));
    assert(pilot.credits == (assist ? 22000u : 18000u) && g.account.profile.credits == pilot.credits);
    assert(g.wing.reward == (assist ? 1500 : 0));
    assert(bool(fight.boxes.front().ticks) == assist);
    assert(!cargoUnits(pilot.cargo));
    if (!assist) return;
    auto& box = fight.boxes.front();
    box.position = g.wing.ship.position();
    g.tick(12);
    assert(box.ticks && !cargoUnits(g.bot().cargo) && !cargoUnits(pilot.cargo));
    box.position = g.leader.position();
    g.tick(12);
    assert(!box.ticks && cargoUnits(g.account.profile.cargo));
}

void protectionAndRescue()
{
    Guest g;
    g.tick(2);
    assert(g.bot().volley == Volley::Protection && !g.bot().shots);
    g.wing.enabled = false;
    g.tick();
    g.leader.x = 18000;
    g.wing.enabled = true;
    const Collider rock{{22000, 1200, 300}, {}, 900};
    g.field = {&rock, 1};
    g.tick(2);
    assert(g.bot().volley == Volley::Blocked && g.bot().rounds == 10000);
    g.field = {};
    g.bot().hull = 1;
    g.tick();
    assert(!g.wing.flying() && g.wing.relaunch == 480 && !g.bot().id);
    assert(!g.world.fight(0).enemies[0].lastAttacker && !g.world.fight(0).enemies[0].escortAttacker);
    assert(g.account.profile.credits == 18000);
    g.world.pilot(0).respawn = 180;
    g.tick(180);
    assert(g.leader.life == 1 && g.wing.relaunch == 300 && !g.wing.flying());
    g.tick(301);
    assert(g.wing.flying() && g.bot().hull == 116000 && g.bot().rounds == 10000);
    g.quiet();
    g.bot().hull -= 1234;
    g.world.pilot(0).respawn = 180;
    g.tick(181);
    assert(g.leader.life == 2 && g.bot().hull == 116000 - 1234);
    g.leader.x = 403000;
    g.wing.ship.x = 405500;
    g.bot().shield = 0;
    g.bot().hull = 1;
    g.tick();
    assert(!g.wing.flying() && g.wing.relaunch == 480 && g.account.profile.credits == 18000);
}

void travel()
{
    Guest g;
    SectorRoutes::place(g.leader, OuterPatrolGate);
    g.tick();
    g.bot().hull -= 10000;
    g.bot().rounds -= 50;
    for (unsigned destination : {1u, 2u, 3u, SectorRoutes::LastLight, 3u, 1u, 0u})
    {
        auto& old = g.world.fight(0);
        old.enemies[0].lastAttacker = g.wing.Id;
        const auto* gate = SectorRoutes::link(g.leader.map, destination);
        SectorRoutes::place(g.leader, gate->position);
        g.leader.jumpCooldown = 0;
        assert(transfer(g.leader, g.world.pilot(0), 0, destination) == StationResult::Ok);
        if (!destination)
        {
            const Collider blocked{g.leader.position(), {}, 8000};
            g.field = {&blocked, 1};
            g.tick(20);
            assert(!g.wing.flying() && !g.bot().id && !old.pilots[g.wing.Slot].id);
            g.field = {};
        }
        g.tick();
        assert(!old.enemies[0].lastAttacker && !old.pilots[g.wing.Slot].id);
        assert(g.wing.flying() && g.wing.ship.map == destination);
        assert(&g.world.fight(0) == &g.world.fight(g.wing.Slot));
        assert((g.wing.ship.position() - g.leader.position()).squared() < 10000. * 10000.);
        assert(g.bot().escort && g.bot().hull == 106000 && g.bot().rounds == 9950);
    }
    SectorRoutes::place(g.leader, Expedition::location(0, Expedition::Beacon));
    g.leader.jumpCooldown = 0;
    assert(transfer(g.leader, g.world.pilot(0), 0, 0, {2}) == StationResult::Ok);
    g.tick();
    assert(g.wing.flying() && !g.wing.ship.map && g.bot().hull == 106000 && g.bot().rounds == 9950);
    assert((g.wing.ship.position() - g.leader.position()).squared() < 10000. * 10000.);
    assert(!(g.wing.previous - g.wing.ship.position()).squared());
}
}

int main()
{
    steering();
    flight();
    combat(false);
    combat(true);
    protectionAndRescue();
    travel();
}
