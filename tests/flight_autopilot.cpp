// Standalone C++17 tests. Pass an optional absolute path to map1.colliders.
#include "../Unreal/Source/Dorbit/FlightAutopilot.h"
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
    movement();
    if (argc == 2) mapOne(argv[1]);
    std::puts("flight autopilot passed");
}
