#include "../Unreal/Source/Dorbit/Encounter.h"
#include <cstdio>
#include <cstdlib>

using namespace DorbitFlight;

#define REQUIRE(test) do { if (!(test)) { std::fprintf(stderr, "sector_enemies.cpp:%d failed %s\n", __LINE__, #test); std::exit(1); } } while (false)

namespace
{
struct Battle : Encounter
{
    SentinelInput sample[Capacity]{};
    bool visible = true;

    explicit Battle(unsigned sector) { REQUIRE(setSector(sector)); }

    void join(int slot, unsigned index, double distance = 14000.)
    {
        const auto& enemy = fight.enemies[index];
        auto& input = sample[slot];
        input.id = slot + 1;
        input.position = enemy.position - Vector{distance, 0, 0};
        input.target = enemy.id;
        input.encounter = enemy.life;
        fight.bind(slot, input.id);
        fight.pilots[slot].hull = 1000000.; // Survive a full Overlord fan or Custodian cycle.
    }

    void tick(int count = 1)
    {
        while (count-- > 0) fight.step(sample, [this](Vector, Vector) { return visible; });
    }

    double damage(int slot = 0) const
    {
        return 1001000. - fight.pilots[slot].shield - fight.pilots[slot].hull;
    }
};

struct Expected
{
    Species kind;
    unsigned hull, shield, bounty, delay;
    Cargo low, high;
};

// sector_maps.gd, alien.gd and cargo_resources.gd at 8f50b76e.
constexpr Expected Skirmisher{Species::Skirmisher, 2500, 1200, 900, 720, {10,6,4}, {16,10,6}};
constexpr Expected Raider{Species::Raider, 6500, 3200, 3500, 900, {18,12,8,4,2}, {24,18,12,8,4}};
constexpr Expected Marauder{Species::Marauder, 14000, 7000, 14000, 1020, {0,0,0,12,8,2,4}, {0,0,0,18,12,4,6}};
constexpr Expected Warden{Species::Warden, 24000, 12000, 22000, 1200, {0,0,0,18,12,4,8,2}, {0,0,0,24,18,6,12,4}};
constexpr Expected Ravager{Species::Ravager, 36000, 18000, 32000, 1320, {0,0,0,0,18,6,12,4}, {0,0,0,0,24,10,18,6}};
constexpr Expected Overlord{Species::Overlord, 60000, 30000, 50000, 1560, {0,0,0,0,24,10,18,8}, {0,0,0,0,32,14,24,12}};
constexpr Expected Needle{Species::Needle, 40000, 20000, 36000, 1440, {0,0,0,0,18,8,14,5}, {0,0,0,0,24,12,18,7}};
constexpr Expected Grafter{Species::Grafter, 66000, 42000, 58000, 1800, {0,0,0,0,28,10,20,10}, {0,0,0,0,36,14,26,14}};
constexpr Expected Custodian{Species::Custodian, 140000, 70000, 120000, 3600, {0,0,0,0,32,18,36,20}, {0,0,0,0,40,26,44,26}};

void roster(unsigned map, std::array<Expected, ContactCount> list)
{
    Battle b(map);
    const auto initial = observe(b.fight, 0);
    for (unsigned i = 0; i < ContactCount; ++i)
    {
        const auto& unit = initial.contacts[i];
        const auto& expected = list[i];
        REQUIRE(unit.id == i + 1 && unit.life == 1 && unit.species == expected.kind);
        REQUIRE(unit.hull == expected.hull && unit.shield == expected.shield);
        const auto& spec = b.fight.enemies[i].stats();
        REQUIRE(spec.minimum == expected.low && spec.maximum == expected.high);
        b.join(i, i);
        b.sample[i].fire = true;
        auto& pilot = b.fight.pilots[i];
        pilot.hunt = {1, 0, 2, 4500, 2};
        pilot.fittedDamage = 105000.;
    }
    b.tick();
    REQUIRE(b.setSector(map) && !b.setSector(0));
    for (unsigned i = 0; i < ContactCount; ++i)
    {
        const auto view = observe(b.fight, i);
        const auto& unit = view.contacts[i];
        const auto& expected = list[i];
        REQUIRE(view.kills == 1 && view.credits == expected.bounty && view.hunt.progress == 0);
        REQUIRE(b.fight.pilots[i].defeatedCount == 1 && b.fight.pilots[i].defeated[0] == expected.kind);
        REQUIRE(unit.share == expected.bounty && !unit.hull && unit.respawn == expected.delay);
        const auto& box = b.fight.boxes[i];
        REQUIRE(box.source == i + 1 && unit.loot == box.units());
        for (std::size_t j = 0; j < box.cargo.size(); ++j)
            REQUIRE(box.cargo[j] >= expected.low[j] && box.cargo[j] <= expected.high[j]);
        b.sample[i].position = box.position;
        b.sample[i].protectedZone = true;
    }
    b.tick(12);
    REQUIRE(!b.fight.boxes[0].ticks);
    for (unsigned i = 0; i < ContactCount; ++i)
        REQUIRE(cargoUnits(b.fight.pilots[i].cargo));
    b.tick(list.back().delay - 12);
    for (unsigned i = 0; i < ContactCount; ++i)
    {
        const auto& enemy = b.fight.enemies[i];
        REQUIRE(enemy.life == 2 && enemy.home().species == list[i].kind);
        REQUIRE(enemy.hull == list[i].hull && enemy.shield == list[i].shield);
        REQUIRE(b.fight.pilots[i].shots == 1 && !b.fight.pilots[i].shares[i]);
    }
}

void binding()
{
    Encounter scene;
    REQUIRE(scene.fight.enemies[0].openingGuard());
    for (unsigned map : {4u, 5u, 6u, 8u, UINT32_MAX}) REQUIRE(!scene.setSector(map));
    REQUIRE(scene.setSector(1));
    Ship ships[Capacity]{{1}};
    Input commands[Capacity]{};
    const auto& first = scene.fight.enemies[0];
    ships[0].x = float(first.position.x - 10000.);
    ships[0].y = float(first.position.y);
    ships[0].z = float(first.position.z);
    scene.advance(ships, commands, {});
    REQUIRE(!first.openingGuard() && first.target == 1 && first.shots == 1);
    REQUIRE((first.position - first.home().position).squared() < 100.);
    REQUIRE(scene.setSector(1) && !scene.setSector(2) && first.shots == 1);
    Encounter gallery;
    gallery.gallery = true;
    gallery.advance(ships, commands, {});
    REQUIRE(gallery.fight.enemies[0].position.x < 7200. && !gallery.fight.enemies[0].shots);
}

void charge(unsigned map, int windUp, double amount)
{
    Battle b(map);
    b.join(0, 0);
    b.join(1, 0, 16000.);
    auto& enemy = b.fight.enemies[0];
    enemy.lanceCooldown = 0.;
    b.tick();
    REQUIRE(observe(b.fight, 0).contacts[0].warning == unsigned(windUp));
    REQUIRE(!observe(b.fight, 1).contacts[0].warning);
    b.tick(windUp);
    REQUIRE(enemy.phase == LancePhase::Locked && enemy.phaseTicks == 24);
    Battle dodge = b;
    dodge.sample[0].position.z += 3000.;
    dodge.tick(80);
    REQUIRE(!dodge.damage() && dodge.damage(1) == amount);
    b.tick(24);
    REQUIRE(enemy.phase == LancePhase::Charging && !enemy.shots);
    Battle cover = b;
    cover.visible = false;
    cover.tick();
    REQUIRE(cover.fight.enemies[0].phaseTicks == 150 && !cover.fight.enemies[0].travel);
    b.tick(65);
    REQUIRE(enemy.position.x < b.sample[1].position.x && !enemy.travel);
    REQUIRE(b.damage() == amount && !b.damage(1));
}

void disengagement()
{
    // Losing the last target invalidates the attack before the next
    // movement step. A wind-up or charge cannot resume when the pilot exits.
    for (const int ticks : {1, 49, 73})
    {
        Battle b(1);
        b.join(0, 0);
        auto& enemy = b.fight.enemies[0];
        enemy.lanceCooldown = 0.;
        b.tick(ticks);
        REQUIRE(enemy.aiming() || enemy.phase == LancePhase::Charging);
        const auto life = enemy.life;
        b.sample[0].protectedZone = true;
        b.tick();
        REQUIRE(enemy.life == life + 1 && enemy.phase == LancePhase::Idle);
        REQUIRE(!enemy.target && !enemy.travel && !enemy.shotsLeft && !enemy.phaseTicks);
        REQUIRE(!observe(b.fight, 0).contacts[0].warning);
        b.sample[0].protectedZone = false;
        b.tick();
        REQUIRE(!enemy.aiming() && !enemy.travel && !enemy.launches);
    }
}

void lances()
{
    Battle b(1);
    b.join(0, 3, 25000.);
    auto& enemy = b.fight.enemies[3];
    enemy.lanceCooldown = 0.;
    b.tick(1 + 54 + 24);
    REQUIRE(enemy.launches == 1 && enemy.phaseTicks == 27 && enemy.phase == LancePhase::WindUp);
    REQUIRE(observe(b.fight, 0).contacts[3].incoming == 1);
    Battle moved = b;
    moved.sample[0].position.z += 4000.;
    moved.tick(27);
    REQUIRE(moved.fight.enemies[3].direction.z > .1);
    moved.tick(24);
    REQUIRE(observe(moved.fight, 0).contacts[3].incoming == 3);
    moved.tick(45);
    REQUIRE(moved.damage() == 22750.);
    b.tick(27 + 24);
    REQUIRE(enemy.launches == 2 && enemy.phase == LancePhase::Recovery && b.damage() == 22750.);
    b.tick(45);
    REQUIRE(b.damage() == 45500. && !enemy.shots);
}

void fan(unsigned map, int width, double amount)
{
    Battle b(map);
    b.join(0, 3, 12000.);
    auto& enemy = b.fight.enemies[3];
    enemy.lanceCooldown = 0.;
    b.tick(1 + 66 + 24);
    const auto view = observe(b.fight, 0);
    REQUIRE(validRoster(view, map));
    REQUIRE(view.contacts[3].incoming == (1u << width) - 1);
    for (int i = 0; i < 5; ++i)
    {
        const auto& bolt = enemy.bolts[i];
        REQUIRE((bolt.remaining > 0.) == (i < width));
        const auto& marker = view.contacts[3].bolts[i];
        REQUIRE(marker.x == float(bolt.position.x) && marker.y == float(bolt.position.y) &&
            marker.z == float(bolt.position.z));
    }
    auto invalid = view;
    invalid.contacts[3].incoming = 32;
    REQUIRE(!validRoster(invalid, map));
    for (int i = 1; i < width; ++i)
    {
        b.join(i, 3);
        const double angle = .12 * ((i + 1) / 2) * (i % 2 ? 1. : -1.);
        b.sample[i].position = enemy.position - Vector{std::cos(angle), std::sin(angle), 0.} * 14000.;
    }
    b.tick(34);
    for (int i = 0; i < width; ++i) REQUIRE(b.damage(i) == amount);
    REQUIRE(!enemy.travel && !enemy.shots);

    Battle close(map);
    close.join(0, 3, 3000.);
    close.fight.enemies[3].lanceCooldown = 0.;
    close.tick(1 + 66 + 24 + 15);
    REQUIRE(close.damage() == amount); // All lines overlap, one victim per fan.
}

void firingLanes()
{
    Battle b(2);
    b.join(0, 3);
    auto& warden = b.fight.enemies[3];
    b.tick(20);
    REQUIRE(warden.shots == 1 && warden.tactics.braced);
    b.sample[0].position = warden.position + Vector{0., 14000., 0.};
    b.tick();
    REQUIRE(warden.tactics.realign == 21);
    b.tick(28);
    REQUIRE(warden.shots == 2);

    Battle blocked(7);
    blocked.join(0, 2);
    blocked.visible = false;
    blocked.tick();
    const auto& grafter = blocked.fight.enemies[2];
    REQUIRE(!grafter.shots && grafter.tactics.sidestep == 90);
    blocked.tick(30);
    REQUIRE(grafter.position.z > grafter.home().position.z && !blocked.damage());
    blocked.visible = true;
    blocked.tick();
    REQUIRE(grafter.shots == 1 && blocked.damage() == 32000.);
}

void orchard()
{
    Battle pair(7);
    pair.join(0, 0, 19500.);
    pair.join(1, 1, 19500.);
    auto& needle = pair.fight.enemies[0];
    double low = 0., high = 0.;
    for (int tick = 0; tick < 600; ++tick)
    {
        pair.tick();
        const auto& other = pair.fight.enemies[1];
        const double side = needle.position.y - needle.home().position.y;
        low = std::fmin(low, side);
        high = std::fmax(high, side);
        REQUIRE(std::abs(side + other.position.y - other.home().position.y) < .001);
    }
    REQUIRE(low < -4500. && high > 4500. && needle.shots && !needle.launches);
    for (bool bare : {false, true})
    {
        Battle b(7);
        b.join(0, 2, 26000.);
        auto& grafter = b.fight.enemies[2];
        if (bare) grafter.shield = 0.;
        grafter.shieldDelay = 240;
        b.tick(240);
        REQUIRE(grafter.shots == (bare ? 3u : 5u) && !grafter.launches);
        REQUIRE(std::abs(std::sqrt(grafter.velocity.squared()) - (bare ? 800. : 1600.)) < .01);
        if (bare)
        {
            b.tick(60);
            REQUIRE(grafter.shield > 0. && grafter.velocity.squared() > 1200. * 1200.);
        }
    }
}

void custodian()
{
    Battle b(7);
    b.join(0, 4, 24000.);
    auto& guard = b.fight.enemies[4];
    b.tick();
    REQUIRE(observe(b.fight, 0).contacts[4].warning == 120);
    b.tick(119);
    REQUIRE(!guard.shots && !b.damage());
    b.tick();
    REQUIRE(guard.shots == 1 && b.damage() == 38000.);
    for (int rule = 0; rule < 3; ++rule)
    {
        Battle cancel = b;
        if (!rule) cancel.visible = false;
        if (rule == 1) cancel.sample[0].position.x -= 6000.;
        if (rule == 2) cancel.join(1, 4, 20000.);
        cancel.tick();
        const auto& unit = cancel.fight.enemies[4];
        REQUIRE(!unit.aiming() && !unit.tactics.sidestep);
        cancel.visible = true;
        cancel.sample[0].position = b.sample[0].position;
        cancel.tick(120);
        REQUIRE(unit.shots == 1 && unit.aiming());
        cancel.tick(24);
        REQUIRE(unit.shots == 2);
    }
    b.tick(47);
    REQUIRE(guard.shots == 2 && (guard.position - guard.home().position).squared() == 0.);
    b.tick();
    REQUIRE(guard.shots == 3 && !guard.aiming() && b.damage() == 114000.);
    b.tick(167);
    REQUIRE(!guard.aiming());
    b.tick();
    REQUIRE(guard.phaseTicks == 120 && guard.shots == 3);
}
}

int main()
{
    binding();
    roster(1, {Skirmisher, Skirmisher, Skirmisher, Raider, Raider});
    roster(2, {Marauder, Marauder, Marauder, Warden, Warden});
    roster(3, {Ravager, Ravager, Ravager, Overlord, Overlord});
    roster(7, {Needle, Needle, Grafter, Grafter, Custodian});
    charge(1, 48, 20000.);
    charge(2, 60, 84000.);
    charge(3, 54, 144000.);
    disengagement();
    lances();
    fan(2, 3, 90000.);
    fan(3, 5, 144000.);
    firingLanes();
    orchard();
    custodian();
    std::puts("Outer sector enemies passed");
}
