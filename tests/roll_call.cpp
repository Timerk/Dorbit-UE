#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include "../Unreal/Source/Dorbit/RollCallGuide.h"
#include "../Unreal/Source/Dorbit/FlightAutopilot.h"
#include "../Unreal/Source/Dorbit/OfflineWingman.h"
#include <cassert>
#include <fstream>
#include <set>

namespace
{
using namespace DorbitFlight;
namespace Q = RollCall;
using Result = StationResult;

struct Session
{
    PilotAccount account;
    SentinelPilot pilot;
    Ship ship{1};
    Q::State& jobs() { return pilot.jobs; }

    Q::View view() const
    {
        EncounterView owner;
        account.describe(owner);
        assert(owner.jobs.valid() && !(owner.jobs.state != pilot.jobs));
        return owner.jobs;
    }

    void open(ProfileKind kind)
    {
        account = {};
        pilot = {};
        ship = Ship{1};
        assert(account.open("jobs.profile", kind));
        account.equip(pilot, true);
        assert(account.request({}, ship, pilot, 0, 600));
        assert(!view().activity.hold);
    }

    void order(unsigned action, Result expected = Result::Ok, unsigned revision = 0)
    {
        Input input;
        input.life = ship.life;
        input.action = action;
        input.request = account.handled + 1;
        input.transaction = revision ? revision : account.profile.revision + 1;
        const auto before = account.profile;
        account.wait = 0;
        assert(input.valid() && account.request(input, ship, pilot, 0, 600));
        assert(account.result == expected);
        if (expected != Result::Ok)
            assert(!std::memcmp(&before, &account.profile, sizeof(before)));
        assert(!(view().state != account.profile.jobs));
    }

    void pose(Vector point, int ticks = 1, float speed = 0)
    {
        ship.x = float(point.x);
        ship.y = float(point.y);
        ship.z = float(point.z);
        ship.vx = speed;
        while (ticks--)
        {
            account.progress(ship, pilot);
            assert(account.settle(pilot));
            view();
        }
    }
};

void journey(ProfileKind kind)
{
    // Migrate the final four campaign bytes from a v13 file.
    StationStorage::Record old{};
    old.kind = kind;
    old.version = 13;
    old.profile.campaign = {3, 1};
    old.profile.cargo[0] = 15;
    assert(buyShip(old.profile, 0) == ShipyardResult::Ok);
    ++old.profile.revision;
    assert(switchShip(old.profile, 0) == ShipyardResult::Ok);
    ++old.profile.revision;
    old.profile.cargo[1] = 23;
    const auto* bytes = reinterpret_cast<const unsigned char*>(&old);
    const auto sum = StationStorage::digestBytes(bytes, 3404);
    std::ofstream out("jobs.profile", std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes), 3404);
    out.write(reinterpret_cast<const char*>(&sum), sizeof(sum));
    out.close();

    Session s;
    s.open(kind);
    assert(s.jobs().tracked == -1 && s.pilot.campaign == old.profile.campaign);
    s.order(unsigned(StationAction::AcceptHunt));
    Q::Board board;
    s.order(board.press(s.jobs(), 3));
    s.order(519, Result::JobChanged);
    s.pose(Q::Signals[0], 59, 1000);
    assert(s.view().activity.hold == 59);
    ++s.ship.life;
    s.pose(Q::Signals[0]);
    assert(s.view().activity.hold == 1);
    s.pose(Q::Signals[0] + Vector{3201,0,0});
    assert(!s.view().activity.hold);
    s.pose(Q::Signals[0] + Vector{3200,0,0}, 60, 1000);
    assert(s.jobs().steps[0] == 1);
    s.open(kind);
    assert(s.jobs().steps[0] == 1 && s.jobs().tracked == 0);
    s.pose(Q::Signals[1], 239);
    s.pose(Q::Signals[1], 1, 1001);
    s.pose(Q::Signals[1], 60);
    assert(s.view().activity.hold == 60);
    s.order(513);
    s.pose(Q::Signals[1], 250);
    assert(s.jobs().tracked == -1 && s.jobs().steps[0] == 1);
    s.order(510);
    s.pose(Q::Signals[1], 239);
    assert(s.view().activity.hold == 239);
    s.open(kind);
    s.pose(Q::Signals[1], 239);
    assert(s.jobs().steps[0] == 1);
    s.pose(Q::Signals[1]);
    s.order(519, Result::OutOfService);
    s.pose(Outpost01, 1, 801);
    s.order(519, Result::OutOfService);
    s.pose(Outpost01, 1, 800);
    s.pilot.shieldDelay = 61;
    s.order(519, Result::OutOfService);
    s.pilot.shieldDelay = 60;
    s.ship.map = 1;
    s.order(519, Result::OutOfService);
    s.ship.map = 0;
    assert(!board.press(s.jobs(), 1) && !board.press(s.jobs(), 2));
    board.select(0);
    assert(!board.press(s.jobs(), 2));
    s.order(board.press(s.jobs(), 2));
    const auto paid = s.account.profile.revision;
    s.open(kind);
    s.order(519, Result::Duplicate, paid);
    s.order(516, Result::JobChanged);
    s.order(510, Result::JobChanged);
    assert(s.pilot.credits == 3000 && s.pilot.points == 2 && s.jobs().tracked == -1);

    s.order(511);
    assert(Q::instruments(s.view(), s.ship).hint.find("M2") != std::string::npos);
    s.ship.map = 1;
    for (int i = 0; i < Q::Length[1]; ++i)
    {
        const auto center = Q::Rings[i], normal = Q::ringNormal(i);
        const auto a = center - normal * 40, b = center + normal * 40;
        assert(!Q::crossing(i, a + Vector{0,0,10000}, b + Vector{0,0,10000}));
        s.pose(a);
        s.pose(b, 1, 4999);
        assert(s.view().activity.slow && s.jobs().steps[1] == i);
        ++s.ship.life;
        s.pose(a, 1, 6000);
        s.ship.map = 2;
        s.pose(b, 1, 6000);
        s.ship.map = 1;
        s.pose(b, 1, 6000);
        assert(s.jobs().steps[1] == i);
        s.pose(a, 1, 5000); // Reverse crossing at the exact minimum.
        assert(s.jobs().steps[1] == i + 1 && !s.view().activity.slow);
    }
    assert(s.jobs().destination() == 0);
    s.order(512);
    s.open(kind);
    assert(s.jobs().tracked == 2 && s.jobs().steps[1] == 5);
    assert(Q::instruments(s.view(), s.ship).hint.find("M2") != std::string::npos);
    s.ship.map = 2;
    s.pose(Q::Towers[1], 60);
    s.pose(Q::Towers[1], 100);
    assert(s.jobs().steps[2] == 1 && !s.view().activity.hold);
    s.pose(Q::Towers[2], 90);
    assert(s.jobs().steps[2] == 1 && s.view().activity.hold == 60);
    s.pose(Q::Towers[0], 59);
    assert(s.view().activity.hold == 59);
    s.ship.rescue = 1;
    s.pose(Q::Towers[0]);
    s.ship.rescue = 0;
    s.pose(Q::Towers[0], 60);
    s.pose(Q::Towers[2], 60);
    s.pose(Q::Towers[1] + Vector{0,0,3600}, 60);
    assert(s.jobs().steps[2] == 4 && s.jobs().destination() == 0);
    s.open(kind);
    s.order(517);
    assert(s.jobs().tracked == 2 && Q::epilogue(s.jobs()).empty());
    s.order(518);
    s.open(kind);
    assert(s.jobs().tracked == -1 && s.pilot.credits == 35000 && s.pilot.points == 7);
    assert(s.pilot.hunt.run && s.pilot.campaign == old.profile.campaign);
    assert(s.pilot.model == 0 && s.pilot.cargo[1] == 23 && !s.pilot.lasers);
    const auto& parked = s.account.profile.yard.parked[Waymark];
    assert(parked.lasers[0] == 1 && parked.cargo[0] == 15 && parked.generators[1] == Generators::Ion);
    assert(Q::epilogue(s.jobs()).find("M. Brell and a nurse") != std::string::npos);
    auto rollback = s.account.profile;
    rollback.jobs.endings[0] = 0;
    assert(!s.account.save(rollback));
    rollback = s.account.profile;
    assert(rollback.campaign.step == 3 && rollback.campaign.progress == 1);
    rollback.campaign.progress = 0;
    assert(!s.account.save(rollback));
    rollback.campaign = {};
    ++rollback.revision;
    assert(!s.account.save(rollback));
    auto ending = s.account.profile;
    ending.campaign = {Campaign::Count, 0, Campaign::Channel::Public};
    assert(s.account.save(ending));
    ending.campaign.channel = Campaign::Channel::Private;
    assert(!s.account.save(ending));
    assert(std::remove("jobs.profile") == 0);
}

void decisions()
{
    std::set<std::string> endings;
    for (int mask = 0; mask < 8; ++mask)
    {
        StationProfile p;
        p.jobs.steps = {2,5,4};
        for (int i : {2, 0, 1})
        {
            const auto code = StationAction(((mask >> i) & 1 ? 519 : 516) + i);
            assert(applyStation(p, {}, {}, code, p.revision + 1) == Result::Ok);
            assert(applyStation(p, {}, {}, code, p.revision + 1) == Result::JobChanged);
        }
        endings.insert(Q::epilogue(p.jobs));
        if (!mask) assert(p.credits == 38000 && p.points == 6);
        if (mask == 7) assert(p.credits == 19000 && p.points == 9);
    }
    assert(endings.size() == 8);
    StationProfile p;
    p.jobs.steps[0] = 2;
    p.credits = ProfileLimit - 5999;
    assert(applyStation(p, {}, {}, StationAction::OutcomeOne, 1) == Result::RewardFull);
    p.credits = ProfileLimit - 6000;
    p.points = 1000000;
    assert(applyStation(p, {}, {}, StationAction::OutcomeOne, 1) == Result::RewardFull);
    assert(!p.revision && !p.jobs.endings[0] && p.credits == ProfileLimit - 6000);
    --p.points;
    assert(applyStation(p, {}, {}, StationAction::OutcomeOne, 1) == Result::Ok);
    assert(p.credits == ProfileLimit && p.points == 1000000);
    p.jobs.tracked = 0;
    assert(!p.valid());
    p.jobs.tracked = -1;
    p.jobs.steps[0] = 1;
    assert(!p.valid());
    // Every sector, including Last Light (wire ID 7), offers a real first
    // gate toward each outstanding job and its eventual M1 debrief.
    for (const auto& sector : SectorRoutes::Sectors)
        for (int job = 0; job < Q::Count; ++job)
            for (const bool returning : {false, true})
            {
                Ship source{1};
                source.map = sector.id;
                Q::View view;
                view.state.tracked = std::int8_t(job);
                if (returning) view.state.steps[job] = std::uint8_t(Q::Length[job]);
                const auto goal = unsigned(view.state.destination());
                if (goal == source.map) continue;
                const auto guide = Q::instruments(view, source);
                const auto* gate = SectorRoutes::nearby(source.map, guide.position);
                assert(guide.plot && guide.marker && gate && gate == SectorRoutes::firstHop(source.map, goal));
            }
    Q::View bad{};
    bad.state.tracked = 3;
    assert(!bad.valid());
    bad.state.tracked = 2;
    bad.activity.bell = 3;
    assert(!bad.valid());
    bad.activity.bell = 1;
    bad.activity.hold = 60;
    assert(!bad.valid());
    Input command;
    command.request = 1;
    for (unsigned action = 509; action <= 522; ++action)
    {
        command.action = action;
        assert(command.valid() == (action >= 510 && action <= 521));
    }
}

// Fly a complete circuit through the real collision fields. Keep the patrols
// down so this test isolates navigation, authority, equipment and job progress.
void circuit(Field home, ProfileKind kind)
{
    SectorWorld world;
    for (auto sector : SectorRoutes::Sectors)
    {
        world.locate(0, sector.id);
        for (auto& enemy : world.fight(0).enemies) enemy.respawn = 1000000;
    }
    world.bind(0, 1);
    PilotAccount account;
    assert(account.open({}, kind));
    account.equip(world.pilot(0), true);
    OfflineWingman escort;
    Ship ships[Capacity]{{1}};
    auto& ship = ships[0];
    const auto& jobs = account.profile.jobs;
    auto tick = [&](Input command)
    {
        command.life = ship.life;
        assert(command.valid() && account.request(command, ship, world.pilot(0), 0, 600));
        Input inputs[Capacity]{command};
        if (kind == ProfileKind::Offline) escort.advance(world, ships, inputs, home);
        else world.advance(ships, inputs, home);
        account.progress(ship, world.pilot(0));
        assert(account.settle(world.pilot(0)));
        assert(ship.model == Waymark && !ship.rescue);
    };
    auto order = [&](unsigned action, unsigned batches = 1)
    {
        while (account.wait) tick({});
        Input cmd;
        cmd.request = account.handled + 1;
        cmd.transaction = account.profile.revision + 1;
        cmd.action = action;
        cmd.batches = batches;
        tick(cmd);
        assert(account.result == Result::Ok);
        auto view = observe(world.fight(0), 0);
        account.describe(view);
        assert(validOwner(view, ship) && view.jobs.valid() && !(view.jobs.state != jobs));
        assert(escort.flying() == (kind == ProfileKind::Offline));
        if (escort.flying()) assert(escort.ship.map == ship.map);
    };
    auto approach = [&](Vector point, bool station = false)
    {
        FlightAutopilot nav;
        nav.start(ship, 10001, station);
        const auto field = sectorField(ship.map, home);
        for (int i = 0; nav.enabled() && i < 12000; ++i)
            tick(nav.command(ship, field, 10001, point));
        assert(nav.status() == FlightAutopilot::Status::Arrived);
    };
    auto hop = [&](unsigned destination)
    {
        const auto guide = Q::instruments({jobs}, ship);
        assert(guide.plot && guide.marker && guide.position.squared());
        approach(guide.position);
        assert(SectorRoutes::nearby(ship.map, ship.position()) == SectorRoutes::link(ship.map, destination));
        while (ship.jumpCooldown) tick({});
        order(unsigned(StationAction::Jump), destination + 1);
        assert(ship.map == destination);
    };

    order(510);
    approach(Q::instruments({jobs}, ship).position);
    for (int i = 0; i < 60; ++i) tick({});
    assert(jobs.steps[0] == 1);
    approach(Q::Signals[1]);
    for (int i = 0; i < 240; ++i) tick({});
    assert(jobs.ready(0));
    order(511);
    hop(1);
    for (int ring = 0; ring < Q::Length[1]; ++ring)
    {
        const auto center = Q::Rings[ring];
        approach(center - Q::ringNormal(ring) * 12000.);
        const auto delta = center - ship.position();
        Input cmd;
        cmd.yaw = float(std::atan2(delta.y, delta.x) / Radians);
        cmd.pitch = float(std::atan2(delta.z, std::hypot(delta.x, delta.y)) / Radians);
        for (int i = 0; i < 30; ++i) tick(cmd);
        cmd.forward = cmd.boost = 1;
        for (int i = 0; i < 240 && jobs.steps[1] == ring; ++i) tick(cmd);
        assert(jobs.steps[1] == ring + 1);
        for (int i = 0; i < 120; ++i) tick({});
    }
    order(512);
    hop(2);
    for (int note : Q::Chord)
    {
        approach(Q::Towers[note]);
        for (int i = 0; i < 60; ++i) tick({});
    }
    assert(jobs.ready(2));
    hop(1);
    hop(0);
    approach(Q::instruments({jobs}, ship).position, true);
    const auto before = account.profile.credits;
    for (unsigned action : {516u, 517u, 518u}) order(action);
    assert(jobs.tracked == -1 && account.profile.credits == before + 38000);
    assert(!Q::epilogue(jobs).empty());
}

void route(const char* path)
{
    std::ifstream in(path);
    std::string tag;
    int count = 0;
    assert((in >> tag >> count) && count == 166);
    std::vector<Collider> shapes(count);
    for (auto& c : shapes)
        assert(in >> c.position.x >> c.position.y >> c.position.z >> c.extent.x >> c.extent.y >> c.extent.z >> c.radius);
    const Field map{shapes.data(), count};
    assert(FlightPath::clear(map, Q::Signals[0], Q::Signals[1]));
    circuit(map, ProfileKind::Offline);
    circuit(map, ProfileKind::Server);
    Ship ship{1};
    Q::View owner;
    owner.state.tracked = 0;
    const auto goal = Q::instruments(owner, ship);
    assert(goal.plot && goal.position.x == 72500. && goal.position.y == -62000.);
    FlightAutopilot nav;
    nav.start(ship, 10001);
    for (int t = 0; nav.enabled() && t < 9000; ++t)
        simulate(ship, nav.command(ship, map, 10001, goal.position), map);
    assert(nav.status() == FlightAutopilot::Status::Arrived);
    Q::Attempt attempt;
    for (unsigned t = 1; t <= 60; ++t) attempt.sample(owner.state, ship, t);
    const auto search = Q::instruments(owner, ship);
    assert(!search.marker && !search.plot && search.pulse > 0.);
    ship.x = float(Q::Signals[1].x + 8499);
    ship.y = float(Q::Signals[1].y);
    ship.z = float(Q::Signals[1].z);
    assert(std::string_view(Q::instruments(owner, ship).marker) == "Lifeboat");
    ++ship.x;
    assert(!Q::instruments(owner, ship).marker);
}
}

static void checkSignals()
{
    using S = Q::Signal;
    Q::View previous, current;
    current.state.tracked = Q::Bells;
    current.state.steps[Q::Bells] = 1;
    assert(Q::signal(previous, current) == S::Quiet);
    current.state.steps[Q::Bells] = 0;
    for (auto expected : {S::Deck, S::Keel, S::Crown, S::Deck})
    {
        previous = current;
        ++current.state.steps[Q::Bells];
        assert(Q::signal(previous, current) == expected);
        assert(Q::signal(current, current) == S::Quiet);
    }
    previous = {};
    previous.state.tracked = Q::Bells;
    previous.activity.bell = 0;
    current = previous;
    current.activity.hold = 60;
    assert(current.valid() && Q::signal(previous, current) == S::Hollow);
    assert(Q::signal(current, current) == S::Quiet);
    previous = {};
    previous.state.tracked = Q::Run;
    current = previous;
    current.activity.slow = 178;
    assert(Q::signal(previous, current) == S::TooSlow);
    previous = current;
    --current.activity.slow;
    assert(Q::signal(previous, current) == S::Quiet);
    ++current.state.steps[Q::Run];
    assert(Q::signal(previous, current) == S::Crossing);
    previous = {};
    previous.state.tracked = Q::Rescue;
    current = previous;
    ++current.state.steps[Q::Rescue];
    assert(Q::signal(previous, current) == S::RescueLock);
    assert(!Q::receiverInterval(42000.) && !Q::receiverInterval(8499.));
    assert(Q::receiverInterval(8500.) == .36 && Q::receiverInterval(41999.) == 1.5);
}

int main(int argc, char** argv)
{
    assert(argc == 2);
    checkSignals();
    route(argv[1]);
    decisions();
    journey(ProfileKind::Offline);
    journey(ProfileKind::Server);
}
