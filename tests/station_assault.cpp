#include "../Unreal/Source/Dorbit/BossMotion.h"
#include "../Unreal/Source/Dorbit/OfflineWingman.h"
#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include <cassert>
#include <fstream>

namespace
{
using namespace DorbitFlight;
namespace A = Assault;
using A::Phase;
using A::Stage;
static_assert(A::Unlock == Campaign::Chapters[2].start);
static_assert(A::reward(15, true).credits == 60000 && A::reward(15, false).credits == 15000);
static_assert(A::reward(11, true).credits == 45000 && A::reward(12, true).credits == 39000);
static_assert(A::drones(1) == 3 && A::drones(2) == 5 && A::drones(10) == 6);
static_assert(A::durability(2) == 1.75 && A::durability(10) == 4.);
static_assert(A::fleet(1, 1)[0].count == 3 && A::fleet(1, 3)[0].count == 6);

struct Session
{
    SectorWorld world;
    Ship ships[Capacity]{};
    Input commands[Capacity]{};
    std::mt19937 random{24};

    void join(int slot, unsigned key, std::uint8_t step = 22)
    {
        ships[slot] = Ship{unsigned(100 + slot)};
        world.bind(slot, ships[slot].id, {key});
        world.pilot(slot).campaign = {step};
        commands[slot] = {};
    }

    A::View view(int slot = 0)
    {
        const auto v = world.view(slot);
        assert(validRoster(v, ships[slot].map));
        return v.assault;
    }

    void step(int ticks = 1, Field field = {})
    {
        while (ticks--) world.advance(ships, commands, field);
    }

    // Only skip quiet scheduling ticks. Actual flight, laser validation,
    // retaliation and reward delivery all run through SectorWorld.
    void wait(int ticks, bool gate = false)
    {
        while (ticks--) world.assault.advance(world.fight(0), ships, world.gates.keys,
            true, true, gate, random);
    }

    void start()
    {
        wait(A::FirstDelay - 1);
        step();
        assert(view().phase == Phase::Warning && view().seconds == 180 && view().lanes);
        for (auto percent : view().integrity) assert(percent == 100);
        wait(A::WarningTicks - 1);
        step();
        assert(view().phase == Phase::Fighting);
    }

    SentinelState& unit(int index) { return world.fight(0).enemies[WorldContacts + index]; }

    void fire(int index, int slot = 0, double damage = 500000., unsigned stale = 0)
    {
        auto& pilot = world.pilot(slot);
        auto& target = unit(index);
        auto& ship = ships[slot];
        SectorRoutes::place(ship, target.position - Vector{5000,0,0});
        ship.yaw = ship.pitch = 0;
        assert(!SectorRoutes::protectedArea(0, ship.position()));
        auto& input = commands[slot];
        input.fire = 1;
        input.target = target.id;
        input.encounter = stale ? stale : target.life;
        input.life = ship.life;
        assert(input.valid(world.view(slot).contactCount(0)));
        pilot.reload = 0;
        if (damage > 0.)
        {
            pilot.multiplier = 1;
            pilot.fittedDamage = damage;
        }
        step();
        assert(pilot.volley == (stale ? Volley::Stale : Volley::Fired));
        input = {};
        view(slot);
    }

    void clear(int slot = 0)
    {
        for (int i = 0; i < 12; ++i)
            if (!unit(i).respawn) fire(i, slot);
        assert(view().phase == Phase::Interval);
    }

    void next()
    {
        assert(view().phase == Phase::Interval && view().seconds == 15);
        for (auto& ship : ships) if (ship.id) SectorRoutes::place(ship, {});
        wait(A::IntervalTicks - 1);
        step();
        assert(view().phase == Phase::Fighting);
    }
};

void bossMotion(Field field)
{
    namespace B = DorbitFlight::BossMotion;
    Session s;
    s.join(0, 1);
    PilotAccount account;
    assert(account.open("", ProfileKind::Offline, PilotStart::Automation));
    auto& pilot = s.world.pilot(0);
    account.equip(pilot, true);
    pilot.campaign = {std::uint8_t(Campaign::index("ore_tax"))};
    s.step();
    for (int i = 0; i < A::FirstDelay && !s.world.assault.active(); ++i) s.wait(1);
    s.wait(A::WarningTicks - 1);
    s.step();
    for (int i = 0; i < 3; ++i)
    {
        s.clear();
        s.next();
    }
    s.fire(1);
    auto& ship = s.ships[0];
    SectorRoutes::place(ship, s.unit(0).position + Vector{-18500, 0, 6600});
    const auto shots = pilot.shots;
    const auto credits = pilot.credits;
    const auto points = pilot.points;
    const auto ammo = pilot.pulse[2];
    for (int tick = -30; tick < B::Ticks; ++tick)
    {
        auto& command = s.commands[0];
        command = {};
        command.life = ship.life;
        const auto delta = s.unit(0).position - ship.position();
        command.yaw = float(std::atan2(delta.y, delta.x) / Radians);
        command.pitch = float(std::atan2(delta.z, std::hypot(delta.x, delta.y)) / Radians);
        const auto& cue = B::Cues[B::current(tick + 1)];
        if (cue.power && tick + 1 == cue.tick)
        {
            command.target = s.unit(cue.slot).id;
            command.fire = 1;
            command.encounter = s.unit(cue.slot).life;
            pilot.fittedDamage = cue.power;
        }
        s.step(1, field);
        if (tick >= -1)
        {
            const auto view = s.world.view(0);
            assert(validRoster(view, 0) && B::matches(view, tick + 1, shots));
            assert(!ship.rescue && (!command.fire || view.volley == Volley::Fired));
        }
    }
    assert(pilot.credits == credits + 71200 && pilot.points == points + 4 && pilot.pulse[2] == ammo + 5000);
}

void engineeredDefense(const char* path)
{
    Session s;
    s.join(0, 1);
    PilotAccount account;
    auto& p = account.profile;
    p.campaign = {22};
    p.revision = 10;
    p.utilities.owned = {1, 0, 1, 0};
    p.utilities.hulls[Waymark] = {Utilities::Hold | Utilities::Ammo, 0, Utilities::Ammo, 2};
    auto& fitting = p.engineering.fitted[Waymark];
    fitting.lasers[0] = 12; // Hunter +2
    fitting.generators[0] = 3; // Capacity +3
    fitting.generators[1] = 1; // Cruise +1
    p.boosts.groups[LaserBoost] = {FoundryBalance::Violetite, 1};
    assert(p.valid());
    auto& pilot = s.world.pilot(0);
    account.equip(pilot, true);
    s.start();
    assert(s.ships[0].speed == 4108 && pilot.shield == 1012.);
    // Use the real fitted damage for both the last boosted shot and the next volley.
    s.fire(0, 0, 0.);
    s.fire(0, 0, 0.);
    const auto& scout = s.unit(0);
    const double damage = 65. * 1.012 * (1.6 + 1.);
    assert(std::abs(scout.hull + scout.shield - (1500. - damage)) < .00001);
    assert(account.settle(pilot, true) && p.ammo == 9998 && !p.boosts.groups[LaserBoost].remaining);

    Snapshot packet;
    packet.ships[0] = s.ships[0];
    packet.owner = packet.ships[0].id;
    packet.encounter = s.world.view(0);
    account.describe(packet.encounter);
    assert(validRoster(packet.encounter, 0) && validOwner(packet.encounter, packet.ships[0]));
    if (!path) return;
    std::ofstream out(path, std::ios::binary);
    assert(out.write(reinterpret_cast<const char*>(&packet), sizeof(packet)));
}

void schedule()
{
    Session s;
    s.join(0, 1, 21);
    s.step();
    assert(!s.world.commissioned);
    s.wait(A::FirstDelay - 1);
    s.wait(20, true);
    s.step();
    assert(!s.world.assault.active());
    s.world.commissioned = true;
    s.world.pilot(0).campaign = {};
    s.step();
    assert(!s.world.assault.active());
    s.world.pilot(0).campaign = {16};
    s.ships[0].docked = 1;
    s.step();
    assert(s.view().phase == Phase::Warning && s.world.gates.defending);
    PilotAccount account;
    Input build;
    build.request = build.transaction = 1;
    build.action = unsigned(StationAction::GateAssemble);
    assert(account.request(build, s.ships[0], s.world.pilot(0), 0, 0, &s.world.gates));
    assert(account.result == StationResult::GateBusy && !s.world.gates.run.openMap());
    s.wait(A::WarningTicks);
    assert(s.view().holding && s.view().seconds == 60);
    s.wait(A::Hold);
    assert(s.view().phase == Phase::Withdrawn && !s.view().jam);
    s.step(A::Aftermath);
    assert(!s.world.gates.defending);
    s.wait(A::Recurrence - 1);
    assert(!s.world.assault.active());
    s.step();
    assert(s.view().phase == Phase::Warning);
}

void victory()
{
    Session s;
    s.join(0, 1);
    PilotAccount guest;
    assert(guest.open("assault.profile", ProfileKind::Offline));
    auto seed = guest.profile;
    seed.campaign = {22};
    assert(guest.save(seed));
    guest.equip(s.world.pilot(0), true);
    s.join(1, 2, 0);
    s.join(2, 3);
    s.world.pilot(2).escort = true;
    s.start();
    assert(s.view().pilots == 1 && s.view().left == 3 && !s.view(1).visible(0));
    const auto first = s.unit(0).life;
    const auto initial = s.world.pilot(0).credits;
    const auto position = s.unit(1).position;
    const auto inward = s.unit(1).emitter - position;
    SectorRoutes::place(s.ships[1], position + inward.limited(5000.));
    s.step();
    assert(!s.unit(1).target && !s.unit(0).target);
    SectorRoutes::place(s.ships[0], position + inward.limited(7000.));
    s.step();
    assert(s.unit(1).target == s.ships[0].id && !s.unit(0).target);
    s.fire(0, 2);
    s.fire(1, 1);
    s.fire(2);
    assert(s.view().credited == 1 && !s.view(1).credited && !s.view(2).credited);
    assert(s.world.pilot(0).credits == initial + 300 && !s.world.pilot(2).credits);
    s.next();
    s.fire(0, 0, 500000., first);
    assert(s.view().left == 4);
    s.clear();
    s.next();
    s.clear();
    s.next();
    assert(s.view().wave == 4 && s.unit(0).commandHull == 70000.);
    s.fire(1);
    s.fire(0, 0, 15000.);
    assert(s.unit(0).shield == 15000. && s.unit(0).hull == 70000.);
    SectorRoutes::place(s.ships[0], {});
    s.step(400);
    assert(s.unit(0).shield == 15000. && s.unit(0).life != first);
    s.fire(0);
    assert(s.view().stage == Stage::Barrier && s.view().escorts == 3 && s.unit(0).barrier);
    WingmanBrain brain;
    brain.target = s.unit(0).id;
    brain.life = s.unit(0).life;
    assert(brain.choose(s.world.fight(0), s.unit(0).position, s.unit(0).position) != &s.unit(0));
    s.fire(0);
    assert(s.unit(0).hull == 70000. && s.unit(0).shield == 30000.);
    for (int i = 2; i < 5; ++i) s.fire(i);
    assert(s.view().stage == Stage::Exposed && !s.unit(0).barrier && !s.unit(0).shield);
    const auto before = s.world.pilot(0).credits;
    s.fire(0);
    auto& owner = s.world.pilot(0);
    assert(s.view().phase == Phase::Victory && s.view().credited == 15);
    assert(owner.credits == before + 70000 && owner.points == 4 && owner.pulse[2] == 5000);
    assert(guest.settle(owner));
    s.step(A::Aftermath);
    assert(!s.world.assault.active() && !s.view().credited && owner.credits == before + 70000);
    PilotAccount resumed;
    assert(resumed.open("assault.profile", ProfileKind::Offline));
    assert(resumed.profile.credits == owner.credits && resumed.profile.points == 4 && resumed.profile.arms.pulse[2] == 5000);
    SectorWorld restart;
    assert(!restart.assault.active() && restart.fight(0).enemies.size() == WorldContacts);
}

void shared()
{
    Session s;
    s.join(0, 1);
    s.start();
    s.join(1, 2);
    s.join(2, 3);
    s.ships[2].map = 1;
    s.step();
    assert(s.view().pilots == 1 && s.view(2).left == 3 && !s.world.view(2).contacts[WorldContacts].id);
    auto invalid = s.world.view(0);
    invalid.contacts[WorldContacts].species = Species::Harbinger;
    assert(!validRoster(invalid, 0));
    invalid = s.world.view(0);
    invalid.assault.left = 12;
    assert(!validRoster(invalid, 0));
    s.fire(0, 1, 1.);
    s.clear();
    assert(!s.view(1).credited);
    s.next();
    assert(s.view().pilots == 2 && s.view().left == 6);
    s.ships[0] = {};
    s.step();
    s.clear(1);
    s.join(3, 1);
    assert(s.view(3).credited == 1 && s.view(1).credited == 2);
    s.ships[1] = s.ships[2] = s.ships[3] = {};
    s.step(A::Abandon - 1);
    assert(s.view().frozen && s.view().seconds == 15);
    s.step();
    assert(s.view().phase == Phase::Withdrawn && s.world.assault.awards.size() == 2);
    assert(s.world.assault.awards.at({1}).credits == 2250 && s.world.assault.awards.at({2}).credits == 3000);
}

void defeat(Field home)
{
    Session s;
    s.join(0, 1);
    s.start();
    s.clear();
    s.next();
    const auto before = s.world.pilot(0).credits;
    const auto shelteredHull = s.world.pilot(0).hull;
    for (int t = 0; t < 900 * 60 && s.world.assault.running(); ++t)
    {
        s.step(1, home);
        for (const auto& unit : s.world.fight(0).enemies)
            if (unit.raider && !unit.respawn)
                assert((unit.position - Outpost01).squared() >= A::Clearance * A::Clearance - .01);
        if (t == 40 * 60) assert(s.view().integrity[0] + s.view().integrity[1] + s.view().integrity[2] < 300);
    }
    assert(s.view().phase == Phase::Defeat && s.view().jam == 600 && s.world.gates.relayJammed);
    assert(s.world.pilot(0).credits == before + 2250 && s.world.pilot(0).hull == shelteredHull);
    s.step(A::Aftermath);
    auto timeout = s.world.assault;
    for (int t = 0; t < A::Setback; ++t)
        timeout.advance(s.world.fight(0), s.ships, s.world.gates.keys, true, true, false, s.random);
    assert(!timeout.jammed());
    PilotAccount account;
    Input jump;
    jump.action = unsigned(StationAction::Jump);
    jump.request = 1;
    assert(account.request(jump, s.ships[0], s.world.pilot(0), 0, 0, &s.world.gates));
    assert(account.result == StationResult::RelayJammed);
    for (int lane = 0; lane < 3; ++lane)
    {
        SectorRoutes::place(s.ships[0], A::Emitters[lane].point);
        s.step(180);
        assert(s.view().repaired[lane] == 50);
        s.step(180);
    }
    assert(!s.view().jam && !s.world.gates.relayJammed && s.world.commissioned);
}
}

int main(int argc, char** argv)
{
    assert(A::integrityPercent(0.) == 0);
    for (unsigned percent = 1; percent <= 100; ++percent)
    {
        const double boundary = percent * 12.;
        assert(A::integrityPercent(boundary) == percent);
        assert(A::integrityPercent(boundary - 11.99) == percent);
    }
    assert(argc == 2 || argc == 3);
    std::ifstream in(argv[1]);
    std::string tag;
    int count = 0;
    assert(in >> tag >> count && count == 166);
    std::vector<Collider> shapes(count);
    for (auto& c : shapes)
        assert(in >> c.position.x >> c.position.y >> c.position.z >> c.extent.x >> c.extent.y >> c.extent.z >> c.radius);
    engineeredDefense(argc == 3 ? argv[2] : nullptr);
    schedule();
    victory();
    shared();
    bossMotion({shapes.data(), count});
    defeat({shapes.data(), count});
}
