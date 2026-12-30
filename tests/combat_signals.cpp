#include "../Unreal/Source/Dorbit/SectorWorld.h"
#include <cassert>
#include <fstream>

using namespace DorbitFlight;

namespace
{
struct Trial : SentinelRules
{
    SentinelInput sample[Capacity]{};

    Trial(Species kind, double distance = 14000.)
    {
        enemies.clear();
        auto& unit = enemies.emplace_back(1, ContactHome{kind, {28000, 0, 0}});
        unit.lanceCooldown = 0.;
        bind(0, 1);
        sample[0].id = 1;
        sample[0].position = unit.position - Vector{distance, 0., 0.};
        sample[0].target = sample[0].rocketTarget = sample[0].encounter = sample[0].rocketLife = 1;
    }

    EncounterView advance(int ticks = 1)
    {
        while (ticks-- > 0) step(sample, [](Vector, Vector) { return true; });
        const auto view = observe(*this, 0);
        assert(validSignals(view, 1));
        return view;
    }
};

Vector vectorOf(Point p) { return {p.x, p.y, p.z}; }

void path(Species kind, int lanes)
{
    Trial trial(kind, kind == Species::Siegebreaker ? 31000. : 14000.);
    auto& enemy = trial.enemies.front();
    const auto wind = trial.advance();
    assert(wind.contacts[0].phase == LancePhase::WindUp && !wind.signals.locked && newWarning(wind, {}, 0));
    const auto lock = trial.advance(enemy.stats().windUp);
    assert(newWarning(lock, wind, 0) && !newWarning(lock, lock, 0));
    assert(lock.signals.locked == 1 && lock.contacts[0].warning == 24);
    trial.sample[0].position.z += 3000.;
    const auto held = trial.advance(23);
    assert(!newWarning(held, lock, 0) && held.signals.locked && !held.contacts[0].incoming);
    const auto launch = trial.advance();
    assert(!launch.signals.locked && launch.contacts[0].incoming == (1u << lanes) - 1);
    for (int i = 0; i < lanes; ++i)
    {
        const auto& bolt = enemy.bolts[i];
        const auto end = bolt.position + bolt.direction * bolt.remaining;
        assert((end - vectorOf(lock.signals.ends[i])).squared() < .001);
        assert((end - vectorOf(held.signals.ends[i])).squared() < .001);
    }
    if (kind == Species::Raider)
    {
        assert(newWarning(launch, held, 0) && launch.contacts[0].warning == 27);
        const auto second = trial.advance(27);
        assert(second.signals.locked && newWarning(second, lock, 0));
        assert(second.signals.warnings[0] != lock.signals.warnings[0]);
    }
}

void weapons(const char* capture)
{
    Trial trial(Species::Heavy);
    trial.bind(1, 2);
    trial.sample[1] = trial.sample[0];
    trial.sample[1].id = 2;
    trial.sample[1].position.y += 400.;
    trial.sample[0].fire = trial.sample[1].fire = true;
    trial.sample[1].pulse = 3;
    auto& pilot = trial.pilots[1];
    pilot.pulse[2] = 4;
    pilot.rockets.equip(5);
    pilot.rockets.loaded = pilot.rockets.ammo[4] = 5;
    trial.sample[1].weapon = 5;
    trial.sample[1].press = 1;
    const auto fired = trial.advance();
    const auto& first = fired.signals;
    assert(newWeapon(first, {}, 0, 0) && newWeapon(first, {}, 1, 0) && newWeapon(first, {}, 1, 2));
    assert(!first.weapons[0].events[0].ammo && first.weapons[1].events[0].ammo == 3);
    assert(!fired.inFlight && first.weapons[1].events[2].active == 31 && !pilot.pulse[2]);
    assert(first.weapons[1].rockets[1].y != first.weapons[1].rockets[5].y);
    if (capture)
    {
        Snapshot packet{};
        packet.owner = packet.ships[0].id = 1;
        packet.ships[1].id = 2;
        packet.encounter = fired;
        std::ofstream out(capture, std::ios::binary);
        out.write(reinterpret_cast<const char*>(&packet), sizeof(packet));
        assert(out);
    }
    trial.sample[1].pulse = 1;
    trial.sample[1].weapon = 1;
    trial.sample[1].press = 2;
    const auto next = trial.advance(3).signals;
    assert(!newWeapon(next, first, 1, 0) && !newWeapon(next, first, 1, 2) && newWeapon(next, first, 1, 1));
    assert(next.weapons[1].events[0].ammo == 3 && next.weapons[1].rockets[5].x > first.weapons[1].rockets[5].x);
    assert(!newWeapon(next, next, 1, 1)); // A held snapshot must not replay the launch cue.
    const auto expired = trial.advance(8);
    assert(!expired.signals.weapons[1].events[0].target && expired.signals.weapons[1].events[2].active == 31);
    assert(newWeapon(expired.signals, {}, 0, 0, true));
    assert(!newWeapon(expired.signals, first, 0, 0, true));
    assert(!newWeapon(expired.signals, {}, 0, 0));
    auto bad = fired;
    bad.signals.weapons[1].events[2].count = 6;
    assert(!validSignals(bad, 1));
    ++trial.enemies[0].life;
    assert(!observe(trial, 0).signals.weapons[1].shooter);
    --trial.enemies[0].life;
    ++pilot.life;
    assert(!observe(trial, 0).signals.weapons[1].shooter);
    --pilot.life;
    pilot.respawn = 10;
    assert(!observe(trial, 0).signals.weapons[1].shooter);
    trial.bind(1, 3);
    assert(!observe(trial, 0).signals.weapons[1].shooter);
    SectorWorld world;
    world.bind(0, 1);
    world.pilot(0).weapons = first.weapons[0].events;
    world.locate(0, 1);
    assert(!world.pilot(0).weapons[0].target);
}
}

int main(int argc, char** argv)
{
    path(Species::Heavy, 3);
    path(Species::Siegebreaker, 5);
    path(Species::Scout, 1);
    path(Species::Raider, 1);
    Trial cancelled(Species::Heavy);
    const auto warning = cancelled.advance();
    cancelled.sample[0].protectedZone = true;
    const auto safe = cancelled.advance();
    assert(!safe.signals.locked && !newWarning(safe, warning, 0));
    Trial cover(Species::Custodian);
    const auto burst = cover.advance(121);
    assert(!burst.signals.locked && burst.contacts[0].warning);
    weapons(argc == 2 ? argv[1] : nullptr);
}
