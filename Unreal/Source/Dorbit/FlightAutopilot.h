#pragma once

// Local assistance only. The guest, prediction and server still run simulate().
#include "GalaxyGates.h"
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <limits>
#include <vector>

namespace DorbitFlight
{
namespace FlightPath
{
constexpr double Clearance = 520.; // 220 cm hull plus steering and correction margin.
constexpr int RingSteps = 16;
constexpr int MaxShapes = 256; // Bounds both a visibility test and the sampled graph.
constexpr double Infinity = std::numeric_limits<double>::infinity();

inline double length(Vector v) { return std::sqrt(v.squared()); }
inline Vector unit(Vector v) { return v.squared() > 1.e-12 ? v * (1. / length(v)) : Vector{}; }
inline Vector cross(Vector a, Vector b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

inline Vector perpendicular(Vector axis)
{
    return unit(cross(axis, std::abs(axis.z) < .9 ? Vector{0., 0., 1.} : Vector{0., 1., 0.}));
}

inline bool blocks(const Collider& shape, Vector start, Vector finish)
{
    const Vector p = start - shape.position, d = finish - start;
    const double r = shape.radius + Clearance;
    const Vector q = finish - shape.position;
    const Vector e = shape.extent + Vector{r, r, r};
    auto outside = [](double a, double b, double extent)
    {
        return (a < -extent && b < -extent) || (a > extent && b > extent);
    };
    if (outside(p.x, q.x, e.x) || outside(p.y, q.y, e.y) || outside(p.z, q.z, e.z)) return false;
    if (shape.extent.squared() == 0.)
    {
        const double t = d.squared() == 0. ? 0. : std::fmax(0., std::fmin(1., -p.dot(d) / d.squared()));
        return (p + d * t).squared() < r * r;
    }

    double nearT = 0., farT = 1.;
    auto slab = [&](double offset, double delta, double extent)
    {
        if (delta == 0.) return std::abs(offset) <= extent;
        const double a = (-extent - offset) / delta, b = (extent - offset) / delta;
        nearT = std::fmax(nearT, std::fmin(a, b));
        farT = std::fmin(farT, std::fmax(a, b));
        return nearT <= farT;
    };
    return slab(p.x, d.x, e.x) && slab(p.y, d.y, e.y) && slab(p.z, d.z, e.z);
}

inline bool clear(Field field, Vector start, Vector finish)
{
    if (field.count < 0 || field.count > MaxShapes || (field.count && !field.shapes) ||
        !std::isfinite(start.squared()) || !std::isfinite(finish.squared())) return false;
    for (int i = 0; i < field.count; ++i)
        if (blocks(field.shapes[i], start, finish)) return false;
    return true;
}

// Prefer a straight approach to the 50 m service sphere. If the towers block
// every direct return, keep the nearest free endpoint for the graph search.
constexpr double StationRange = 5000.;
inline Vector stationApproach(Field field, Vector start, Vector center)
{
    const Vector radial = unit(start - center), side = perpendicular(radial), up = cross(side, radial);
    Vector best = center + radial * StationRange;
    if (clear(field, start, best)) return best;
    double nearest = clear(field, best, best) ? (start - best).squared() : Infinity;
    for (double tilt : {.25, .65, 1.5})
    {
        for (Vector tangent : {up, up * -1., side, side * -1.})
        {
            const Vector point = center + unit(radial + tangent * tilt) * StationRange;
            if (clear(field, start, point)) return point;
            const double distance = (point - start).squared();
            if (distance < nearest && clear(field, point, point))
            {
                nearest = distance;
                best = point;
            }
        }
    }
    return best;
}
}

// A* on visible box corners and sphere rings. Field borrows immutable storage
// until completion or cancellation. No quadratic edge table is allocated.
class FlightPlan
{
public:
    static constexpr int WorkLimit = 64, BudgetUsec = 1500;

    void begin(Field field, Vector start, Vector finish)
    {
        cancel();
        if (!FlightPath::clear(field, start, start) || !FlightPath::clear(field, finish, finish)) return;
        if (FlightPath::clear(field, start, finish))
        {
            path.push_back(finish);
            return;
        }
        obstacles = field;
        nodes.push_back({start});
        nodes.push_back({finish});
        included.assign(std::size_t(field.count), false);
        phase = Phase::Blockers;
        obstacle = 0;
        originalSize = 0;
        bound = FlightPath::Infinity;
    }

    void cancel()
    {
        phase = Phase::Done;
        obstacles = {};
        nodes.clear();
        included.clear();
        path.clear();
    }

    bool done() const { return phase == Phase::Done; }
    const std::vector<Vector>& route() const { return path; }

    // One unit selects one shape, picks one open node or checks one edge.
    // As in Godot, the last unit may finish just after the deadline.
    int advance(int work = WorkLimit, int usec = BudgetUsec)
    {
        using Clock = std::chrono::steady_clock;
        const auto deadline = Clock::now() + std::chrono::microseconds((std::min)(usec, BudgetUsec));
        int used = 0;
        while (!done() && used < work && used < WorkLimit && Clock::now() < deadline)
        {
            step();
            ++used;
        }
        return used;
    }

private:
    struct Node
    {
        Vector point;
        double cost = FlightPath::Infinity, estimate = FlightPath::Infinity;
        std::size_t previous = 0;
        bool closed = false;
    };
    enum class Phase { Done, Blockers, Expand, Pick, Edge };
    Phase phase = Phase::Done;
    Field obstacles{};
    std::vector<Node> nodes;
    std::vector<bool> included;
    std::vector<Vector> path;
    std::size_t current = 0, neighbor = 0, originalSize = 0;
    int obstacle = 0;
    double bound = FlightPath::Infinity;

    void select(int index)
    {
        using namespace FlightPath;
        if (included[index]) return;
        const auto& shape = obstacles.shapes[index];
        const Vector start = nodes[0].point, finish = nodes[1].point;
        if (phase == Phase::Blockers && !blocks(shape, start, finish)) return;
        included[index] = true;
        auto add = [&](Vector point)
        {
            // Triangle inequality excludes samples that cannot improve the first route.
            if (length(point - start) + length(point - finish) <= bound) nodes.push_back({point});
        };
        const double margin = shape.radius + Clearance + 50.;
        if (shape.extent.squared() != 0.)
        {
            const Vector e = shape.extent + Vector{margin, margin, margin};
            for (double x : {-e.x, e.x})
                for (double y : {-e.y, e.y})
                    for (double z : {-e.z, e.z}) add(shape.position + Vector{x, y, z});
            return;
        }
        const Vector axis = unit(start - shape.position);
        Vector normal = unit(cross(axis, finish - shape.position));
        if (normal.squared() < .01) normal = perpendicular(axis);
        const Vector side = unit(cross(normal, axis));
        const double radius = margin / std::cos(180. * Radians / RingSteps);
        for (int i = 0; i < RingSteps; ++i)
        {
            const double angle = i * 360. * Radians / RingSteps;
            add(shape.position + (axis * std::cos(angle) + side * std::sin(angle)) * radius);
        }
    }

    void step()
    {
        using namespace FlightPath;
        if (phase == Phase::Blockers || phase == Phase::Expand)
        {
            if (obstacle < obstacles.count)
            {
                select(obstacle++);
                return;
            }
            if (phase == Phase::Expand && nodes.size() == originalSize)
            {
                finishSearch();
                return;
            }
            for (auto& node : nodes) node = Node{node.point};
            nodes[0].estimate = nodes[0].cost = 0.;
            phase = Phase::Pick;
            return;
        }
        if (phase == Phase::Pick)
        {
            double best = Infinity;
            for (std::size_t i = 0; i < nodes.size(); ++i)
            {
                if (!nodes[i].closed && nodes[i].estimate < best)
                {
                    best = nodes[i].estimate;
                    current = i;
                }
            }
            if (best == Infinity || current == 1)
            {
                if (originalSize)
                {
                    finishSearch();
                    return;
                }
                // If direct blockers did not connect, include the entire field.
                bound = best + .1;
                originalSize = nodes.size();
                obstacle = 0;
                phase = Phase::Expand;
                return;
            }
            nodes[current].closed = true;
            neighbor = 1;
            phase = Phase::Edge;
            return;
        }

        const Node& from = nodes[current];
        Node& to = nodes[neighbor++];
        if (neighbor == nodes.size()) phase = Phase::Pick;
        if (to.closed) return;
        const double cost = from.cost + length(from.point - to.point);
        const double estimate = cost + length(to.point - nodes[1].point);
        if (cost >= to.cost || estimate > bound || !clear(obstacles, from.point, to.point)) return;
        to.previous = current;
        to.cost = cost;
        to.estimate = estimate;
    }

    void finishSearch()
    {
        if (nodes[1].cost < FlightPath::Infinity)
        {
            for (std::size_t i = 1; i; i = nodes[i].previous) path.push_back(nodes[i].point);
            std::reverse(path.begin(), path.end());
        }
        phase = Phase::Done;
    }
};

class FlightAutopilot
{
public:
    enum class Status { Off, Planning, Flying, Detour, Arrived, Blocked, TargetLost };

    void start(const Ship& ship, int waypoint, bool station = false, double approachRange = 2000., bool intercept = false)
    {
        cancel();
        if (waypoint < 0 || ship.rescue || ship.docked) return;
        selected = waypoint;
        returning = station;
        moving = intercept;
        arrival = std::fmax(0., approachRange);
        life = ship.life;
        pilot = ship.id;
        state = Status::Planning;
    }

    void cancel()
    {
        selected = -1;
        state = Status::Off;
        plan.cancel();
        legs.clear();
        field = {};
        endpoint = {};
        reentry = false;
    }

    bool enabled() const { return selected >= 0; }
    Status status() const { return state; }
    Vector goal() const { return endpoint; }

    // Call once per fixed movement tick, before adding command metadata. The
    // caller cancels on manual input, pause, disconnect or an in-place map edit.
    Input command(const Ship& ship, Field map, int waypoint, Vector target, bool autoFire = false)
    {
        using namespace FlightPath;
        Input input;
        input.life = ship.life;
        input.yaw = ship.yaw;
        input.pitch = ship.pitch;
        if (!enabled()) return input;
        if (ship.rescue || ship.docked || ship.life != life || ship.id != pilot)
        {
            cancel();
            return input;
        }
        if (waypoint != selected || !std::isfinite(target.squared()))
        {
            stop(Status::TargetLost);
            return input;
        }

        const Vector here = ship.position(), radial = here - MapOneOrigin;
        const double boundary = GalaxyGates::find(ship.map) ? GalaxyGates::ArenaRadius : MapOneRadius;
        const bool outside = radial.squared() > boundary * boundary;
        if (outside) target = MapOneOrigin + unit(radial) * (boundary - 10000.);
        // A drifting field moves faster than the stationary arrival threshold.
        // Steer for its centre and hand control back inside the field.
        if (moving && !outside && length(target - here) <= arrival)
        {
            stop(Status::Arrived);
            return input;
        }
        const double range = outside || moving ? 0. : (returning ? StationRange : arrival);
        if (length(target - here) <= range + 100.)
        {
            if (ship.velocity().squared() < 100. * 100.) stop(Status::Arrived);
            else
            {
                // A fast approach can drift out of range again while braking.
                plan.cancel();
                legs.clear();
                state = Status::Flying;
            }
            return input;
        }

        const bool fresh = outside != reentry || map.shapes != field.shapes || map.count != field.count ||
            (legs.empty() && plan.done());
        field = map;
        reentry = outside;
        Vector approach = target + unit(here - target) * range;
        if (returning && !outside)
            approach = fresh ? stationApproach(field, here, target) : endpoint;
        if (fresh || (approach - endpoint).squared() > 800. * 800.)
            replan(here, approach);

        if (legs.empty())
        {
            plan.advance();
            if (!plan.done()) return input;
            if (plan.route().empty())
            {
                stop(Status::Blocked);
                return input;
            }
            legs = plan.route();
            plan.cancel();
        }

        // Follow small target movements without invalidating the rest of the graph.
        const Vector last = legs.size() == 1 ? here : legs[legs.size() - 2];
        if ((approach - endpoint).squared() > 0. && clear(field, last, approach))
            legs.back() = endpoint = approach;
        const bool stopped = ship.velocity().squared() < 1.;
        if (legs.size() > 1 && stopped)
        {
            if (clear(field, here, endpoint)) legs = {endpoint};
            else if (length(legs.front() - here) < 30.) legs.erase(legs.begin());
        }
        // Momentum during planning or a correction can invalidate the next leg.
        if (!clear(field, here, legs.front()) || (legs.size() == 1 && length(legs.front() - here) < 30.))
        {
            replan(here, approach);
            return input;
        }
        state = legs.size() > 1 ? Status::Detour : Status::Flying;
        steer(input, ship, legs.front() - here, autoFire, moving && !outside && legs.size() == 1);
        return input;
    }

private:
    int selected = -1;
    double arrival = 2000.;
    bool returning = false, reentry = false, moving = false;
    std::uint32_t pilot = 0, life = 0;
    Status state = Status::Off;
    Field field{};
    FlightPlan plan;
    std::vector<Vector> legs;
    Vector endpoint{};

    void stop(Status reason)
    {
        cancel();
        state = reason;
    }

    void replan(Vector here, Vector approach)
    {
        state = Status::Planning;
        legs.clear();
        endpoint = approach;
        plan.begin(field, here, endpoint);
    }

    static void steer(Input& input, const Ship& ship, Vector offset, bool autoFire, bool intercept)
    {
        using namespace FlightPath;
        const double distance = length(offset);
        if (distance < 30. || ship.burst) return;
        const Vector direction = unit(offset), velocity = ship.velocity();
        const double along = velocity.dot(direction);
        const Vector lateral = velocity - direction * along;
        // Binary axes cannot express arbitrary local thrust. Turn before thrusting
        // and combine forward with climb/descent beyond the camera pitch limit.
        const double horizontal = std::hypot(direction.x, direction.y);
        const double yaw = horizontal < 1.e-8 ? ship.yaw : std::atan2(direction.y, direction.x) / Radians;
        double pitch = std::atan2(direction.z, horizontal) / Radians;
        const int climb = pitch > PitchLimit ? 1 : (pitch < -PitchLimit ? -1 : 0);
        pitch -= climb * 45.;
        constexpr double turn = 1.8 * TickSeconds / Radians;
        const double dy = std::remainder(yaw - ship.yaw, 360.), dp = pitch - ship.pitch;
        input.yaw = float(std::remainder(ship.yaw + clamp(dy, turn), 360.));
        input.pitch = float(clamp(ship.pitch + clamp(dp, turn), PitchLimit));
        // A rotating site continuously changes bearing. Let the pilot turn
        // under thrust on the clear final leg instead of braking every tick.
        const double sideLimit = intercept ? ship.speed : 100.;
        if (std::abs(dy) > turn || std::abs(dp) > turn || along < -1. || lateral.squared() > sideLimit * sideLimit) return;

        // Reserve drive braking, 250 ms of delayed input and an ordinary approach
        // at every corner. The extra start distance avoids repeated short bursts.
        const double normal = ship.speed, top = normal + 24000., braking = 6000. * ship.thrustMultiplier();
        const double cutoff = top * top / 60000. + top * .25 + normal * normal / (2. * braking) + 2000.;
        input.cruise = allowsCruise(ship.map) && !autoFire && !ship.locked && distance > cutoff + (ship.cruising ? 0. : 15000.);
        const double speed = std::fmin(normal, std::fmin(std::sqrt(2. * braking * distance) * .65, distance * 2.));
        if (input.cruise || speed == normal || along < speed)
        {
            input.forward = 1;
            input.up = std::int8_t(climb);
        }
    }
};
}
