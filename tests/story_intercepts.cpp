#include "../Unreal/Source/Dorbit/CampaignGuide.h"
#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include "../Unreal/Source/Dorbit/SectorWorld.h"
#include <cassert>
#include <fstream>

namespace
{
using namespace DorbitFlight;
namespace Story = Campaign;

struct Session
{
    SectorWorld world;
    Ship ships[Capacity]{};
    Input inputs[Capacity]{};
    PilotAccount accounts[3]{};
    Field field{};

    void join(int slot, unsigned id, unsigned key, Story::State state, unsigned map, Vector position)
    {
        world.bind(slot, id, {key, 1, 2, 3});
        world.locate(slot, map);
        auto& ship = ships[slot];
        ship = Ship{id};
        ship.map = map;
        SectorRoutes::place(ship, position);
        ship.yaw = ship.pitch = 0;
        inputs[slot] = {};
        auto& account = accounts[slot];
        account = {};
        assert(account.open("", ProfileKind::Server, PilotStart::Automation));
        account.profile.campaign = state;
        account.equip(world.pilot(slot), true);
    }

    void advance(int count = 1)
    {
        while (count--)
        {
            world.advance(ships, inputs, field);
            for (int i = 0; i < 3; ++i)
            {
                if (!ships[i].id || world.pilot(i).escort) continue;
                auto& pilot = world.pilot(i);
                accounts[i].progress(ships[i], pilot, world.campaignTick());
                assert(accounts[i].settle(pilot));
            }
        }
    }

    EncounterView view(int slot = 0)
    {
        auto view = world.view(slot);
        accounts[slot].describe(view);
        assert(view.campaign.tick == world.campaignTick());
        assert(validOwner(view, ships[slot]) && validRoster(view, ships[slot].map));
        return view;
    }

    void fire(int slot, unsigned id, unsigned life, int damage)
    {
        auto& input = inputs[slot];
        input.fire = 1;
        input.target = id;
        input.encounter = life;
        world.pilot(slot).fittedDamage = damage;
        assert(input.valid(rosterSize(ships[slot].map)));
    }
};

void approaches(Field home)
{
    int total = 0;
    for (std::uint8_t step = 0; step < Story::Count; ++step)
    {
        const auto& m = Story::Steps[step];
        if (!m.site.intercept) continue;
        Session s;
        s.field = home;
        const auto point = Story::site({step}, m.map, 2).position;
        s.join(0, 1, 10, {step}, m.map, point - Vector{26000,0,0});
        s.advance();
        assert(s.view().contacts[5].respawn && s.view().contacts[6].respawn);
        s.ships[0].x = float(point.x - 5500.);
        s.advance();
        const auto owner = s.view();
        assert(owner.campaign.intercept == step + 1);
        for (int j = 0; j < 2; ++j)
        {
            const auto& unit = s.world.fight(0).enemies[5 + j];
            if (j >= m.site.intercept) { assert(unit.respawn); continue; }
            ++total;
            assert(unit.target == 1 && !unit.respawn && unit.reload == 90 + j * 60);
            assert(unit.id == 6u + j && unit.life == owner.contacts[5 + j].life);
            assert(clearSegment(sectorField(m.map, home), unit.position, unit.position));
        }
        // A retreat is final for a site, even on another connection and life.
        s.ships[0].x = s.ships[0].y = s.ships[0].z = 0;
        s.advance();
        assert(s.view().contacts[5].respawn && s.view().contacts[6].respawn);
        s.join(0, 5, 10, {step}, m.map, point);
        s.advance();
        assert(!s.view().campaign.intercept && s.view().contacts[5].respawn && s.view().contacts[6].respawn);
    }
    assert(total == 24);
}

void firstLight(Field home)
{
    Session s;
    s.field = home;
    constexpr Story::State step{std::uint8_t(Story::index("first_light"))};
    const auto point = Story::site(step, 0).position;
    s.join(0, 1, 10, step, 0, point);
    s.join(1, 2, 11, {}, 0, {});
    s.join(2, 3, 12, {}, 1, point);
    s.ships[0].yaw = s.inputs[0].yaw = 180;
    s.advance();
    const auto spawned = s.view();
    const auto life = spawned.contacts[5].life;
    assert(spawned.campaign.intercept && !s.view(1).campaign.intercept);
    assert(s.view(1).contacts[5].life == life && s.view(2).contacts[5].respawn);
    s.advance(89);
    assert(!s.view().contacts[5].shots && s.view().campaign.scanning == 90);
    s.advance(22);
    assert(s.view().contacts[5].shots && s.view().campaign.scanning == 112);
    assert(s.world.pilot(0).hull < s.world.pilot(0).maximumHull());

    s.join(1, 4, 11, step, 0, point + Vector{0,2000,0});
    s.advance();
    assert(s.view(1).campaign.intercept && s.view(1).contacts[5].life == life && s.view(1).contacts[6].respawn);
    s.ships[0].yaw = s.inputs[0].yaw = 0;
    for (int i : {0, 1}) s.fire(i, 6, life, 800);
    s.advance();
    for (int i : {0, 1})
    {
        auto view = s.view(i);
        assert(view.credits == 18150 && view.contacts[5].share == 150 && view.kills == 1);
        assert(view.contacts[5].respawn == 1 && view.contacts[5].loot && view.campaign.state == step);
    }
    assert(s.view(2).credits == 18000 && !s.view(2).contacts[5].loot);
    s.advance(605);
    assert(s.view().contacts[5].respawn && s.view().kills == 1);
    // A new account can start its own wave. Old locks cannot damage it.
    s.join(2, 5, 13, step, 0, point);
    s.advance(2);
    assert(!s.view().contacts[5].respawn && s.view().contacts[5].life > life);
    assert(s.view().volley == Volley::Stale && !s.view().contacts[5].share && s.view().shots == 1);

    s.inputs[0].weapon = s.inputs[0].press = 1;
    s.inputs[0].rocketTarget = 6;
    s.inputs[0].rocketLife = life;
    const auto ammo = s.view().rockets;
    s.advance();
    assert(s.view().rocketResult == RocketResult::InvalidTarget && s.view().rockets == ammo);

    auto bad = s.view();
    bad.contacts[5].species = Species::Sentinel;
    assert(!validRoster(bad, 0));
    bad = s.view();
    bad.contacts[6].respawn = 0;
    assert(!validRoster(bad, 0));
    bad = s.view();
    bad.campaign.intercept = 255;
    assert(!validOwner(bad, s.ships[0]));
}

void survivingGroup(Field home)
{
    Session s;
    s.field = home;
    constexpr Story::State step{std::uint8_t(Story::index("long_distance"))};
    const auto point = Story::site(step, 0).position;
    s.join(0, 1, 10, step, 0, point);
    s.advance();
    const auto before = s.view();
    s.fire(0, 6, before.contacts[5].life, 1800);
    s.advance();
    assert(s.view().contacts[5].respawn && !s.view().contacts[6].respawn);
    s.join(1, 2, 11, step, 0, point);
    s.advance();
    const auto late = s.view(1);
    assert(late.campaign.intercept && late.contacts[5].respawn && !late.contacts[5].share);
    assert(!late.contacts[6].respawn && late.contacts[6].life == before.contacts[6].life);
    s.ships[0].x = s.ships[1].x = 0;
    s.advance();
    assert(!s.view().campaign.intercept && !s.view(1).campaign.intercept);
}

void scoutHunt()
{
    Session s;
    constexpr Story::State step{std::uint8_t(Story::index("first_contact"))};
    constexpr Vector clear{200000, 0, 50000};
    s.join(0, 1, 10, step, 0, Outpost01);
    s.advance();
    assert(s.view().contacts[5].respawn);
    s.join(0, 1, 10, step, 0, clear);
    // A campaign Scout also counts toward its own contract in slot three.
    auto& account = s.accounts[0];
    for (unsigned action : {541u, 542u, 540u})
        assert(applyStation(account.profile, {}, {}, StationAction(action), account.profile.revision + 1) == StationResult::Ok);
    account.equip(s.world.pilot(0));
    s.inputs[0].forward = s.inputs[0].cruise = 1;
    s.advance();
    assert(s.view().contacts[5].respawn);
    s.inputs[0] = {};
    s.advance();
    const auto view = s.view();
    const auto& scout = s.world.fight(0).enemies[5];
    assert(!scout.respawn && scout.reload == 240 && scout.target == 1 && scout.home().species == Species::Scout);
    assert(std::abs(std::sqrt((scout.position - s.ships[0].position()).squared()) - 19500.) < .1);
    assert(Story::marker(view, s.ships[0]).position.x == view.contacts[5].position.x);
    s.advance(239);
    assert(!scout.shots);
    s.advance();
    assert(scout.shots == 1);
    const auto first = scout.life;
    s.fire(0, 6, first, 1800);
    s.advance();
    assert(scout.respawn && s.view().campaign.state.progress == 1 && s.view().credits == 18300);
    assert(Hunts::count(account.profile) == 3 && Hunts::at(account.profile, 2).progress == 1);
    s.advance(179);
    assert(scout.respawn);
    s.advance(2);
    assert(!scout.respawn && scout.life > first && s.view().volley == Volley::Stale);
    s.fire(0, 6, scout.life, 1800);
    s.advance();
    assert(s.view().campaign.state.step == step.step + 1 && s.view().credits == 19800);
    s.advance(620);
    assert(scout.respawn && s.view().kills == 2);
    assert(!account.profile.hunt.progress && !Hunts::at(account.profile, 1).progress);
    assert(Hunts::at(account.profile, 2).progress == 2 && !s.view().campaign.intercept);
}

void retry()
{
    Session s;
    constexpr Story::State step{std::uint8_t(Story::index("field_test"))};
    constexpr Vector point{200000, 0, 50000};
    const Collider obstacle{point, {}, 30000};
    s.field = {&obstacle, 1};
    s.join(0, 1, 10, step, 0, point);
    s.advance();
    assert(s.view().contacts[5].respawn);
    s.field = {};
    s.join(1, 2, 11, step, 0, point + Vector{0,100000,0});
    s.advance();
    assert(s.view(1).contacts[5].target == 2 && !s.view().campaign.intercept);
    s.ships[0] = {};
    s.ships[1].x = 0;
    s.advance();
    assert(s.view(1).contacts[5].respawn && !s.view(1).contacts[5].loot);
    s.ships[1].x = float(point.x);
    s.advance(180);
    assert(!s.view(1).contacts[5].respawn);
    s.join(0, 3, 12, {}, 0, s.ships[1].position());
    s.world.pilot(0).escort = true;
    s.fire(0, 6, s.view(1).contacts[5].life, 1800);
    s.advance();
    assert(s.view(1).contacts[5].respawn && !s.view(1).contacts[5].loot && !s.view(1).kills);
    s.advance(180);
    assert(!s.view(1).contacts[5].respawn && !s.view(1).campaign.state.progress);
}
}

int main(int argc, char** argv)
{
    assert(argc == 2);
    std::ifstream in(argv[1]);
    std::string tag;
    int count = 0;
    assert(in >> tag >> count && count == 166);
    std::vector<Collider> shapes(count);
    for (auto& c : shapes)
        assert(in >> c.position.x >> c.position.y >> c.position.z >> c.extent.x >> c.extent.y >> c.extent.z >> c.radius);
    Field home{shapes.data(), count};
    approaches(home);
    firstLight(home);
    survivingGroup(home);
    scoutHunt();
    retry();
}
