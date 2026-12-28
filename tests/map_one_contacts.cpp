#include "../Unreal/Source/Dorbit/Encounter.h"
#include <cstdio>
#include <cstdlib>

using namespace DorbitFlight;

#define REQUIRE(test) do { if (!(test)) { std::fprintf(stderr, "map_one_contacts.cpp:%d failed %s\n", __LINE__, #test); std::exit(1); } } while (false)

namespace
{
struct Battle : SentinelRules
{
    SentinelInput sample[Capacity]{};
    bool visible = true;

    void join(int slot, unsigned target, double distance = 14000.)
    {
        const auto& enemy = enemies[target - 1];
        auto& input = sample[slot];
        input.id = slot + 1;
        input.position = enemy.position - Vector{distance, 0, 0};
        input.target = input.rocketTarget = target;
        input.encounter = input.rocketLife = enemy.life;
        bind(slot, input.id);
    }

    void advance(int count = 1)
    {
        while (count-- > 0) step(sample, [this](Vector, Vector) { return visible; });
    }
};

void roster()
{
    Battle b;
    constexpr Species kinds[]{Species::Sentinel, Species::Scout, Species::Scout, Species::Sentinel, Species::Heavy};
    constexpr unsigned reward[]{1500, 300, 300, 1500, 10000};
    constexpr int respawn[]{720, 600, 600, 720, 1080};
    constexpr int hull[]{4000, 1000, 1000, 4000, 10000};
    constexpr Cargo low[]{SentinelMin, {6,2,1}, {6,2,1}, SentinelMin, {18,12,8,6,4,1,2,1}};
    constexpr Cargo high[]{SentinelMax, {10,4,2}, {10,4,2}, SentinelMax, {24,18,12,10,6,3,4,2}};
    for (unsigned i = 0; i < ContactCount; ++i)
    {
        b.join(i, i + 1);
        auto& unit = b.enemies[i];
        REQUIRE(unit.id == i + 1 && unit.home().species == kinds[i]);
        REQUIRE(unit.hull == hull[i] && unit.shield == hull[i] / 2);
        b.sample[i].fire = true;
        b.pilots[i].hunt = {1, 0, 2, 4500, 2};
        b.pilots[i].fittedDamage = 7500.;
    }
    b.advance();
    for (unsigned i = 0; i < ContactCount; ++i)
    {
        const auto view = observe(b, i);
        REQUIRE(view.kills == 1 && view.credits == reward[i] && view.rounds == 96);
        REQUIRE(view.hunt.progress == (kinds[i] == Species::Sentinel ? 1u : 0u));
        REQUIRE(view.shotTarget == i + 1 && view.contacts[i].loot == cargoUnits(b.boxes[i].cargo));
        for (std::size_t j = 0; j < ContactCount; ++j)
        {
            REQUIRE(view.contacts[j].share == (i == j ? reward[i] : 0));
            REQUIRE(view.contacts[j].respawn == unsigned(respawn[j]) && !view.contacts[j].hull);
        }
        for (std::size_t j = 0; j < low[i].size(); ++j)
            REQUIRE(b.boxes[i].cargo[j] >= low[i][j] && b.boxes[i].cargo[j] <= high[i][j]);
    }
    b.advance(599);
    REQUIRE(b.enemies[1].respawn == 1 && b.enemies[0].respawn == 121 && b.enemies[4].respawn == 481);
    b.advance();
    REQUIRE(b.enemies[1].life == 2 && b.enemies[1].hull == 1000 && b.enemies[1].shield == 500);
    REQUIRE(b.pilots[1].volley == Volley::Unavailable && !observe(b, 1).contacts[1].share);
    b.advance(120);
    REQUIRE(b.enemies[3].life == 2 && b.enemies[4].respawn == 360);
    b.advance(361);
    for (unsigned i = 0; i < ContactCount; ++i)
    {
        REQUIRE(b.enemies[i].life == 2 && b.enemies[i].hull == hull[i]);
        REQUIRE(b.pilots[i].volley == Volley::Stale && b.pilots[i].shots == 1);
    }
}

void independentRewards()
{
    Battle b;
    b.join(0, 2);
    b.join(1, 3);
    b.join(2, 2);
    b.sample[0].fire = b.sample[1].fire = true;
    b.advance();
    REQUIRE(b.enemies[1].shield == 84 && b.enemies[2].shield == 84);
    REQUIRE(b.enemies[0].shield == 2000);
    b.sample[0].target = 3;
    b.sample[1].fire = false;
    b.sample[2].fire = true;
    b.advance(25);
    REQUIRE(b.pilots[0].shots == 1 && b.pilots[0].reload == 1);
    b.advance(27);
    REQUIRE(b.pilots[0].credits == 300 && b.pilots[0].kills == 2);
    REQUIRE(b.pilots[1].credits == 150 && b.pilots[2].credits == 150);
    REQUIRE(observe(b, 1).contacts[1].share == 0 && observe(b, 1).contacts[2].share == 150);
    REQUIRE(observe(b, 2).contacts[1].share == 150 && observe(b, 2).contacts[2].share == 0);
    REQUIRE(b.boxes[0].source != b.boxes[1].source && b.boxes[1].ticks && !b.boxes[2].ticks);
    b.sample[1].position = b.boxes[0].position;
    b.sample[2].position = b.boxes[1].position;
    const auto first = b.boxes[0].cargo, second = b.boxes[1].cargo;
    b.advance(12);
    REQUIRE(b.pilots[1].cargo == first && b.pilots[2].cargo == second && !b.boxes[0].ticks);
}

void locks()
{
    Input packet;
    packet.target = ContactCount + 1;
    REQUIRE(!packet.valid());
    packet.target = 1;
    packet.rocketTarget = ContactCount + 1;
    REQUIRE(!packet.valid());

    Battle b;
    b.join(0, 2);
    auto& input = b.sample[0];
    auto& pilot = b.pilots[0];
    input.fire = true;
    input.weapon = input.press = 1;
    input.encounter = input.rocketLife = 9;
    b.advance();
    REQUIRE(pilot.volley == Volley::Stale && pilot.rocketResult == RocketResult::InvalidTarget);
    REQUIRE(pilot.rounds == 100 && pilot.rockets.ammo == StarterRockets);
    input.encounter = input.rocketLife = 1;
    input.target = input.rocketTarget = 0;
    ++input.press;
    b.advance();
    REQUIRE(!pilot.shots && !pilot.launched);
    input.target = 2;
    input.rocketTarget = 3;
    pilot.rockets.accuracyBonus = .3;
    ++input.press;
    b.advance();
    const auto view = observe(b, 0);
    REQUIRE(view.shotTarget == 2 && view.projectileTarget == 3 && view.projectileLife == 1);
    REQUIRE(view.shots == 1 && view.inFlight == 1 && view.rockets[0] == 99);
    input.fire = false;
    input.rocketTarget = 2;
    input.target = 4;
    b.advance();
    REQUIRE(pilot.rockets.singleCooldown == 119 && pilot.rockets.pending[0].target == 3);
    pilot.rockets.equip(3);
    pilot.rockets.loaded = pilot.rockets.ammo[4] = 1;
    input.weapon = 5;
    ++input.press;
    b.advance();
    REQUIRE(pilot.rockets.pendingCount == 2 && observe(b, 0).projectileTarget == 2);
    Battle abandoned = b;
    ++abandoned.enemies[2].life;
    abandoned.advance(150);
    REQUIRE(abandoned.pilots[0].missed == 1 && abandoned.pilots[0].hits == 1 &&
        abandoned.pilots[0].kills == 1 && abandoned.enemies[2].shield == 500);
    b.advance(150);
    REQUIRE(pilot.hits == 2 && !pilot.missed && pilot.kills == 1 && pilot.credits == 300);
    REQUIRE(b.enemies[1].respawn && b.enemies[2].hull < 1000 && !b.enemies[2].respawn);
    REQUIRE(observe(b, 0).hitTarget == 3 && pilot.rockets.ammo[0] == 99);
}

void specialAttacks()
{
    for (unsigned id : {2u, 4u, 5u})
    {
        Battle b;
        b.join(0, id);
        auto& enemy = b.enemies[id - 1];
        auto& pilot = b.pilots[0];
        // Move the other Scout away so damage is unambiguous.
        if (id == 2) b.enemies[2].position.z += 50000.;
        b.advance();
        const int laser = id == 2 ? 1500 : id == 4 ? 5000 : 12000;
        REQUIRE(enemy.shots == 1 && pilot.hull + pilot.shield == 117000 - laser);
        enemy.lanceCooldown = .25;
        b.advance();
        const int duration = id == 2 ? 54 : id == 4 ? 60 : 72;
        REQUIRE(enemy.phase == LancePhase::WindUp && enemy.phaseTicks == duration);
        REQUIRE(observe(b, 0).contacts[id - 1].warning == unsigned(duration));
        b.advance(duration);
        REQUIRE(enemy.phase == LancePhase::Locked && enemy.phaseTicks == 24);
        Battle dodge = b;
        dodge.sample[0].position.z += 3000;
        dodge.advance(id == 2 ? 72 : 60);
        REQUIRE(dodge.pilots[0].hull + dodge.pilots[0].shield == 117000 - laser);
        b.advance(24);
        REQUIRE(observe(b, 0).contacts[id - 1].incoming == (id == 5 ? 7u : 1u));
        Battle cover = b;
        cover.visible = false;
        cover.advance();
        REQUIRE(!cover.enemies[id - 1].travel);
        if (id == 2) REQUIRE(cover.enemies[1].phaseTicks == 150);
        b.advance(id == 2 ? 45 : 35);
        REQUIRE(pilot.hull + pilot.shield == 117000 - laser * (id == 2 ? 11 : 6));
        if (id == 2) REQUIRE(enemy.position.x < b.sample[0].position.x);
    }
    Battle both;
    both.join(0, 2, 8000);
    both.enemies[1].lanceCooldown = both.enemies[2].lanceCooldown = .25;
    both.advance();
    REQUIRE(both.enemies[1].aiming() && !both.enemies[2].aiming());
    both.sample[0].protectedZone = true;
    both.advance();
    REQUIRE(both.enemies[1].life == 2 && both.enemies[2].life == 2 && !both.enemies[1].aiming());
}

void corridor(const char* path)
{
    // Match the twin-Scout wire test approach through the gap between towers.
    auto* file = std::fopen(path, "r");
    Collider shapes[166]{};
    int count = 0;
    REQUIRE(file && std::fscanf(file, "MapOne1 %d", &count) == 1 && count == 166);
    for (auto& c : shapes)
        REQUIRE(std::fscanf(file, "%lf%lf%lf%lf%lf%lf%lf", &c.position.x, &c.position.y, &c.position.z,
            &c.extent.x, &c.extent.y, &c.extent.z, &c.radius) == 7);
    std::fclose(file);
    Encounter scene;
    Ship ships[Capacity]{{1}, {2}};
    ships[1].y = 480;
    Input commands[Capacity]{};
    for (int tick = 0; tick < 280; ++tick)
    {
        for (int i = 0; i < 2; ++i)
        {
            auto& cmd = commands[i];
            cmd.forward = tick < 165;
            cmd.cruise = tick < 165;
            cmd.yaw = tick < 240 ? -7.f : 20.f;
            cmd.pitch = tick < 240 ? 8.f : -8.f;
            cmd.fire = tick >= 270;
            cmd.target = i + 2;
            cmd.encounter = 1;
        }
        scene.advance(ships, commands, {shapes, count});
    }
    for (int i = 0; i < 2; ++i)
    {
        REQUIRE(ships[i].x > 50000 && ships[i].x < 62000);
        REQUIRE(scene.fight.pilots[i].shots == 1 && scene.fight.enemies[i + 1].shield == 84);
    }
}
}

int main(int argc, char** argv)
{
    REQUIRE(argc == 2);
    roster();
    independentRewards();
    locks();
    specialAttacks();
    corridor(argv[1]);
    std::puts("Map One contacts passed");
}
