#include "../Unreal/Source/Dorbit/FlightTracking.h"
#include "../Unreal/Source/Dorbit/OfflineWingman.h"
#include <cassert>
#include <fstream>

using namespace DorbitFlight;

namespace
{
void placement(Field mapOne)
{
    for (unsigned seed = 1; seed <= 32; ++seed)
    {
        SectorWorld world;
        world.seed(seed);
        world.startPatrols(mapOne);
        world.bind(0, 1);
        for (const auto& map : SectorRoutes::Sectors)
        {
            world.locate(0, map.id);
            auto& fight = world.fight(0);
            assert(fight.livePatrols && validRoster(world.view(0), map.id));
            const auto field = sectorField(map.id, mapOne);
            for (unsigned i = 0; i < ContactCount; ++i)
            {
                const auto& unit = fight.enemies[i];
                const auto home = unit.home().position;
                assert(unit.id == i + 1 && unit.home().species == rosterSlot(map.id, i).species);
                assert((unit.position - home).squared() == 0.);
                assert(clearPatrolHome(fight, nullptr, field, unit, home));
                if (map.id == SectorRoutes::LastLight)
                    assert((home - LastLightContacts[i].position).squared() <= 5400. * 5400.);
                else if (i == 2)
                {
                    const auto site = home + Vector{12500., 0., 0.};
                    assert((site - Expedition::location(map.id, 2)).squared() <= 7000. * 7000. ||
                        (site - Expedition::location(map.id, 3)).squared() <= 7000. * 7000.);
                }
                else
                {
                    const double radius = 120000. - unit.stats().leash - 3500.;
                    assert((home - MapOneOrigin).squared() <= radius * radius);
                }
            }
        }
    }
}

void respawn(Field mapOne)
{
    SectorWorld world;
    world.seed(35);
    world.startPatrols(mapOne);
    Ship ships[Capacity]{};
    Input commands[Capacity]{};
    auto& guard = world.fight(0).enemies[0];
    const auto home = guard.home().position;
    const auto life = guard.life;
    guard.hull = guard.shield = 0.;
    guard.respawn = 2;
    world.advance(ships, commands, mapOne);
    assert(guard.respawn == 1 && (guard.home().position - home).squared() == 0.);
    world.advance(ships, commands, mapOne);
    assert(!guard.respawn && guard.life == life + 1 && guard.hull == guard.stats().hull);
    assert((guard.home().position - home).squared() > 0.);
    assert((guard.position - guard.home().position).squared() == 0.);
    assert(validRoster(world.view(0), 0));
    // With no safe placement, the bounded search keeps the current home.
    const auto next = guard.home().position;
    const Collider blocked{MapOneOrigin, {}, MapOneRadius};
    std::mt19937 random(17);
    relocatePatrol(world.fight(0), guard, {&blocked, 1}, nullptr, random);
    assert((guard.home().position - next).squared() == 0.);
}

void tactics()
{
    const Vector offset{20000., 0., 0.}, velocity{0., 1000., 0.};
    ContactTactics ai;
    auto course = ai.steer(MapOneContacts[0], MapOneContacts[0].position, offset, velocity, 30, 0.);
    assert(course.y == 1600.); // A Sentinel leads a crossing target.
    ai.clock = 7.;
    course = ai.steer(MapOneContacts[1], MapOneContacts[1].position, offset, {}, 30, 0.);
    assert(!ai.canFire && std::abs(course.y) == 8500.); // Scout breakaway.
    course = ai.steer(MapOneContacts[4], MapOneContacts[4].position, offset, velocity, 30, 0.);
    assert(course.x == 8500. && !course.y && ai.braced); // Heavy defends its home.
    SentinelRules fight;
    fight.livePatrols = true;
    SentinelInput sample[Capacity]{};
    sample[0].id = 1;
    auto& first = fight.enemies[0];
    sample[0].position = first.position + offset;
    sample[0].velocity = velocity;
    fight.step(sample, [](Vector, Vector) { return true; });
    assert(first.target == 1 && first.velocity.y > 0.);
}

void writeSnapshot(std::ofstream& stream, const SentinelRules& fight)
{
    Snapshot packet;
    packet.owner = packet.ships[0].id = 1;
    packet.ships[0].map = fight.sector;
    packet.encounter = observe(fight, 0);
    assert(validRoster(packet.encounter, fight.sector));
    if (stream.is_open()) stream.write(reinterpret_cast<const char*>(&packet), sizeof(packet));
}

void withdrawal(std::ofstream& stream)
{
    Encounter scene;
    assert(scene.setSector(0));
    auto& fight = scene.fight;
    fight.livePatrols = true;
    fight.bind(0, 1);
    auto& pilot = fight.pilots[0];
    auto& guard = fight.enemies[0];
    const auto home = guard.home().position;
    const auto oldLife = guard.life;
    guard.position = home + Vector{guard.stats().leash + 1000., 0., 0.};
    guard.target = 1;
    guard.hull = 999.;
    guard.shield = 0.;
    guard.shieldDelay = 600;
    guard.phase = LancePhase::Locked;
    guard.phaseTicks = 1;
    pilot.contributed = guard.mask();
    pilot.rockets.ammo[0] = 4;
    SentinelInput sample[Capacity]{};
    auto& cmd = sample[0];
    cmd.id = cmd.target = cmd.rocketTarget = 1;
    cmd.position = guard.position - Vector{10000., 0., 0.};
    cmd.fire = true;
    cmd.encounter = cmd.rocketLife = oldLife;
    cmd.weapon = cmd.press = 1;
    const auto step = [&] { fight.step(sample, [](Vector, Vector) { return true; }); };

    // A laser and rocket in the exact tick of a leash break must not win.
    step();
    assert(guard.life == oldLife + 1 && guard.returnTicks == 1800 && !guard.available());
    assert(!guard.target && !guard.travel && guard.phase == LancePhase::Idle);
    assert(guard.hull == 999. && !guard.shield && !guard.respawn && guard.velocity.x < 0.);
    assert(!pilot.contributed && !pilot.kills && !pilot.credits && !pilot.shots && pilot.rounds == 100);
    assert(pilot.rockets.ammo[0] == 4 && !pilot.rockets.pendingCount);
    // Even acquiring the new life directly cannot bypass the withdrawal.
    cmd.encounter = cmd.rocketLife = guard.life;
    ++cmd.press;
    step();
    assert(pilot.volley == Volley::Unavailable && pilot.rocketResult == RocketResult::Returning);
    assert(!pilot.shots && pilot.rounds == 100 && pilot.rockets.ammo[0] == 4);
    WingmanBrain wing;
    wing.target = guard.id;
    wing.life = guard.life;
    assert(wing.choose(fight, cmd.position, cmd.position) != &guard);
    const auto view = observe(fight, 0);
    assert(view.contacts[0].returning && !view.contacts[0].available());
    Navigation::contacts({}, view, nullptr, nullptr, [&](Navigation::Key key, Vector) {
        assert(key.kind != Navigation::Kind::Hostile || key.id != guard.id);
    });
    writeSnapshot(stream, fight);
    auto invalid = view;
    invalid.contacts[0].returning = 2;
    assert(!validRoster(invalid, 0));
    invalid.contacts[0].returning = invalid.contacts[0].incoming = 1;
    assert(!validRoster(invalid, 0));

    cmd.encounter = oldLife;
    cmd.weapon = 0;
    for (int i = 0; i < 180 && !guard.available(); ++i) step();
    assert(guard.available() && guard.life == oldLife + 1 && guard.hull == 999.);
    assert(!pilot.shots && pilot.volley == Volley::Stale);
    cmd.encounter = guard.life;
    step();
    assert(pilot.shots == 1 && pilot.rounds == 96);
    // The target disconnects. The next life cannot inherit the claim.
    cmd = {};
    step();
    assert(guard.returnTicks && !guard.target && guard.life == oldLife + 2);
    // Force the last tick of a blocked return. No perpetual immunity.
    guard.position = home + Vector{40000., 0., 0.};
    guard.returnTicks = 1;
    step();
    assert(guard.available() && (guard.position - home).squared() < 1.);
}

void allBolts(std::ofstream& stream)
{
    Encounter scene;
    assert(scene.setSector(3));
    auto& fight = scene.fight;
    fight.livePatrols = true;
    auto& guard = fight.enemies[3];
    guard.lanceCooldown = 0.;
    SentinelInput sample[Capacity]{};
    sample[0].id = 1;
    sample[0].position = guard.position - Vector{12000., 0., 0.};
    for (int i = 0; i < 91; ++i) fight.step(sample, [](Vector, Vector) { return true; });
    assert(observe(fight, 0).contacts[3].incoming == 31);
    writeSnapshot(stream, fight);
    guard.bolts[3].remaining = 0.;
    const auto partial = observe(fight, 0);
    assert(partial.contacts[3].incoming == 23 && !partial.contacts[3].bolts[3].x);
    assert(partial.contacts[3].bolts[4].x == float(guard.bolts[4].position.x));
}

}

int main(int argc, char** argv)
{
    assert(argc == 2 || argc == 3);
    std::ifstream in(argv[1]);
    std::string tag;
    int count = 0;
    assert(in >> tag >> count && count == 166);
    std::vector<Collider> shapes(count);
    for (auto& c : shapes)
        assert(in >> c.position.x >> c.position.y >> c.position.z >> c.extent.x >> c.extent.y >> c.extent.z >> c.radius);
    Field home{shapes.data(), count};
    placement(home);
    respawn(home);
    tactics();
    std::ofstream stream;
    if (argc == 3) stream.open(argv[2], std::ios::binary);
    withdrawal(stream);
    allBolts(stream);
    if (argc == 3) assert(stream.good());
}
