#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include "../Unreal/Source/Dorbit/CampaignGuide.h"
#include "../Unreal/Source/Dorbit/SectorWorld.h"
#include "../Unreal/Source/Dorbit/FlightAutopilot.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace
{
using namespace DorbitFlight;
namespace Story = Campaign;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #__VA_ARGS__); std::exit(1); } } while (false)

struct Session
{
    PilotAccount account;
    SentinelPilot pilot;
    Ship ship{1};

    void open(const char* file, ProfileKind kind)
    {
        account = {};
        REQUIRE(account.open(file, kind, PilotStart::Automation));
        pilot = {};
        pilot.id = 1;
        account.equip(pilot, true);
        REQUIRE(account.request({}, ship, pilot, 0, 600));
        REQUIRE(view().campaign.valid() && !view().campaign.scanning);
    }

    EncounterView view() const
    {
        EncounterView owner;
        account.describe(owner);
        return owner;
    }

    void advance()
    {
        account.progress(ship, pilot);
        REQUIRE(account.settle(pilot));
    }

    void order(StationAction action, StationResult result = StationResult::Ok, unsigned revision = 0)
    {
        Input input;
        input.life = ship.life;
        input.request = account.handled + 1;
        input.action = unsigned(action);
        input.transaction = revision ? revision : account.profile.revision + 1;
        if (action == StationAction::Dispatch) input.manifest[0] = 1;
        account.wait = 0;
        REQUIRE(input.valid() && account.request(input, ship, pilot, 0, 600));
        REQUIRE(account.result == result && account.profile.campaign == pilot.campaign);
    }

    // Place one real patrol contact in clear firing range. The world must move
    // the pilot to the right encounter, resolve a hit and publish the kill.
    unsigned defeat(const Story::Mission& m)
    {
        SectorWorld world;
        world.bind(0, 1);
        world.pilot(0) = pilot;
        Ship ships[Capacity]{{1}};
        ships[0].map = unsigned(Story::destination(m));
        ships[0].z = 300000;
        Input commands[Capacity]{};
        world.advance(ships, commands, {});
        auto& fight = world.fight(0);
        auto& shooter = world.pilot(0);
        shooter.reload = 0;
        shooter.fittedDamage = 250000;
        for (auto& enemy : fight.enemies)
        {
            if (enemy.openingGuard() || std::string_view(enemy.stats().model) != m.kind) continue;
            enemy.position = ships[0].position() + Vector{10000, 0, 0};
            auto owner = observe(fight, 0);
            account.describe(owner);
            const auto goal = Story::marker(owner, ships[0]);
            REQUIRE(goal.name && goal.position.z == enemy.position.z);
            commands[0].target = enemy.id;
            commands[0].encounter = enemy.life;
            commands[0].fire = 1;
            world.advance(ships, commands, {});
            REQUIRE(enemy.respawn && shooter.defeatedCount == 1 && shooter.combatMap == ships[0].map);
            ship = ships[0];
            pilot = shooter;
            advance();
            REQUIRE(!pilot.defeatedCount);
            ship = Ship{1};
            return unsigned(enemy.stats().reward);
        }
        REQUIRE(false);
        return 0;
    }

    void fly(const Story::Mission& m, Story::Channel choice)
    {
        ship.map = unsigned(m.map);
        for (unsigned i = 0; i < (m.type == Story::Type::Route ? m.required : 1u); ++i)
        {
            const auto goal = Story::marker(view(), ship);
            REQUIRE(goal.name && goal.plot && goal.runUp == (m.site.speed > 0.));
            REQUIRE(pilot.campaign.progress == i);
            const auto ticks = m.type == Story::Type::Scan ? 60 * m.required : 1;
            for (unsigned t = 0; t < ticks; ++t)
            {
                const auto point = Story::site(pilot.campaign, m.map, account.flightTick + 1.).position;
                ship.x = float(point.x);
                ship.y = float(point.y);
                ship.z = float(point.z);
                ship.vx = float(m.site.speed * 100.);
                if (m.site.align || m.site.choice)
                {
                    const auto aim = m.site.choice && choice == Story::Channel::Public ?
                        Story::ReturnGate : Story::Hubs[m.map];
                    const auto d = Story::flightPoint(aim) - ship.position();
                    ship.yaw = float(std::atan2(d.y, d.x) / Radians);
                    ship.pitch = float(std::atan2(d.z, std::hypot(d.x, d.y)) / Radians);
                }
                advance();
                if (t + 1 == ticks) continue;
                const auto live = view().campaign;
                REQUIRE(live.valid() && live.scanning == t + 1 && live.state.current() == &m);
                if (m.site.choice) REQUIRE(live.channel == choice);
            }
        }
        ship = Ship{1};
    }
};

void journey(ProfileKind kind, Story::Channel ending)
{
    Session run;
    const char* file = "story.profile";
    run.open(file, kind);
    auto& p = run.pilot;
    unsigned bounties = 0;
    for (int step = 0; step < Story::Count; ++step)
    {
        const auto before = p.campaign;
        const auto credits = p.credits, points = p.points;
        const auto& m = Story::Steps[step];
        REQUIRE(before.current() == &m);
        const auto guide = Story::instructions(m, Story::destination(m));
        REQUIRE(!guide.empty() && guide.find_first_of("{}?") == std::string::npos);
        const auto rebound = Story::instructions(m, Story::destination(m), {"Up", "Left", "Right", "Ctrl", "M3", "M4", "M5", "N1", "N2", "N3"});
        if (!step) REQUIRE(rebound.find("Up thrusts") != std::string::npos);
        Story::FlightKeys pad;
        pad.controller = true;
        pad.chart = "LB+Down";
        pad.steer = "RS";
        pad.forward = "LS";
        const auto controllerGuide = Story::instructions(m, Story::destination(m), pad);
        if (!step) REQUIRE(controllerGuide.find("RS steers. LS thrusts.") != std::string::npos);
        if (step == Story::index("survey_run")) REQUIRE(controllerGuide.find("LB+Down") != std::string::npos);
        if (m.type == Story::Type::Kill)
        {
            REQUIRE(rebound.find("Ctrl to fire") != std::string::npos);
            REQUIRE(rebound.find("M5 to lock") != std::string::npos);
        }
        if (guide.find("Shift") != std::string::npos) REQUIRE(rebound.find("M4") != std::string::npos);
        if (guide.find("RMB") != std::string::npos) REQUIRE(rebound.find("M3") != std::string::npos);
        if (guide.find("press J") != std::string::npos) REQUIRE(rebound.find("N3") != std::string::npos);
        if (Story::destination(m) > 0)
        {
            const auto directions = Story::instructions(m, 0, {"W","A","D","Space","M3","M4","M5","N1","N2","N3"});
            REQUIRE(directions.find("N1 to approach") != std::string::npos);
            REQUIRE(directions.find("Press N2") != std::string::npos);
        }
        REQUIRE(Story::radio({}, before, true, false) == Story::transmission(m));
        switch (m.type)
        {
        case Story::Type::Kill:
            for (unsigned n = 0; n < m.required; ++n) bounties += run.defeat(m);
            break;
        case Story::Type::Collect:
            p.cargo = {6, 4};
            run.advance();
            REQUIRE(p.campaign == before); // Merely holding ore isn't a pickup.
            p.salvaged = 10;
            run.advance();
            break;
        case Story::Type::Deliver:
            run.ship.map = 1;
            run.order(StationAction::DeliverStory, StationResult::OutOfService);
            run.ship.map = 0;
            REQUIRE(p.cargo[0] == 6);
            run.order(StationAction::DeliverStory);
            run.order(StationAction::DeliverStory, StationResult::Duplicate, run.account.profile.revision);
            REQUIRE(p.cargo[0] == 1);
            break;
        case Story::Type::Contract: run.order(StationAction::AcceptHunt); break;
        case Story::Type::LabUpgrade:
            run.order(step == 10 ? StationAction::Instant : StationAction(26));
            if (step == 10) REQUIRE(run.account.production.stock[3] == 50 && run.account.production.stock[4] == 50);
            break;
        case Story::Type::Research:
            run.order(StationAction(95), StationResult::SkillLocked);
            REQUIRE(p.campaign == before);
            run.order(StationAction::Learn);
            break;
        case Story::Type::LabShip: run.order(StationAction::Dispatch); break;
        default: run.fly(m, ending); break;
        }
        const auto saved = run.account.profile;
        REQUIRE(saved.campaign.step == step + 1 && !run.view().campaign.scanning);
        // Two story scans also finish a first survey at the very same site.
        // Check the separate awards before reopening the pilot at each step.
        if (step == Story::index("night_shift") || step == Story::index("grey_ink"))
        {
            REQUIRE(saved.expedition.archive & Expedition::State::bit(m.map, 3));
            REQUIRE(saved.credits == credits + m.reward.credits + (m.map == 0 ? 1000u : 2000u));
            REQUIRE(saved.points == points + m.reward.research + 1);
        }
        REQUIRE(!Story::radio(before, saved.campaign, false, false).empty());
        run.open(file, kind);
        REQUIRE(!std::memcmp(&saved, &run.account.profile, sizeof(saved)));
        REQUIRE(p.campaign == saved.campaign && p.credits == saved.credits && p.points == saved.points);
    }
    REQUIRE(p.campaign.complete() && p.campaign.channel == ending);
    REQUIRE(p.expedition.archive == (Expedition::State::bit(0, 3) | Expedition::State::bit(1, 3)));
    REQUIRE(p.credits == 18000 + 355200 + bounties - 1500 + 3000 && p.points == 52 + 2);
    REQUIRE(Story::radio({}, p.campaign, true, false).find(
        ending == Story::Channel::Public ? "roll call" : "laughing") != std::string::npos);
    REQUIRE(!Story::marker(run.view(), run.ship).name);
    REQUIRE(!std::remove(file));
}

void combat()
{
    Encounter scene;
    Ship ships[Capacity]{};
    Input commands[Capacity]{};
    PilotAccount accounts[3];
    for (int i = 0; i < 3; ++i)
    {
        auto& a = accounts[i];
        REQUIRE(a.open("", ProfileKind::Server, PilotStart::Automation));
        a.profile.campaign = {3, 1};
        ships[i].id = i + 1;
        scene.fight.bind(i, ships[i].id);
        auto& p = scene.fight.pilots[i];
        a.equip(p, true);
        p.fittedDamage = 800;
        ships[i].x = 52900;
        ships[i].y = -2600;
        ships[i].z = 6500;
        commands[i].target = 2;
        commands[i].encounter = 1;
        commands[i].fire = i < 2;
    }
    auto tick = [&]()
    {
        scene.advance(ships, commands, {});
        for (int i = 0; i < 3; ++i)
        {
            auto& p = scene.fight.pilots[i];
            accounts[i].progress(ships[i], p);
            REQUIRE(accounts[i].settle(p));
        }
    };
    tick();
    for (int i = 0; i < 3; ++i)
    {
        REQUIRE(accounts[i].profile.campaign.step == (i == 2 ? 3 : 4));
        REQUIRE(accounts[i].profile.credits == (i == 2 ? 18000u : 19350u));
    }
    auto view = observe(scene.fight, 2);
    accounts[2].describe(view);
    REQUIRE(Story::marker(view, ships[2]).position.y == view.contacts[2].position.y);
    auto& collector = scene.fight.pilots[2];
    collector.campaign = {6};
    scene.fight.boxes[1] = {ships[2].position(), {4}, 300, 2};
    ships[0].x = ships[1].x = 0;
    for (int i = 0; i < 24; ++i) tick();
    REQUIRE(accounts[2].profile.campaign == Story::State{6, 4});
    REQUIRE(accounts[2].profile.cargo[0] == 4 && accounts[0].profile.campaign.step == 4);
}

void activeHold()
{
    Session run;
    run.open("", ProfileKind::Offline);
    run.pilot.cargo = {5};
    run.order(StationAction::BuyShip);
    run.order(StationAction::SwitchShip);
    REQUIRE(run.ship.model == 0 && run.pilot.holdCapacity() == 100);
    run.pilot.cargo = {0, 99};
    run.pilot.campaign = {6, 9};
    Encounter scene;
    scene.fight.pilots[0] = run.pilot;
    scene.fight.boxes[0] = {run.ship.position(), {10}, 300, 1};
    Ship ships[Capacity]{run.ship};
    Input idle[Capacity]{};
    for (int tick = 0; tick < 24; ++tick)
    {
        scene.advance(ships, idle, {});
        auto& pilot = scene.fight.pilots[0];
        run.account.progress(ships[0], pilot);
        REQUIRE(run.account.settle(pilot));
    }
    run.pilot = scene.fight.pilots[0];
    auto owner = observe(scene.fight, 0);
    run.account.describe(owner);
    REQUIRE(validOwner(owner, ships[0]) && ownerProfile(owner).campaign.step == 7);
    REQUIRE(owner.hold == Cargo{1, 99} && scene.fight.boxes[0].cargo[0] == 9);
    run.order(StationAction::DeliverStory, StationResult::NeedCargo);
    run.order(StationAction(unsigned(StationAction::SwitchShip) + Waymark));
    run.order(StationAction::DeliverStory);
    REQUIRE(run.pilot.campaign.step == 8 && run.pilot.cargo == Cargo{});
    REQUIRE(run.view().yard.parked[0].cargo == Cargo{1, 99});
}

void rescueCredit()
{
    PilotAccount account;
    REQUIRE(account.open("", ProfileKind::Server));
    account.profile.campaign = {22, 1}; // One more Skirmisher in M2.
    SectorWorld world;
    Ship ships[Capacity]{{1}, {2}};
    Input commands[Capacity]{};
    for (int i = 0; i < 2; ++i)
    {
        world.bind(i, ships[i].id);
        ships[i].map = 1;
        ships[i].z = 300000;
        commands[i].target = commands[i].encounter = 1;
    }
    account.equip(world.pilot(0), true);
    world.advance(ships, commands, {});
    auto& enemy = world.fight(0).enemies[0];
    enemy.position = ships[0].position() + Vector{10000, 0, 0};
    commands[0].fire = 1;
    world.advance(ships, commands, {});
    REQUIRE(world.pilot(0).contributed == enemy.mask());
    commands[0].fire = 0;
    world.pilot(0).respawn = 1;
    commands[1].fire = 1;
    world.pilot(1).fittedDamage = 5000;
    world.advance(ships, commands, {});
    auto& rescued = world.pilot(0);
    REQUIRE(enemy.respawn && ships[0].map == 0 && rescued.combatMap == 1);
    account.progress(ships[0], rescued);
    REQUIRE(account.settle(rescued) && account.profile.campaign.step == 23);
}

void migration(ProfileKind kind)
{
    const char* file = "legacy.profile";
    StationStorage::Record old{};
    old.kind = kind;
    old.version = 12;
    old.profile.credits = 5000;
    old.profile.cargo[0] = 5;
    REQUIRE(buyShip(old.profile, 0) == ShipyardResult::Ok);
    ++old.profile.revision;
    REQUIRE(switchShip(old.profile, 0) == ShipyardResult::Ok);
    ++old.profile.revision;
    old.profile.cargo[1] = 25;
    const auto* bytes = reinterpret_cast<const unsigned char*>(&old);
    const auto checksum = StationStorage::digestBytes(bytes, 3400);
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes), 3400);
    out.write(reinterpret_cast<const char*>(&checksum), sizeof(checksum));
    out.close();
    Session run;
    run.open(file, kind);
    REQUIRE(run.pilot.campaign == Story::State{} && run.pilot.credits == 5000 && run.pilot.cargo[1] == 25);
    REQUIRE(run.pilot.model == 0 && run.pilot.holdCapacity() == 100 && run.view().yard.parked[Waymark].cargo[0] == 5);
    REQUIRE(run.view().stored == 0 && run.view().owned == 1);
    run.order(StationAction::SkipGroundwork, StationResult::StoryChanged);
    run.order(StationAction::SkipFoothold);
    run.open(file, kind);
    run.order(StationAction::SkipFoothold, StationResult::Duplicate, 3);
    run.order(StationAction::SkipFoothold, StationResult::StoryChanged);
    REQUIRE(run.pilot.credits == 22300 && run.pilot.campaign.step == 10);
    run.order(StationAction::SkipGroundwork);
    run.open(file, kind);
    REQUIRE(run.pilot.model == 0 && run.view().yard.parked[Waymark].cargo[0] == 5);
    REQUIRE(run.pilot.credits == 33800 && run.pilot.campaign.step == 16 && run.account.production.stock[3] == 50);
    auto broken = run.account.profile;
    broken.campaign = {64};
    REQUIRE(!run.account.save(broken));
    REQUIRE(!std::remove(file));
}

void interruptions()
{
    Session run;
    const char* file = "scan.profile";
    run.open(file, ProfileKind::Offline);
    run.pilot.campaign = {2};
    run.ship = {1, 0, 52000, -6000};
    run.ship.x = float(Story::site({2}, 0).position.x);
    run.advance();
    REQUIRE(run.view().campaign.scanning == 1);
    run.open(file, ProfileKind::Offline);
    REQUIRE(!run.view().campaign.scanning && run.pilot.campaign.step == 2);
    run.advance();
    run.order(StationAction::SkipFoothold);
    REQUIRE(run.view().campaign.valid() && !run.view().campaign.scanning);
    REQUIRE(!std::remove(file));

    CampaignView view;
    view.scanning = 1;
    REQUIRE(!view.valid());
    view.state = {63};
    REQUIRE(!view.valid());
    view.channel = Story::Channel::Private;
    REQUIRE(view.valid());
    view.scanning = 360;
    REQUIRE(!view.valid());
    REQUIRE(Story::radio({8}, {10}, false, false).find(Story::Steps[8].done) != std::string::npos);
    REQUIRE(Story::radio({}, {10}, false, true).find("17,300") != std::string::npos);
}

void approach(Ship& ship, Field field, Story::State state, int from = -1)
{
    EncounterView owner;
    owner.campaign.state = state;
    const auto goal = Story::marker(owner, ship);
    REQUIRE(goal.name && goal.plot && field.count > 0);
    const auto& m = *state.current();
    FlightAutopilot route;
    constexpr int destination = 10000; // FlightPilot's journal waypoint.
    route.start(ship, destination, false, goal.approachRange(), goal.moving);
    for (int t = 0; route.enabled() && t < 9000; ++t)
    {
        owner.campaign.tick = t;
        const auto cmd = route.command(ship, field, destination, Story::marker(owner, ship).position);
        REQUIRE(cmd.valid());
        simulate(ship, cmd, field);
    }
    if (route.status() != FlightAutopilot::Status::Arrived)
        std::fprintf(stderr, "%s checkpoint %d from map %d: status %d at %.0f %.0f %.0f\n",
            m.id, state.progress, from, int(route.status()), ship.x, ship.y, ship.z);
    REQUIRE(route.status() == FlightAutopilot::Status::Arrived);

    if (m.site.speed)
    {
        REQUIRE(!Story::onSite(Story::site(state, m.map), m.map, ship, 0.));
        REQUIRE((ship.position() - goal.position).squared() > goal.radius * goal.radius);
        return;
    }
    // The pilot still aims the scanner after the navigator stops.
    if (m.site.align || m.site.choice)
    {
        const auto d = Story::flightPoint(Story::Hubs[m.map]) - ship.position();
        Input aim;
        aim.life = ship.life;
        aim.yaw = float(std::atan2(d.y, d.x) / Radians);
        aim.pitch = float(std::atan2(d.z, std::hypot(d.x, d.y)) / Radians);
        REQUIRE(aim.valid());
        for (int t = 0; t < 20; ++t) simulate(ship, aim, field);
    }
    REQUIRE(Story::onSite(Story::site(state, m.map, owner.campaign.tick), m.map, ship, 0.));
}

void navigation(const char* path)
{
    std::ifstream in(path);
    std::string tag;
    int count = 0;
    REQUIRE((in >> tag >> count) && count == 166);
    std::vector<Collider> shapes(count);
    for (auto& c : shapes)
        REQUIRE(in >> c.position.x >> c.position.y >> c.position.z >> c.extent.x >> c.extent.y >> c.extent.z >> c.radius);
    const Field map{shapes.data(), count};
    Ship ship{1};
    for (const int step : {0, 1, 2, 5, 8}) approach(ship, map, {std::uint8_t(step)});

    for (const auto& gate : SectorRoutes::Gates)
    {
        Ship arrival{1};
        SentinelPilot pilot;
        arrival.map = gate.source;
        SectorRoutes::place(arrival, gate.position);
        REQUIRE(transfer(arrival, pilot, 0, gate.destination) == StationResult::Ok);
        const auto field = sectorField(arrival.map, map);
        for (int step = 0; step < Story::Count; ++step)
        {
            const auto& m = Story::Steps[step];
            if (m.map != int(arrival.map) || !m.site.radius) continue;
            Ship travelling = arrival;
            const auto points = m.type == Story::Type::Route ? m.required : 1u;
            for (unsigned i = 0; i < points; ++i)
            {
                const Story::State state{std::uint8_t(step), std::uint8_t(i)};
                approach(travelling, field, state, int(gate.source));
                if (i)
                {
                    // A returning pilot can resume at any saved hoop from this gate.
                    Ship resumed = arrival;
                    approach(resumed, field, state, int(gate.source));
                }
            }
        }
    }
}
}

int main(int argc, char** argv)
{
    REQUIRE(argc == 2);
    navigation(argv[1]);
    combat();
    activeHold();
    rescueCredit();
    interruptions();
    for (const auto kind : {ProfileKind::Offline, ProfileKind::Server})
    {
        migration(kind);
        journey(kind, Story::Channel::Public);
        journey(kind, Story::Channel::Private);
    }
}
