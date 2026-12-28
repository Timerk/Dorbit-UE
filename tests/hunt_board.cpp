#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include "../Unreal/Source/Dorbit/SectorWorld.h"
#include <cassert>
#include <fstream>

namespace
{
using namespace DorbitFlight;
using Action = StationAction;
using Result = StationResult;
namespace H = Hunts;

void selection()
{
    Input cmd;
    cmd.request = 1;
    for (unsigned action = 539; action <= 564; ++action)
    {
        cmd.action = action;
        assert(cmd.valid() == (action >= 540 && action <= 563));
    }
    cmd.action = 551;
    cmd.batches = 2;
    assert(!cmd.valid());
    cmd.action = 563;
    cmd.batches = ProfileLimit;
    assert(cmd.valid());
    ++cmd.batches;
    assert(!cmd.valid());
    cmd.batches = 1;
    cmd.manifest[0] = 1;
    assert(!cmd.valid());

    H::Board board;
    StationProfile p;
    board.move(-1);
    assert(board.selected == 11 && board.action(false) == 551 && board.action(true) == 563);
    board.nextActive(p);
    assert(board.selected == 11);
    Ship moving{1};
    moving.vx = 900;
    moving.x = 40000;
    auto order = [&](unsigned action, Result expected, unsigned run = 1, bool alive = true)
    {
        const auto old = p;
        assert(applyStation(p, {false, alive, 0}, moving, Action(action), p.revision + 1, run) == expected);
        if (expected != Result::Ok) assert(!std::memcmp(&old, &p, sizeof(p)));
        assert(p.valid());
    };
    p.campaign = {9};
    order(board.action(false), Result::Dead, 1, false);
    order(board.action(false), Result::Ok);
    assert(p.campaign.step == 10 && p.credits == 5000 && p.points == 3);
    board.move(1);
    order(board.action(false), Result::Ok);
    order(8, Result::Ok);
    order(541, Result::HuntActive);
    order(542, Result::HuntsFull);
    order(554, Result::NoHunt);
    order(board.action(true), Result::Dead, 2, false);
    order(board.action(true), Result::Ok, 2);
    assert(!H::find(p, Species::Scout) && H::count(p) == 2);
    order(board.action(false), Result::Ok);
    assert(H::find(p, Species::Scout)->run == 5);
    order(board.action(true), Result::HuntChanged, 2);
    assert(applyStation(p, {}, {}, Action(board.action(true)), 4, 2) == Result::Duplicate);
    board.nextActive(p);
    assert(board.selected == 1);
    order(9, Result::HuntChanged);
    order(9, Result::Ok, 3);
    board.nextActive(p);
    assert(board.selected == 11 && H::find(p, Species::Custodian)->run == 1);
    assert(p.credits == 5000 && p.points == 3);

    // Polling Standing Orders must see a run outside slot zero.
    order(board.action(true), Result::Ok);
    PilotAccount account;
    account.profile = p;
    account.profile.campaign = {9};
    SentinelPilot pilot;
    account.equip(pilot, true);
    account.progress(moving, pilot);
    assert(pilot.campaign.step == 10);
}

struct Expected
{
    const char* name;
    unsigned map, kills, bounty, reward, points;
};

// Independent expected terms from hunting_contracts.gd and alien.gd, 8f50b76e.
constexpr Expected Catalog[] = {
    {"Scout", 0, 3, 300, 900, 1}, {"Sentinel", 0, 2, 1500, 4500, 2}, {"Heavy", 0, 1, 10000, 30000, 4},
    {"Skirmisher", 1, 4, 900, 6000, 2}, {"Raider", 1, 2, 3500, 10500, 3},
    {"Marauder", 2, 4, 14000, 18000, 3}, {"Warden", 2, 2, 22000, 31000, 4},
    {"Ravager", 3, 3, 32000, 42000, 4}, {"Overlord", 3, 2, 50000, 60000, 5},
    {"Needle", 7, 3, 36000, 72000, 5}, {"Grafter", 7, 2, 58000, 85000, 5},
    {"Custodian", 7, 1, 120000, 100000, 6}
};
static_assert(std::size(Catalog) == H::Count);

void contracts(ProfileKind kind)
{
    for (int i = 0; i < H::Count; ++i)
    {
        const auto& expected = Catalog[i];
        const auto& offer = H::Offers[i];
        assert(offer.map == expected.map && SectorRoutes::find(offer.map));
        assert(std::string_view(offer.target().model) == expected.name);
        PilotAccount account;
        assert(account.open({}, kind, PilotStart::Automation));
        Ship ship{1};
        SentinelPilot initial;
        account.equip(initial, true);
        Input accept;
        accept.action = H::Board{i}.action(false);
        accept.transaction = accept.request = 1;
        assert(accept.valid() && account.request(accept, ship, initial, 0, 600));
        assert(account.result == Result::Ok && H::count(initial) == 1);
        const auto* terms = H::find(initial, offer.species);
        assert(terms && terms->required == expected.kills && terms->reward == expected.reward &&
            terms->research == expected.points && !terms->progress);

        // Fresh encounter per kill. Use the actual sector roster, authority
        // volley, bounty, loot and inventory path, with an accelerated laser.
        ship.map = expected.map;
        const int shooters = kind == ProfileKind::Server ? 2 : 1;
        for (unsigned kill = 1; kill <= expected.kills + 1; ++kill)
        {
            Encounter scene;
            assert(scene.setSector(ship.map));
            auto& fight = scene.fight;
            const auto target = std::find_if(fight.enemies.begin(), fight.enemies.end(),
                [&](const auto& enemy) { return enemy.home().species == offer.species; });
            assert(target != fight.enemies.end());
            SentinelInput inputs[Capacity]{};
            for (int slot = 0; slot <= shooters; ++slot)
            {
                auto& input = inputs[slot];
                input.id = slot + 1;
                input.position = target->position - Vector{14000, 0, 0};
                input.target = target->id;
                input.encounter = target->life;
                input.fire = slot < shooters;
                fight.bind(slot, input.id);
                auto& pilot = fight.pilots[slot];
                account.equip(pilot, true);
                if (slot == shooters - 1) pilot.fittedDamage = 300000;
                if (slot == shooters) input.protectedZone = true;
            }
            const auto clear = [](Vector, Vector) { return true; };
            fight.step(inputs, clear);
            const auto& drop = fight.boxes[0];
            assert(drop.ticks && drop.source == target->id && !fight.boxes[1].ticks);
            for (std::size_t n = 0; n < drop.cargo.size(); ++n)
                assert(drop.cargo[n] >= offer.target().minimum[n] && drop.cargo[n] <= offer.target().maximum[n]);
            const auto spectator = observe(fight, shooters);
            assert(!spectator.kills && spectator.credits == account.profile.credits);
            assert(!std::memcmp(&spectator.hunt, &account.profile.hunt, sizeof(spectator.hunt)));
            for (int slot = 0; slot < shooters; ++slot)
            {
                auto& pilot = fight.pilots[slot];
                const auto share = expected.bounty / shooters;
                assert(pilot.kills == 1 && unsigned(pilot.share) == share);
                assert(pilot.credits == 18000 + kill * share + (kill >= expected.kills ? expected.reward : 0));
                assert(pilot.points == (kill >= expected.kills ? expected.points : 0));
                const auto* active = H::find(pilot, offer.species);
                if (kill < expected.kills) assert(active && active->progress == kill);
                else assert(!active);
            }
            auto& pilot = fight.pilots[0];
            pilot.combatMap = ship.map;
            account.progress(ship, pilot);
            assert(account.settle(pilot));
            auto view = observe(fight, 0);
            account.describe(view);
            assert(validOwner(view, ship));
            fight.step(inputs, clear);
            assert(pilot.kills == 1 && pilot.credits == view.credits && !fight.boxes[1].ticks);
        }
    }
}

void migration(ProfileKind kind)
{
    constexpr auto path = "hunt.profile";
    StationStorage::Record old{};
    old.version = 15;
    old.kind = kind;
    old.profile.revision = 8;
    old.profile.hunt = {4, 6, 7, 3210, 9};
    old.profile.gates.gates[1] = {23, GalaxyGates::SignalState::Active, 4};
    old.profile.jobs.tracked = 1;
    old.profile.jobs.steps[1] = 3;
    old.profile.campaign = {3, 1};
    const auto* bytes = reinterpret_cast<const unsigned char*>(&old);
    const auto checksum = StationStorage::digestBytes(bytes, 3448);
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes), 3448);
    out.write(reinterpret_cast<const char*>(&checksum), sizeof(checksum));
    out.close();
    PilotAccount account;
    assert(account.open(path, kind));
    assert(H::count(account.profile) == 1 && H::find(account.profile, Species::Sentinel)->run == 4);
    assert(account.profile.hunt.progress == 6 && account.profile.hunt.reward == 3210);
    ProfileFile file{path, kind};
    auto& p = account.profile;
    assert(file.transact(p, {}, {}, Action(542), 9) == Result::Ok);
    assert(file.transact(p, {}, {}, Action(540), 10) == Result::Ok);
    auto stale = p;
    --stale.hunt.progress;
    assert(file.commit(p, stale) == Result::Invalid);
    stale = p;
    ++stale.hunts.more[0].reward;
    assert(file.commit(p, stale) == Result::Invalid);
    auto next = p;
    next.credits = ProfileLimit;
    for (int i = 0; i < H::Limit; ++i) H::at(next, i).progress = H::at(next, i).required;
    assert(!H::settle(next));
    assert(file.commit(p, next) == Result::Ok);
    PilotAccount rejoined;
    assert(rejoined.open(path, kind));
    auto& saved = rejoined.profile;
    assert(!(saved.gates != old.profile.gates));
    assert(H::count(saved) == 3 && saved.jobs.steps[1] == 3 && saved.campaign == old.profile.campaign);
    assert(file.transact(saved, {}, {}, Action::BuyTern, 11) == Result::Ok);
    assert(saved.credits == ProfileLimit - 10000 + 900 + 3210 && saved.points == 10);
    assert(H::count(saved) == 1 && H::find(saved, Species::Heavy)->ready());
    assert(file.transact(saved, {}, {}, Action::BuyTern, 11) == Result::Duplicate);
    stale = saved;
    stale.hunt = old.profile.hunt;
    assert(file.commit(saved, stale) == Result::Invalid);
    // Pending payout with room on reopen, even before an order or kill.
    next = saved;
    next.credits = 100;
    assert(file.commit(saved, next) == Result::Ok);
    for (int i = 0; i < 2; ++i)
    {
        PilotAccount reopened;
        assert(reopened.open(path, kind) && reopened.profile.credits == 30100);
        assert(reopened.profile.points == 14 && !H::count(reopened.profile));
    }
    assert(std::remove(path) == 0);
}

void transferAndSave(ProfileKind kind)
{
    constexpr auto path = "jump-hunts.profile";
    PilotAccount account;
    assert(account.open(path, kind, PilotStart::Automation));
    SectorWorld world;
    Ship ship{1};
    world.bind(0, ship.id);
    account.equip(world.pilot(0), true);
    for (unsigned action : {540u, 549u, 551u})
    {
        Input order;
        order.action = action;
        order.request = order.transaction = account.profile.revision + 1;
        account.wait = 0;
        assert(order.valid() && account.request(order, ship, world.pilot(0), 0, 600));
        assert(account.result == Result::Ok);
        assert(account.request(order, ship, world.pilot(0), 0, 600));
        assert(account.profile.revision == order.transaction);
    }
    for (unsigned map : {1u, 3u, 7u})
    {
        SectorRoutes::place(ship, SectorRoutes::link(ship.map, map)->position);
        ship.jumpCooldown = 0;
        assert(transfer(ship, world.pilot(0), 0, map) == Result::Ok);
        world.locate(0, ship.map);
        assert(H::count(world.pilot(0)) == 3 && !world.pilot(0).contributed);
    }

    auto& fight = world.fight(0);
    auto& pilot = world.pilot(0);
    SentinelInput sample[Capacity]{};
    auto destroy = [&](unsigned id)
    {
        auto& enemy = fight.enemies[id - 1];
        pilot.reload = 0;
        pilot.fittedDamage = 300000;
        auto& input = sample[0];
        input.id = ship.id;
        input.position = enemy.position - Vector{14000, 0, 0};
        input.life = ship.life;
        input.fire = true;
        input.target = id;
        input.encounter = enemy.life;
        fight.step(sample, [](Vector, Vector) { return true; });
        pilot.combatMap = ship.map;
        account.progress(ship, pilot);
        assert(enemy.respawn && account.settle(pilot));
    };
    destroy(1);
    destroy(5);
    assert(pilot.credits == 18000 + 36000 + 120000 + 100000 && pilot.points == 6);
    assert(H::count(pilot) == 2 && !H::find(pilot, Species::Custodian));
    PilotAccount resumed;
    assert(resumed.open(path, kind));
    assert(resumed.profile.credits == pilot.credits && resumed.profile.points == 6);
    assert(H::find(resumed.profile, Species::Needle)->progress == 1);
    assert(!H::find(resumed.profile, Species::Scout)->progress && H::count(resumed.profile) == 2);

    // A competing save must prevent publication of a stale progress change.
    ProfileFile file{path, kind};
    assert(file.transact(resumed.profile, {}, {}, Action(552), 4, 1) == Result::Ok);
    ++H::find(pilot, Species::Needle)->progress;
    assert(!account.settle(pilot) && H::find(account.profile, Species::Needle)->progress == 1);
    StationProfile disk;
    assert(file.load(disk) == Result::Ok && H::count(disk) == 1 && H::find(disk, Species::Needle)->progress == 1);
    assert(std::remove(path) == 0);
}

void contribution()
{
    // One pilot is awaiting rescue and another disconnects after the hit.
    // Only the two remaining contributors share the bounty. A spectator
    // can pick up the single box without advancing their own hunt.
    SentinelRules fight;
    SentinelInput sample[Capacity]{};
    const auto clear = [](Vector, Vector) { return true; };
    const auto& enemy = fight.enemies[1];
    PilotAccount account;
    auto& p = account.profile;
    assert(applyStation(p, {}, {}, Action(541), 1) == Result::Ok);
    assert(applyStation(p, {}, {}, Action(540), 2) == Result::Ok);
    assert(applyStation(p, {}, {}, Action(542), 3) == Result::Ok);
    for (int i = 0; i < 4; ++i)
    {
        auto& request = sample[i];
        request.id = i + 1;
        request.target = enemy.id;
        request.encounter = enemy.life;
        request.position = enemy.position - Vector{14000, 0, 0};
        request.fire = i < 2;
        fight.bind(i, request.id);
        account.equip(fight.pilots[i], true);
    }
    fight.step(sample, clear);
    assert(!enemy.respawn && fight.pilots[0].contributed && fight.pilots[1].contributed);
    fight.pilots[0].respawn = 180;
    sample[1] = {};
    sample[2].fire = true;
    fight.pilots[2].fittedDamage = 2000;
    fight.step(sample, clear);
    assert(enemy.respawn && !fight.pilots[1].id);
    for (int i : {0, 2, 3})
    {
        const auto& pilot = fight.pilots[i];
        assert(pilot.credits == (i == 3 ? 0u : 150u) && H::count(pilot) == 3);
        assert(H::find(pilot, Species::Scout)->progress == unsigned(i != 3));
        assert(!H::find(pilot, Species::Sentinel)->progress && !H::find(pilot, Species::Heavy)->progress);
    }
    sample[3].position = fight.boxes[0].position;
    for (int i = 0; i < 12; ++i) fight.step(sample, clear);
    assert(!fight.boxes[0].ticks && cargoUnits(fight.pilots[3].cargo));
    assert(!H::find(fight.pilots[3], Species::Scout)->progress);
}

void validation()
{
    StationProfile p;
    for (unsigned i = 0; i < 3; ++i)
        assert(applyStation(p, {}, {}, Action(542 - i), i + 1) == Result::Ok);
    SentinelRules fight;
    PilotAccount account;
    account.profile = p;
    account.equip(fight.pilots[0], true);
    auto owner = observe(fight, 0);
    account.describe(owner);
    Ship ship{1};
    assert(validOwner(owner, ship));
    assert(!H::count(observe(fight, 1)));
    for (int i = 0; i < 5; ++i)
    {
        auto bad = owner;
        if (i == 0) bad.hunts.species[2] = Species(99);
        if (i == 1) bad.hunts.species[2] = bad.hunts.species[0];
        if (i == 2) bad.hunts.more[1].run = bad.hunt.run;
        if (i == 3) bad.hunts.more[1].progress = 4;
        if (i == 4) bad.hunts.more[1] = {};
        assert(!validOwner(bad, ship) && !ownerProfile(bad).valid());
    }
    for (int i = 0; i < H::Limit; ++i) H::at(p, i).progress = H::at(p, i).required;
    p.credits = ProfileLimit - 30000;
    assert(H::settle(p) && p.credits == ProfileLimit - 24600 && p.points == 3);
    assert(H::count(p) == 1 && H::find(p, Species::Heavy)->ready() && !H::settle(p));
}
}

int main()
{
    selection();
    validation();
    contribution();
    for (auto kind : {ProfileKind::Offline, ProfileKind::Server})
    {
        contracts(kind);
        migration(kind);
        transferAndSave(kind);
    }
}
