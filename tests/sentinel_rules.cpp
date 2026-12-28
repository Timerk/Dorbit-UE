#include "../Unreal/Source/Dorbit/Encounter.h"
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <type_traits>

using namespace DorbitFlight;

static_assert(std::is_trivially_copyable_v<SentinelState>);
static_assert(std::is_trivially_copyable_v<SentinelPilot>);
static_assert(std::is_trivially_copyable_v<SentinelBox>);

// Keep checks enabled in release builds.
#define REQUIRE(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "sentinel_rules.cpp:%d failed %s\n", __LINE__, #condition); \
    std::exit(1); } } while (false)

namespace
{
constexpr Cargo Empty{};

struct Fight : SentinelRules
{
    SentinelInput input[Capacity]{};
    bool clear = true;

    explicit Fight(double distance = 18000)
    {
        enemies[0].position = {7150, -1150, 300};
        input[0] = {1, enemies[0].position - Vector{distance, 0, 0}, {1, 0, 0}, true, enemies[0].life, 0};
        input[0].target = input[0].rocketTarget = input[0].rocketLife = 1;
    }

    void advance(int ticks = 1)
    {
        for (int i = 0; i < ticks; ++i)
            step(input, [this](Vector, Vector) { return clear; });
    }
};

void radiation()
{
    const Vector axes[] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    for (Vector axis : axes)
    {
        Fight edge;
        auto& self = edge.input[0];
        auto& pilot = edge.pilots[0];
        self.fire = false;
        self.position = MapOneOrigin + axis * 400000.;
        edge.advance(60);
        REQUIRE(!pilot.exposure && pilot.shield == 1000 && pilot.hull == 116000);
        self.position = MapOneOrigin + axis * 400100.;
        edge.advance(60);
        REQUIRE(observe(edge, 0).exposure == 60);
        REQUIRE(std::abs(pilot.hull + pilot.shield - (117000. - 1450.)) < .001);
        edge.advance(60);
        REQUIRE(std::abs(pilot.hull + pilot.shield - (117000. - 3480.)) < .001);
        self.position = MapOneOrigin;
        edge.advance();
        REQUIRE(!pilot.exposure && pilot.shieldDelay == 359);
    }
    Encounter scene;
    Ship ships[Capacity]{{1}};
    Input commands[Capacity]{};
    ships[0].z = 400100;
    ships[0].vz = 4100;
    scene.fight.bind(0, 1);
    auto& pilot = scene.fight.pilots[0];
    pilot.credits = 19;
    scene.advance(ships, commands, {});
    REQUIRE(ships[0].z > 400100 && ships[0].vz > 0 && pilot.hull < 116000);
    for (int i = 0; i < 1200 && !pilot.respawn; ++i) scene.advance(ships, commands, {});
    REQUIRE(pilot.respawn == 180 && pilot.credits == 9);
    for (int i = 0; i < 180; ++i) scene.advance(ships, commands, {});
    REQUIRE(!pilot.exposure && pilot.life == 1 && pilot.credits == 9 && pilot.shield == 1000);
    REQUIRE(ships[0].position().squared() == 0 && pilot.hull == 116000);
}

void encounterGates()
{
    Encounter scene;
    Ship ships[Capacity]{};
    Input commands[Capacity]{};
    ships[0].id = 1;
    auto& pilot = scene.fight.pilots[0];
    auto& input = commands[0];
    input.fire = input.target = input.encounter = 1;
    scene.advance(ships, commands, {});
    REQUIRE(pilot.volley == Volley::Protection && pilot.rounds == 100);
    ships[0].x = 13500;
    scene.advance(ships, commands, {});
    REQUIRE(pilot.volley == Volley::Protection && pilot.rounds == 100);
    ships[0].x = 16800;
    ships[0].vx = 28100;
    ships[0].cruising = 1;
    scene.advance(ships, commands, {});
    REQUIRE(ships[0].braking && pilot.volley == Volley::Cruise && pilot.rounds == 100);
    const Collider box{{15000, 0, 0}, {100, 100, 100}, 0};
    REQUIRE(!clearSegment({&box, 1}, {}, {20000, 0, 0}));
    REQUIRE(clearSegment({&box, 1}, {}, {1000, 0, 0}));
    Fight recovery;
    recovery.input[1] = recovery.input[0];
    recovery.input[1].id = 2;
    recovery.input[1].position.x -= 6000;
    recovery.bind(0, 1);
    recovery.pilots[0].contributed = true;
    recovery.pilots[0].respawn = 1;
    recovery.input[0].fire = false;
    recovery.advance();
    REQUIRE(recovery.pilots[0].life == 1 && recovery.pilots[0].contributed);
    REQUIRE(recovery.pilots[0].shield == 1000 && recovery.pilots[0].hull == 116000);
    REQUIRE(recovery.enemies[0].target == 2);
    Fight far(30000);
    far.advance(45 + 60 + 24 + 36);
    REQUIRE(far.enemies[0].phase == LancePhase::Idle && observe(far, 0).incoming);
    far.input[0].protectedZone = true;
    const auto hull = far.pilots[0].hull;
    far.advance(30);
    REQUIRE(far.pilots[0].hull == hull);
}

void volleyGates()
{
    Fight fight;
    auto& p = fight.pilots[0];
    auto& input = fight.input[0];
    fight.bind(0, 1, 4, 3);
    auto reject = [&](Volley reason)
    {
        const int rounds = p.rounds;
        fight.advance();
        REQUIRE(p.volley == reason && p.rounds == rounds && !p.reload && !p.shots);
        REQUIRE(!p.contributed && !fight.enemies[0].target);
        REQUIRE(fight.enemies[0].hull == 4000 && fight.enemies[0].shield == 2000);
    };
    reject(Volley::Ammo);
    p.rounds = 4;
    p.lasers = 0;
    reject(Volley::Unfitted);
    p.lasers = 5;
    reject(Volley::Unfitted);
    p.lasers = 4;
    p.multiplier = 0;
    reject(Volley::Unfitted);
    p.multiplier = 2;
    input.encounter = 0;
    reject(Volley::Stale);
    input.encounter = fight.enemies[0].life;
    input.life = 1;
    reject(Volley::Stale);
    input.life = 0;
    input.forward = {};
    reject(Volley::Arc);
    input.forward = {1, 4, 0};
    reject(Volley::Arc);
    input.forward = {1, 0, 0};
    input.position = fight.enemies[0].position;
    reject(Volley::TooClose);
    input.position.x -= 31001;
    reject(Volley::Range);
    ++input.position.x;
    fight.clear = false;
    reject(Volley::Blocked);
    fight.clear = true;
    fight.advance();
    REQUIRE(p.volley == Volley::Fired && !p.rounds && p.reload == 26 && p.contributed);
    REQUIRE(fight.enemies[0].shield == 1584 && fight.enemies[0].hull == 3896);
    fight.advance(25);
    REQUIRE(p.volley == Volley::Reload && p.reload == 1 && p.shots == 1);
    fight.advance();
    REQUIRE(p.volley == Volley::Ammo && !p.reload && p.shots == 1);
    p.lasers = p.rounds = 1;
    fight.advance();
    REQUIRE(p.shots == 2 && !p.rounds && fight.enemies[0].shield == 1480 && fight.enemies[0].hull == 3870);

    Fight starter;
    starter.bind(0, 1, 1, 10000, 1);
    starter.advance();
    REQUIRE(starter.enemies[0].shield == 1948 && starter.enemies[0].hull == 3987);
    REQUIRE(starter.pilots[0].rounds == 9999);
}

void openingFight()
{
    Fight fight;
    auto& p = fight.pilots[0];
    auto& input = fight.input[0];
    auto& enemy = fight.enemies[0];
    input.position = {}; // Launch pad, looking down +X.
    input.fire = false;
    fight.advance(600);
    REQUIRE(p.hull == 116000 && !enemy.target);
    input.fire = true;
    fight.advance(1 + 4 * 26);
    REQUIRE(p.shots == 5 && enemy.shield == 0 && enemy.hull == 3400);
    fight.advance(7 * 26);
    REQUIRE(p.shots == 12 && p.rounds == 52 && p.hull > 0);
    REQUIRE(p.credits == 1500 && p.share == 1500 && p.kills == 1 && !p.contributed);
    REQUIRE(enemy.hull == 0 && enemy.respawn == 720 && enemy.travel == 0);
    const auto& box = fight.boxes.front();
    const auto loot = box.cargo;
    REQUIRE(p.cargo == Empty && box.ticks == 10800 && (box.position - enemy.position).squared() == 0);
    REQUIRE(cargoUnits(loot) >= 23 && cargoUnits(loot) <= 38);
    input.position = box.position - Vector{1201, 0, 0};
    fight.advance();
    REQUIRE(p.cargo == Empty);
    ++input.position.x;
    fight.advance(11);
    REQUIRE(p.cargo == Empty && box.cargo == loot);
    fight.advance();
    REQUIRE(p.cargo == loot && box.cargo == Empty && !box.ticks);
    fight.advance(706);
    REQUIRE(p.cargo == loot && enemy.respawn == 1);
    fight.advance();
    REQUIRE(enemy.hull == 4000 && enemy.shield == 2000 && enemy.life == input.encounter + 1);
    fight.advance();
    REQUIRE(p.volley == Volley::Stale && p.shots == 12 && p.kills == 1 && p.credits == 1500);
    input.encounter = enemy.life;
    fight.advance(1 + 11 * 26);
    REQUIRE(p.shots == 24 && p.kills == 2 && p.credits == 3000 && p.rounds == 4);
    const auto second = box.cargo;
    p.cargo = {399};
    fight.advance();
    REQUIRE(cargoUnits(p.cargo) == 400 && cargoUnits(box.cargo) == cargoUnits(second) - 1);
    REQUIRE(p.cargo[4] == 1 && box.cargo[4] == second[4] - 1);
    fight.advance(10798);
    REQUIRE(box.ticks == 1 && cargoUnits(box.cargo) == cargoUnits(second) - 1);
    fight.advance();
    REQUIRE(!box.ticks && box.cargo == Empty && cargoUnits(p.cargo) == 400);
}

void lance()
{
    Fight fight;
    fight.advance();
    fight.input[0].fire = false;
    REQUIRE(fight.pilots[0].shield == 0 && fight.pilots[0].hull == 112000);
    fight.advance(44);
    REQUIRE(fight.enemies[0].shots == 1);
    fight.advance(44);
    REQUIRE(fight.enemies[0].shots == 2 && fight.enemies[0].phase == LancePhase::Idle);
    Fight cover = fight;
    cover.clear = false;
    cover.advance(120);
    REQUIRE(cover.enemies[0].phase == LancePhase::Idle && cover.enemies[0].shots == 2);
    fight.advance();
    REQUIRE(fight.enemies[0].phase == LancePhase::WindUp && fight.enemies[0].phaseTicks == 60);
    Fight crossing = fight;
    crossing.input[0].velocity.y = 4100.;
    for (int i = 0; i < 120; ++i)
    {
        crossing.input[0].position.y += 4100. / 60.;
        crossing.advance();
    }
    REQUIRE(crossing.pilots[0].hull == 82000); // Steady flight is led.
    fight.advance(60);
    REQUIRE(fight.enemies[0].phase == LancePhase::Locked && fight.enemies[0].phaseTicks == 24);
    Fight dodge = fight;
    dodge.input[0].velocity.y = 4100.;
    for (int i = 0; i < 60; ++i)
    {
        dodge.input[0].position.y += 4100. / 60.;
        dodge.advance();
    }
    REQUIRE(dodge.enemies[0].direction.y == 0 && dodge.pilots[0].hull == 107000);
    fight.advance(24);
    REQUIRE(fight.enemies[0].phase == LancePhase::Recovery && fight.enemies[0].launches == 1);
    REQUIRE(fight.enemies[0].travel == 34500 && fight.enemies[0].lanceCooldown == 330);
    Fight blocked = fight;
    blocked.step(blocked.input, [](Vector a, Vector b) { return !(a.x >= 7000 && b.x < 7000); });
    blocked.advance(35);
    REQUIRE(!blocked.enemies[0].travel && blocked.pilots[0].hull == 107000);
    fight.advance(36);
    REQUIRE(fight.enemies[0].phase == LancePhase::Idle && !fight.enemies[0].travel);
    REQUIRE(fight.pilots[0].hull == 82000 && fight.enemies[0].shots == 2);
    Fight far(24700);
    far.advance(45);
    REQUIRE(far.enemies[0].phase == LancePhase::WindUp && !far.enemies[0].shots);
}

void fittedLead()
{
    for (bool boost : {false, true})
    {
        Fight crossing(22000);
        auto& sample = crossing.input[0];
        auto& pilot = crossing.pilots[0];
        crossing.bind(0, sample.id);
        Generators fast;
        fast.slots.fill(Generators::VectorVI);
        fast.owned[Generators::VectorVI] = 6;
        pilot.generators = fast.stats();
        pilot.shield = 0.;
        sample.boosting = boost;
        sample.velocity.y = boost ? 13500. : 9300.;
        sample.position.y -= sample.velocity.y;
        crossing.enemies[0].lanceCooldown = 1;
        crossing.advance();
        REQUIRE(crossing.enemies[0].phase == LancePhase::WindUp);
        sample.fire = false;
        for (int i = 0; i < 60; ++i)
        {
            sample.position.y += sample.velocity.y / 60.;
            crossing.advance();
        }
        REQUIRE(crossing.enemies[0].phase == LancePhase::Locked);
        Fight dodge = crossing;
        const auto locked = crossing.enemies[0].direction;
        dodge.input[0].velocity.y *= -1.;
        for (int i = 0; i < 80; ++i)
        {
            sample.position.y += sample.velocity.y / 60.;
            dodge.input[0].position.y += dodge.input[0].velocity.y / 60.;
            crossing.advance();
            dodge.advance();
        }
        REQUIRE(crossing.enemies[0].launches == 1 && crossing.enemies[0].direction.y == locked.y);
        REQUIRE(pilot.hull + pilot.shield == 116000. - 25000. - 5000. * crossing.enemies[0].shots);
        REQUIRE(dodge.pilots[0].hull + dodge.pilots[0].shield == 116000. - 5000. * dodge.enemies[0].shots);
    }
}

void simulatedCrossing()
{
    // Prove the movement authority passes its own boost and velocity to aim.
    Encounter battle;
    battle.fight.bind(0, 1);
    auto& pilot = battle.fight.pilots[0];
    Generators fast;
    fast.slots.fill(Generators::VectorVI);
    fast.owned[Generators::VectorVI] = 6;
    pilot.generators = fast.stats();
    pilot.shield = 0.;
    Ship ships[Capacity]{Ship{1}};
    auto& ship = ships[0];
    ship.x = 23500;
    ship.y = -14500;
    ship.z = 22000;
    ship.vy = 13500;
    ship.pitch = -75;
    Input input[Capacity]{};
    input[0].pitch = -75;
    input[0].right = 1;
    input[0].boost = 1;
    input[0].fire = input[0].target = input[0].encounter = 1;
    battle.fight.enemies[0].lanceCooldown = 1;
    battle.advance(ships, input, {});
    REQUIRE(battle.fight.enemies[0].phase == LancePhase::WindUp && ship.boost && ship.speed == 9300);
    input[0].fire = 0;
    for (int i = 0; i < 140; ++i) battle.advance(ships, input, {});
    REQUIRE(battle.fight.enemies[0].launches == 1 && ship.vy == 13500 && ship.boost);
    REQUIRE(pilot.hull == 116000. - 25000. - 5000. * battle.fight.enemies[0].shots);
}

void turningLead()
{
    // Same 60-tick courses as the headless Godot tracking probe. The
    // target remains 220 m ahead at lock, so the angles isolate drift.
    for (int kind = 0; kind < 3; ++kind)
    {
        Fight crossing(22000);
        auto& sample = crossing.input[0];
        crossing.enemies[0].lanceCooldown = 1;
        crossing.advance();
        sample.fire = false;
        for (int i = 1; i <= 60; ++i)
        {
            sample.velocity = kind == 0 ? Vector{0., i * 10., 0.} :
                (kind == 1 ? Vector{0., i * 50., 0.} :
                 Vector{0., 3000. * std::cos(i * .02), 3000. * std::sin(i * .02)});
            crossing.advance();
        }
        REQUIRE(crossing.enemies[0].phase == LancePhase::Locked);
        const auto direction = crossing.enemies[0].direction;
        const Vector expected[] = {
            {-.999086976, .042723112, 0.},
            {-.981056571, .193721533, 0.},
            {-.988450468, -.034012593, .147678077}
        };
        REQUIRE((direction - expected[kind]).squared() < 1.e-10);
    }
}

void weapons()
{
    Fight volley;
    volley.bind(0, 1, 2, 100, 1);
    auto& p = volley.pilots[0];
    p.pulse[0] = 100;
    volley.input[0].pulse = 1;
    volley.advance();
    REQUIRE(p.rounds == 100 && p.pulse[0] == 98 && p.shots == 1);
    REQUIRE(volley.enemies[0].shield == 1792 && volley.enemies[0].hull == 3948);
    volley.input[0].pulse = 3;
    volley.advance(26);
    REQUIRE(p.volley == Volley::Ammo && p.shots == 1 && p.pulse[0] == 98);

    Fight rack;
    rack.bind(0, 1);
    auto& shooter = rack.pilots[0];
    shooter.rockets.equip(3);
    shooter.rockets.ammo[4] = 3;
    auto& command = rack.input[0];
    command.fire = false;
    command.weapon = 5;
    command.press = 1;
    rack.advance(181);
    REQUIRE(shooter.rockets.loaded == 3 && shooter.rockets.ammo[4] == 3);
    command.weapon = 9;
    command.press = 2;
    rack.advance();
    REQUIRE(!shooter.rockets.loaded && !shooter.rockets.loading && shooter.rockets.ammo[4] == 3);
    REQUIRE(shooter.rocketResult == RocketResult::Unloaded);
    command.weapon = 5;
    command.press = 3;
    rack.advance(181);
    REQUIRE(shooter.rockets.loaded == 3);
    command.weapon = 9;
    command.press = 2;
    rack.advance();
    REQUIRE(shooter.rockets.loaded == 3 && shooter.rockets.ammo[4] == 3);
    command.weapon = 8; // O changes to Rook H without launching Rook S.
    command.press = 4;
    rack.advance();
    REQUIRE(!shooter.rockets.loaded && shooter.rockets.ammo[4] == 3 && shooter.rockets.launcherType == 5);
    command.weapon = 5;
    command.press = 5;
    rack.advance(181);
    command.press = 6;
    rack.advance();
    REQUIRE(shooter.launched && shooter.rockets.ammo[4] == 0 && !shooter.kills);
    rack.advance(200);
    REQUIRE(shooter.hits == 3 && shooter.kills == 1 && shooter.credits == 1500);
    REQUIRE(!shooter.shots && shooter.rockets.sequence == 3);
}

void impactLifecycle()
{
    auto launch = [](Fight& f, int i)
    {
        auto& pilot = f.pilots[i];
        auto& input = f.input[i];
        input.id = i + 1;
        f.bind(i, input.id);
        pilot.rockets.equip(3);
        pilot.rockets.ammo[4] = pilot.rockets.loaded = 1;
        input.fire = false;
        input.weapon = 5;
        input.press = 1;
    };
    Fight race;
    race.input[1] = race.input[0];
    launch(race, 0);
    launch(race, 1);
    race.enemies[0].hull = 100;
    race.enemies[0].shield = 0;
    race.advance(100);
    const auto& winner = race.pilots[0];
    const auto& late = race.pilots[1];
    REQUIRE(winner.kills == 1 && winner.hits == 1 && winner.credits == 1500);
    REQUIRE(!late.kills && !late.hits && late.missed == 1 && !late.credits && !late.rockets.pendingCount);

    for (int reason = 0; reason < 3; ++reason)
    {
        Fight aborted;
        launch(aborted, 0);
        auto& pilot = aborted.pilots[0];
        aborted.advance();
        REQUIRE(pilot.rockets.pendingCount == 1 && !pilot.rockets.ammo[4]);
        if (reason == 0) aborted.input[0].docked = true;
        if (reason == 1) pilot.respawn = 1;
        if (reason == 2)
        {
            aborted.enemies[0].target = pilot.id;
            pilot.contributed = true;
            aborted.input[0].protectedZone = true;
        }
        aborted.advance();
        REQUIRE(pilot.missed == 1 && !pilot.rockets.pendingCount && !pilot.hits && !pilot.kills);
        REQUIRE(aborted.enemies[0].hull == 4000 && aborted.enemies[0].shield == 2000);
        if (reason == 1) REQUIRE(pilot.life == 1);
        if (reason == 2) REQUIRE(aborted.enemies[0].life == 2);
    }
}

void huntPayout()
{
    Fight fight;
    for (int i = 0; i < 3; ++i)
    {
        fight.bind(i, i + 1);
        fight.pilots[i].hunt = {3, 0, 2, 4500, 2};
        fight.input[i] = fight.input[0];
        fight.input[i].id = i + 1;
    }
    fight.input[2].fire = false;
    fight.pilots[1].hunt.progress = 1;
    fight.advance(155);
    REQUIRE(fight.pilots[0].credits == 750 && fight.pilots[0].hunt.progress == 1);
    REQUIRE(fight.pilots[1].credits == 5250 && !fight.pilots[1].hunt.run && fight.pilots[1].points == 2);
    REQUIRE(!fight.pilots[2].credits && !fight.pilots[2].hunt.progress && !fight.pilots[2].points);
    fight.advance(60);
    REQUIRE(fight.pilots[1].credits == 5250 && fight.pilots[1].points == 2);
}

void sharesAndPickup()
{
    Fight fight;
    const unsigned ids[] = {51, 22, 38, 6, 8, 77, 3, 10, 1};
    for (int i = 0; i < 9; ++i)
    {
        fight.input[i] = fight.input[0];
        fight.input[i].id = ids[i];
    }
    fight.input[8].fire = false;
    fight.bind(0, 51);
    fight.pilots[0].hull = 1;
    fight.advance();
    REQUIRE(fight.pilots[0].respawn == 180 && fight.pilots[0].contributed);
    fight.input[7].id = 2; // Replace a contributor in the same slot.
    fight.input[7].fire = false;
    fight.advance(26);
    REQUIRE(fight.enemies[0].respawn == 720);
    unsigned total = 0;
    for (int i = 0; i < 7; ++i)
    {
        const auto& p = fight.pilots[i];
        REQUIRE(p.kills == 1 && p.credits == (ids[i] == 3 || ids[i] == 6 ? 215u : 214u));
        total += p.credits;
    }
    REQUIRE(total == 1500 && !fight.pilots[7].kills && !fight.pilots[8].kills);
    REQUIRE(fight.boxes[0].ticks == 10800 && !fight.boxes[1].ticks);
    const Cargo loot = fight.boxes[0].cargo;
    for (int i : {0, 2, 7, 8}) fight.input[i].position = fight.enemies[0].position;
    // Both non-contributors are closer than the living contributor. Peer 1 wins the tie.
    fight.input[2].position.x += 400;
    fight.input[7].position.x -= 100;
    fight.input[8].position.x += 100;
    fight.pilots[8].cargo = {399};
    fight.advance();
    REQUIRE(fight.pilots[0].cargo == Empty && fight.pilots[1].cargo == Empty && fight.pilots[2].cargo == Empty);
    REQUIRE((fight.pilots[8].cargo == Cargo{399, 0, 0, 0, 1}));
    auto remainder = loot;
    --remainder[4];
    REQUIRE(fight.pilots[7].cargo == remainder && !fight.boxes[0].ticks);
    fight.advance(153);
    REQUIRE(fight.pilots[0].life == 1 && fight.pilots[0].hull == 116000);
    REQUIRE(fight.pilots[0].credits == 214 && fight.pilots[0].rounds == 96);
}

void sharedBoxes()
{
    Fight fight;
    fight.enemies[0].hull = 1;
    fight.advance();
    const auto loot = fight.boxes[0].cargo;
    fight.input[0] = {}; // No pilot owns the box. It continues aging after disconnect.
    fight.advance(720);
    REQUIRE(fight.enemies[0].life == 2 && fight.boxes[0].ticks == 10080);
    fight.input[1] = {2, fight.enemies[0].position};
    fight.bind(1, 2);
    fight.pilots[1].cargo = {400};
    fight.input[2] = {3, fight.enemies[0].position};
    fight.input[2].docked = true;
    fight.input[3] = {4, fight.enemies[0].position + Vector{1, 0, 0}};
    fight.input[4] = {5, fight.enemies[0].position + Vector{0, 0, 1200}};
    fight.bind(3, 4);
    fight.pilots[3].cargo = {397};
    fight.advance(11); // Tick 732, exactly on the next pickup pass.
    REQUIRE(fight.pilots[1].cargo[0] == 400 && fight.pilots[2].cargo == Empty);
    REQUIRE(cargoUnits(fight.pilots[3].cargo) == 400 && fight.pilots[3].cargo[4] == loot[4]);
    REQUIRE(fight.pilots[3].cargo[3] == 3 - loot[4] && !fight.boxes[0].ticks);
    REQUIRE(cargoUnits(fight.pilots[4].cargo) == cargoUnits(loot) - 3);

    // A lower peer ID and earlier slot cannot beat a nearer pilot.
    fight.boxes[0] = {fight.enemies[0].position, SentinelMin, 12};
    fight.boxes[1] = {fight.enemies[0].position, SentinelMax, 13};
    fight.input[2].docked = false;
    fight.input[2].position.y += 1000;
    fight.input[4].position.z -= 300;
    fight.pilots[4].cargo = {};
    fight.advance(12);
    REQUIRE(fight.pilots[2].cargo == Empty && fight.pilots[4].cargo == SentinelMax);
    REQUIRE(!fight.boxes[0].ticks && !fight.boxes[1].ticks);
}

void rollsAndCapacity()
{
    Cargo lowest = SentinelMax, highest = SentinelMin;
    for (unsigned seed = 0; seed < 128; ++seed)
    {
        Fight a, b;
        a.seed(seed);
        b.seed(seed);
        a.enemies[0].hull = b.enemies[0].hull = 1;
        a.advance();
        b.advance();
        const auto loot = a.boxes.front().cargo;
        REQUIRE(loot == b.boxes.front().cargo);
        for (std::size_t i = 0; i < loot.size(); ++i)
        {
            if (loot[i] < lowest[i]) lowest[i] = loot[i];
            if (loot[i] > highest[i]) highest[i] = loot[i];
        }
    }
    REQUIRE(lowest == SentinelMin && highest == SentinelMax);

    Fight fight;
    fight.seed(42);
    REQUIRE(fight.boxes.size() == 64);
    for (int i = 0; i < 64; ++i)
        fight.boxes[i] = {{double(i), 0, 0}, SentinelMin, 1000 + i};
    fight.enemies[0].hull = 1;
    fight.advance();
    REQUIRE(fight.boxes.front().position.x == 1 && fight.boxes.front().ticks == 1000);
    REQUIRE(fight.boxes[62].position.x == 63 && fight.boxes[62].ticks == 1062);
    REQUIRE(fight.boxes.back().ticks == 10800);
    const Cargo first = fight.boxes.back().cargo;
    fight.advance(720);
    fight.input[0].encounter = fight.enemies[0].life;
    fight.enemies[0].hull = 1;
    fight.advance();
    REQUIRE(fight.boxes[62].ticks == 10079 && fight.boxes[62].cargo == first);
    REQUIRE(fight.boxes.back().ticks == 10800 && fight.boxes.back().cargo != first);
    REQUIRE((fight.boxes[62].position - fight.boxes.back().position).squared() == 0);
}

void wingmates()
{
    Fight fight;
    fight.advance(100);
    fight.input[1] = fight.input[0];
    fight.input[1].id = 7;
    fight.input[1].position.y += 1500;
    fight.advance(74);
    REQUIRE(fight.enemies[0].launches == 1 && fight.enemies[0].travel > 0);
    fight.advance(9); // Pilot 1 lands the twelfth volley before impact.
    REQUIRE(!fight.enemies[0].travel && fight.enemies[0].respawn == 720);
    REQUIRE(fight.pilots[0].shots == 8 && fight.pilots[1].shots == 4);
    REQUIRE(fight.pilots[0].credits == 750 && fight.pilots[1].credits == 750);
    const double hull = fight.pilots[0].hull;
    fight.advance(60);
    REQUIRE(fight.pilots[0].hull == hull && fight.pilots[1].rounds == 84);
    REQUIRE(fight.pilots[1].volley == Volley::Unavailable);
    fight.advance(46 + 360 - 243); // Last Sentinel laser was at tick 46.
    REQUIRE(!fight.pilots[0].shield);
    fight.advance(60);
    REQUIRE(std::abs(fight.pilots[0].shield - 1000. / 12.) < .001);
}

void retreatAndRescue()
{
    Fight fight;
    fight.advance(174);
    REQUIRE(fight.enemies[0].travel > 0);
    const double hull = fight.enemies[0].hull;
    fight.input[0].id = 0;
    fight.advance();
    REQUIRE(!fight.enemies[0].target && !fight.enemies[0].travel && fight.enemies[0].phase == LancePhase::Idle);
    REQUIRE(!fight.pilots[0].contributed && fight.enemies[0].hull == hull);
    fight.input[0].id = 2;
    fight.advance();
    REQUIRE(fight.pilots[0].volley == Volley::Stale && fight.pilots[0].rounds == 100);
    fight.advance(360 - (174 - 157) - 2); // Last hit at tick 157.
    REQUIRE(fight.enemies[0].shield == 0);
    fight.advance(60);
    REQUIRE(std::abs(fight.enemies[0].shield - 2000. / 12.) < .001);
    fight.advance(1799 - (360 - 17 + 60));
    REQUIRE(fight.enemies[0].hull == hull);
    fight.advance();
    REQUIRE(fight.enemies[0].hull == 4000);

    Fight pending;
    pending.bind(0, 1);
    auto& debtor = pending.pilots[0];
    debtor.credits = ProfileLimit - 4499;
    debtor.hunt = {1, 2, 2, 4500, 2};
    debtor.hull = 1;
    pending.advance();
    REQUIRE(debtor.respawn && !debtor.hunt.run && debtor.credits == ProfileLimit - 9 && debtor.points == 2);
    pending.advance(180);
    REQUIRE(!debtor.respawn && debtor.credits == ProfileLimit - 9 && debtor.points == 2);

    Fight rescue;
    rescue.bind(0, 1);
    auto& pilot = rescue.pilots[0];
    pilot.credits = 12;
    pilot.hull = 1;
    rescue.advance();
    REQUIRE(pilot.respawn == 180 && pilot.credits == 2);
    rescue.advance(179);
    REQUIRE(pilot.respawn == 1 && pilot.shots == 1);
    rescue.input[0].encounter = rescue.enemies[0].life;
    rescue.advance();
    REQUIRE(pilot.life == 1 && !pilot.respawn && pilot.credits == 2);
    REQUIRE(pilot.volley == Volley::Stale && pilot.shots == 1);
}
}

int main()
{
    radiation();
    encounterGates();
    volleyGates();
    openingFight();
    lance();
    fittedLead();
    simulatedCrossing();
    turningLead();
    weapons();
    impactLifecycle();
    huntPayout();
    sharesAndPickup();
    sharedBoxes();
    rollsAndCapacity();
    wingmates();
    retreatAndRescue();
    std::puts("Sentinel rules passed");
}
