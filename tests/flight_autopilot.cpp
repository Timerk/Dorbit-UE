// Standalone C++17 tests. Pass an optional absolute path to map1.colliders.
#include "../Unreal/Source/Dorbit/FlightAutopilot.h"
#include "../Unreal/Source/Dorbit/FlightTracking.h"
#include "../Unreal/Source/Dorbit/FlightGamepadRules.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

namespace
{
using namespace DorbitFlight;
using FlightPath::clear;
using FlightPath::length;
using Status = FlightAutopilot::Status;

void require(bool passed, const char* expression, int line)
{
    if (passed) return;
    std::fprintf(stderr, "flight_autopilot.cpp:%d failed: %s\n", line, expression);
    std::exit(1);
}
#define REQUIRE(expression) require((expression), #expression, __LINE__)

constexpr Vector Destination{16000., 0., 0.}, Finish{14000., 0., 0.};
constexpr Collider Rock{{8000., 0., 0.}, {}, 1600.};
constexpr Collider Box{{8000., 0., 0.}, {1000., 1000., 1000.}, 0.};

Ship at(Vector position)
{
    Ship ship;
    ship.id = 1;
    ship.life = 7;
    ship.x = float(position.x);
    ship.y = float(position.y);
    ship.z = float(position.z);
    return ship;
}

double complete(FlightPlan& plan, Field field, Vector start, Vector finish)
{
    for (int slice = 0; slice < 10000 && !plan.done(); ++slice)
    {
        REQUIRE(plan.route().empty());
        REQUIRE(plan.advance() <= FlightPlan::WorkLimit);
    }
    REQUIRE(plan.done());
    double distance = 0.;
    for (Vector leg : plan.route())
    {
        REQUIRE(clear(field, start, leg));
        distance += length(leg - start);
        start = leg;
    }
    if (!plan.route().empty()) REQUIRE(length(start - finish) < .001);
    return distance;
}

void routes()
{
    FlightPlan plan;
    const Field rock{&Rock, 1}, box{&Box, 1};
    const Vector tangent{8000., 2120., 0.};
    REQUIRE(clear(rock, tangent, tangent));
    REQUIRE(!clear(rock, tangent * .999, tangent));
    REQUIRE(!clear(box, {0., 1520., 0.}, {14000., 1520., 0.}));
    REQUIRE(clear(box, {0., 1521., 0.}, {14000., 1521., 0.}));
    plan.begin(rock, {}, {0., 15000., 0.});
    REQUIRE(plan.done() && plan.route().size() == 1 && plan.advance() == 0);
    plan.begin(rock, {}, Finish);
    REQUIRE(!plan.done() && plan.advance(0) == 0 && plan.advance(64, 0) == 0);
    REQUIRE(plan.advance(1) == 1 && !plan.done());
    const double distance = complete(plan, rock, {}, Finish);
    REQUIRE(distance > 14000. && distance < 15000. && plan.route().size() > 1);
    plan.begin(box, {}, Finish);
    REQUIRE(complete(plan, box, {}, Finish) > 14000.);
    plan.begin(box, {}, Box.position);
    REQUIRE(plan.done() && plan.route().empty());
    plan.begin(rock, Rock.position, Finish);
    REQUIRE(plan.done() && plan.route().empty());
    plan.begin({&Rock, FlightPath::MaxShapes + 1}, {}, Finish);
    REQUIRE(plan.done() && plan.route().empty());

    // Both side walls cover the central box's corners but miss the direct segment.
    const Collider cluster[] = {Box, {{8000., 1600., 0.}, {2500., 100., 1800.}, 0.},
        {{8000., -1600., 0.}, {2500., 100., 1800.}, 0.}};
    const Field walls{cluster, 3};
    plan.begin(walls, {}, Destination);
    REQUIRE(complete(plan, walls, {}, Destination) > 16000.);

    std::vector<Collider> cage;
    for (double side : {-3000., 3000.})
    {
        cage.push_back({Finish + Vector{side, 0., 0.}, {100., 3500., 3500.}, 0.});
        cage.push_back({Finish + Vector{0., side, 0.}, {3500., 100., 3500.}, 0.});
        cage.push_back({Finish + Vector{0., 0., side}, {3500., 3500., 100.}, 0.});
    }
    const Field enclosed{cage.data(), int(cage.size())};
    REQUIRE(clear(enclosed, Finish, Finish));
    plan.begin(enclosed, {}, Finish);
    REQUIRE(complete(plan, enclosed, {}, Finish) == 0.);
    plan.begin(walls, {}, Destination);
    plan.advance(1);
    plan.cancel();
    REQUIRE(plan.done() && plan.route().empty() && !plan.advance());
}

bool neutral(Input input)
{
    return !input.forward && !input.right && !input.up && !input.boost && !input.cruise && !input.evade;
}

void lifecycle()
{
    FlightAutopilot assist;
    Ship ship = at({});
    assist.start(ship, -1);
    REQUIRE(!assist.enabled());
    std::vector<Collider> rocks(80, Collider{{0., 0., 30000.}, {}, 100.});
    rocks.front() = Rock;
    const Field field{rocks.data(), int(rocks.size())};
    assist.start(ship, 1);
    REQUIRE(neutral(assist.command(ship, field, 1, Destination)) && assist.status() == Status::Planning);
    REQUIRE(neutral(assist.command(ship, field, 1, {16000., 3000., 0.})));
    REQUIRE(assist.goal().y > 2000. && assist.status() == Status::Planning);
    assist.cancel();
    REQUIRE(!assist.enabled() && neutral(assist.command(ship, field, 1, Destination)));
    assist.start(ship, 1);
    REQUIRE(assist.command(ship, {}, 1, Destination).forward == 1);
    assist.command(ship, {}, 1, {16000., 100., 0.});
    REQUIRE(assist.goal().y > 80.);
    REQUIRE(neutral(assist.command(ship, field, 1, Destination)) && assist.status() == Status::Planning);
    REQUIRE(neutral(assist.command(ship, field, 2, Destination)) && assist.status() == Status::TargetLost);

    // A correction while planning invalidates the first leg before any thrust.
    assist.start(ship, 1);
    REQUIRE(neutral(assist.command(ship, field, 1, Destination)));
    ship.x = 8000.f;
    for (int i = 0; i < 100 && assist.enabled(); ++i)
        REQUIRE(neutral(assist.command(ship, field, 1, Destination)));
    REQUIRE(assist.status() == Status::Blocked);
    ship = at({});
    assist.start(ship, 1);
    ship.docked = 1;
    REQUIRE(neutral(assist.command(ship, {}, 1, Destination)) && !assist.enabled());
    ship.docked = 0;
    assist.start(ship, 1);
    ++ship.life;
    REQUIRE(neutral(assist.command(ship, {}, 1, Destination)) && !assist.enabled());
    ship.rescue = 1;
    assist.start(ship, 1);
    REQUIRE(!assist.enabled());
    ship = at({});
    assist.start(ship, 1);
    for (unsigned map = 0; map <= 7; ++map)
    {
        Ship pilot = at({});
        pilot.map = map;
        FlightAutopilot route;
        route.start(pilot, 1);
        const bool allowed = !GalaxyGates::find(map);
        Input manual = route.command(pilot, {}, 1, {100000., 0., 0.});
        REQUIRE(manual.forward && bool(manual.cruise) == allowed);
        manual.cruise = 1;
        Input pad = manual;
        Gamepad::steer(pad, pilot, {.5, 0., 0.});
        REQUIRE(bool(pad.cruise) == allowed);
        for (int tick = 0; tick < 120; ++tick) simulate(pilot, manual, {});
        REQUIRE(bool(pilot.cruising) == allowed && pilot.vx > 0.);
        if (!allowed)
        {
            REQUIRE(pilot.vx <= pilot.speed);
            manual.boost = 1;
            simulate(pilot, manual, {});
            REQUIRE(pilot.boost && pilot.vx > pilot.speed);
            pilot.map = 0;
            manual.boost = 0;
            simulate(pilot, manual, {});
            REQUIRE(pilot.cruising);
        }
    }
    const Vector farGoal{300000., 0., 0.};
    REQUIRE(assist.command(ship, {}, 1, farGoal).cruise);
    REQUIRE(!assist.command(ship, {}, 1, farGoal, true).cruise);
    ship.locked = 1;
    REQUIRE(!assist.command(ship, {}, 1, farGoal).cruise);
    ship.vx = 4000.f;
    REQUIRE(neutral(assist.command(ship, {}, 1, {1500., 0., 0.})) && assist.enabled());

    ship = at(MapOneOrigin + Vector{0., 0., MapOneRadius + 10000.});
    assist.start(ship, 0, true);
    assist.command(ship, {}, 0, Outpost01);
    REQUIRE(length(assist.goal() - MapOneOrigin) < MapOneRadius && assist.goal().z > 300000.);
    ship.z = float(MapOneRadius - 500.);
    assist.command(ship, {}, 0, Outpost01);
    REQUIRE(std::abs(length(assist.goal() - Outpost01) - FlightPath::StationRange) < .01);
}

struct Trip
{
    double traveled = 0.;
    bool cruise = false, detour = false;
};

Trip fly(Field field, Vector start, Vector target, bool station = false, int ticks = 3200, std::uint32_t speed = 4100)
{
    FlightAutopilot assist;
    Ship ship = at(start);
    ship.speed = speed;
    Trip result;
    assist.start(ship, 1, station);
    for (int tick = 0; tick < ticks && assist.enabled(); ++tick)
    {
        const auto before = ship.position();
        const Input input = assist.command(ship, field, 1, target);
        REQUIRE(input.valid() && input.life == ship.life && !input.boost && !input.evade && !input.fire);
        REQUIRE(std::abs(std::remainder(input.yaw - ship.yaw, 360.)) < 1.72);
        REQUIRE(std::abs(input.pitch - ship.pitch) < 1.72);
        if (assist.status() == Status::Planning) REQUIRE(neutral(input));
        if (assist.status() == Status::Detour) result.detour = true;
        // A collision response must never be needed to guide the ship.
        Ship freeFlight = ship;
        simulate(freeFlight, input, {});
        simulate(ship, input, field);
        REQUIRE((freeFlight.position() - ship.position()).squared() == 0.);
        REQUIRE((freeFlight.velocity() - ship.velocity()).squared() == 0.);
        result.traveled += length(ship.position() - before);
        if (ship.cruising) result.cruise = true;
    }
    if (assist.status() != Status::Arrived)
        std::fprintf(stderr, "target (%g %g %g), ship (%g %g %g), status %d\n",
            target.x, target.y, target.z, ship.x, ship.y, ship.z, int(assist.status()));
    REQUIRE(!assist.enabled() && assist.status() == Status::Arrived);
    REQUIRE(length(ship.velocity()) < 100. && !ship.cruising && !ship.braking && ship.energy == 100.f);
    REQUIRE(length(ship.position() - target) <= (station ? 5101. : 2101.));
    return result;
}

void tracking()
{
    using namespace Navigation;
    REQUIRE(length(bearing({100., 0., 50.}, 0.) - Vector{0., -100., 50.}) < .001);
    REQUIRE(length(bearing({0., 100., 0.}, 90.) - Vector{0., -100., 0.}) < .001);
    REQUIRE(length(bearing({-100., 0., 0.}, 90.) - Vector{100., 0., 0.}) < .001);
    REQUIRE(project({0., 0., 100.}, 0., 45.).y < -70.);

    Ship inclined = at({});
    inclined.yaw = 118.f;
    inclined.pitch = 63.f;
    REQUIRE(length(bearing(rotate(inclined, {100., -50., 30.}), inclined.yaw, inclined.pitch)
        - Vector{-50., -100., 30.}) < .001);

    Ship self = at({});
    Snapshot frame;
    auto& enemy = frame.encounter.contacts[0];
    enemy.id = 1;
    enemy.life = 24;
    enemy.position.x = 16000.f;
    auto& ally = frame.ships[1];
    frame.ships[0] = self;
    ally = at({5000., 0., 0.});
    ally.id = 3;
    Vector fix{};
    const auto find = [&](Key wanted)
    {
        bool seen = false;
        contacts(self, frame.encounter, &frame, nullptr, [&](Key key, Vector point)
        {
            if (key == wanted)
            {
                REQUIRE(!seen);
                fix = point;
                seen = true;
            }
        });
        return seen;
    };
    const Key pilot{Kind::Pilot, 0, ally.id, ally.life}, lock{Kind::Hostile, 0, 1, 24};
    REQUIRE(!find({Kind::Pilot, 0, self.id, self.life}) && find(pilot) && fix.x == 5000.);
    ally.docked = 1;
    REQUIRE(!find(pilot));
    ally.docked = 0;
    ally.rescue = 1;
    REQUIRE(!find(pilot));
    ally.rescue = 0;
    ally.map = 1;
    REQUIRE(!find(pilot));
    ally.map = 0;
    ++ally.life;
    REQUIRE(!find(pilot));
    ally = {};
    REQUIRE(!find(pilot));

    // The target moves by several replanning thresholds during a rock detour.
    FlightAutopilot assist;
    assist.start(self, 1, false, ShipRange);
    const Field field{&Rock, 1};
    bool detour = false;
    for (int tick = 0; tick < 1200 && assist.enabled(); ++tick)
    {
        if (tick < 720) enemy.position.y += 14.f;
        if (tick == 719) REQUIRE(length(fix - self.position()) < 3000.);
        REQUIRE(find(lock) && fix.y == enemy.position.y);
        const auto input = assist.command(self, field, 1, fix);
        REQUIRE(input.valid() && !input.fire && !input.boost && !input.evade);
        if (assist.status() == Status::Detour) detour = true;
        Ship freeFlight = self;
        simulate(freeFlight, input, {});
        simulate(self, input, field);
        REQUIRE((freeFlight.position() - self.position()).squared() == 0.);
    }
    REQUIRE(detour && assist.status() == Status::Arrived);
    REQUIRE(length(fix - self.position()) <= 2101. && length(self.position() - Destination) > 2101.);
    REQUIRE(length(fix - self.position()) >= ShipRange - 101. && length(self.velocity()) < 100.);
    enemy.returning = 1;
    REQUIRE(!find(lock));
    enemy.returning = 0;
    self.map = 1;
    REQUIRE(!find(lock));
    self.map = 0;
    enemy.respawn = 50;
    enemy.loot = 1;
    enemy.drop.z = 100.f;
    const Key cargo{Kind::Salvage, 0, 1, 24};
    REQUIRE(!find(lock) && find(cargo) && fix.z == 100.);
    const auto* salvage = &Campaign::Steps[6];
    REQUIRE(salvage->type == Campaign::Type::Collect);
    REQUIRE(objectiveKind(false, salvage) == cargo.kind);
    REQUIRE(objectiveKind(true, salvage) == Kind::Job);
    REQUIRE(objectiveKind(false, &Campaign::Steps[3]) == Kind::Hostile);
    REQUIRE(objectiveKind(false, nullptr) == Kind::Story);
    enemy.loot = 0;
    REQUIRE(!find({objectiveKind(false, salvage), 0, 1, 24}));
    enemy.respawn = 0;
    ++enemy.life;
    REQUIRE(!find(cargo) && !find(lock));
    REQUIRE(find({Kind::Hostile, 0, 1, 25}));
}

void radiation()
{
    using Navigation::boundary;
    for (const auto map : {0u, GalaxyGates::Vashar, GalaxyGates::Korrath, GalaxyGates::Sylith})
    {
        const double radius = map ? GalaxyGates::ArenaRadius : MapOneRadius;
        Ship ship = at(MapOneOrigin);
        ship.map = map;
        REQUIRE(!boundary(ship, 0).warning());
        ship.y = float(radius - 12001.);
        REQUIRE(!boundary(ship, 0).warning());
        for (double inside : {12000., 100., 0.})
        {
            ship.y = float(radius - inside);
            const auto warning = boundary(ship, 0);
            REQUIRE(warning.warning() && !warning.outside() && warning.remaining == inside);
        }
        ship.y = float(radius + 250.);
        const auto danger = boundary(ship, 180);
        REQUIRE(danger.warning() && danger.outside() && danger.remaining == -250.);
        REQUIRE(boundary(ship, 0).percentPerSecond() == 1.);
        REQUIRE(danger.seconds == 3. && danger.percentPerSecond() == 2.5);
        REQUIRE(length(danger.safe - MapOneOrigin) == radius - 5000.);
        REQUIRE(danger.safe.y == radius - 5000.);
        REQUIRE(Navigation::bearing(danger.safe - ship.position(), 0.).x < 0.);
        FlightAutopilot assist;
        assist.start(ship, 42, false, Navigation::ShipRange);
        assist.command(ship, {}, 42, Destination);
        REQUIRE(assist.enabled() && std::abs(assist.goal().y - radius + 10000.) < .001);
        ship.y = float(radius - 1.);
        const auto back = boundary(ship, 180); // latest exposure snapshot may lag re-entry
        REQUIRE(!back.outside() && !back.percentPerSecond() && !back.seconds);
        assist.command(ship, {}, 42, Destination);
        REQUIRE(assist.enabled() && std::abs(length(assist.goal() - Destination) - Navigation::ShipRange) < .001);
    }
}

void movement()
{
    const Trip direct = fly({}, {}, {20000., 0., 0.});
    REQUIRE(!direct.cruise && !direct.detour && std::abs(direct.traveled - 18000.) < 110.);
    const Trip longTrip = fly({}, {}, {300000., 0., 0.}, false, 1100);
    REQUIRE(longTrip.cruise && std::abs(longTrip.traveled - 298000.) < 110.);
    for (double z : {-10000., 10000.}) fly({}, {}, {0., 0., z});
    REQUIRE(fly({&Rock, 1}, {}, Destination).detour);
    REQUIRE(fly({&Box, 1}, {}, Destination).detour);
    const Collider tower{{5000., 0., 0.}, {}, 600.};
    const Field field{&tower, 1};
    const Vector start{20000., 0., 0.};
    const Vector approach = FlightPath::stationApproach(field, start, {});
    REQUIRE(clear(field, start, approach) && std::abs(length(approach) - 5000.) < .01);
    fly(field, start, {}, true);
}

void mapOne(const char* path)
{
    std::ifstream file(path);
    std::string version;
    int count = 0;
    REQUIRE((file >> version >> count) && version == "MapOne1" && count > 0 && count <= FlightPath::MaxShapes);
    std::vector<Collider> shapes(static_cast<std::size_t>(count));
    for (auto& s : shapes)
    {
        file >> s.position.x >> s.position.y >> s.position.z >> s.extent.x >> s.extent.y >> s.extent.z >> s.radius;
        REQUIRE(bool(file));
    }
    const Field field{shapes.data(), count};
    // The nine N markers in FlightPilot, in local centimetres from launch.
    fly(field, {}, Outpost01, true);
    REQUIRE(fly(field, {}, OuterPatrolGate).detour);
    const Vector aegis{189500., 180000., 35000.};
    REQUIRE(fly(field, {}, aegis).detour);
    const Vector markers[] = {{78700., 19600., 1800.}, {-39500., -22000., 3000.},
        {135500., -128000., 34000.}, {-17500., -273000., 54000.},
        {-226500., -137000., -69000.}, {-200500., 151000., 88000.}};
    for (Vector marker : markers) fly(field, {}, marker);
    for (auto speed : {3300u, 4300u, 9300u})
    {
        fly(field, {}, OuterPatrolGate, false, 4800, speed);
        fly(field, {}, aegis, false, 4800, speed);
        for (Vector marker : markers) fly(field, {}, marker, false, 4800, speed);
        fly(field, {55000., 0., 0.}, Outpost01, true, 4800, speed);
    }

    const Vector approaches[] = {{0., 0., 27000.}, {0., 0., -14000.}, {55000., 0., 0.}, {-30000., 0., -9500.}};
    for (Vector offset : approaches)
    {
        const Vector start = Outpost01 + offset;
        const Vector goal = FlightPath::stationApproach(field, start, Outpost01);
        REQUIRE(std::abs(length(goal - Outpost01) - 5000.) < .01);
        if (offset.x > 0.) REQUIRE(clear(field, start, goal));
        fly(field, start, Outpost01, true);
    }
}
}

int main(int argc, char** argv)
{
    REQUIRE(argc <= 2);
    routes();
    lifecycle();
    tracking();
    radiation();
    movement();
    if (argc == 2) mapOne(argv[1]);
    std::puts("flight autopilot passed");
}
