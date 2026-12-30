#pragma once

// Engine-independent Waymark motion. Positions and speeds use Unreal centimetres.
#include "Engineering.h"
#include "TradeWire.h"
#include "CollectorRobots.h"
#include <cmath>
#include <cstdint>

namespace DorbitFlight
{
struct Vector
{
    double x, y, z;
    Vector operator+(Vector b) const { return {x + b.x, y + b.y, z + b.z}; }
    Vector operator-(Vector b) const { return {x - b.x, y - b.y, z - b.z}; }
    Vector operator*(double k) const { return {x * k, y * k, z * k}; }
    double dot(Vector b) const { return x * b.x + y * b.y + z * b.z; }
    double squared() const { return dot(*this); }
    Vector limited(double limit) const
    {
        return squared() > limit * limit ? *this * (limit / std::sqrt(squared())) : *this;
    }
};

// Map One local coordinates are centimetres from the starter berth.
constexpr Vector Outpost01{4500., -3800., -800.}, OuterPatrolGate{94500., 0., 12000.};
constexpr Vector MapOneOrigin{4500., 0., 0.};
constexpr double MapOneRadius = 400000.;
constexpr double OutpostRadius = 12000., GateRadius = 7500.;

inline bool protectedOnMapOne(Vector point)
{
    return (point - Outpost01).squared() <= OutpostRadius * OutpostRadius ||
        (point - OuterPatrolGate).squared() <= GateRadius * GateRadius;
}

// Map IDs are shared with the authority. Last Light follows the three arenas.
namespace GalaxyGates
{
constexpr std::uint32_t Vashar = 4, Korrath = 5, Sylith = 6;
}

constexpr bool allowsCruise(std::uint32_t map)
{
    return map < GalaxyGates::Vashar || map > GalaxyGates::Sylith;
}

constexpr int Capacity = 10;
constexpr std::uint32_t ContactCount = 5, MaxContacts = 20;
constexpr double TickSeconds = 1. / 60.;
constexpr double Radians = 3.141592653589793 / 180.;
constexpr float PitchLimit = float(1.48 / Radians);
constexpr float TurnLimit = 48.f; // 720 degrees/s plus 50 ms banked allowance.

// Fixed records for the two little-endian x86-64 targets. TCP may split any record.
constexpr std::uint32_t Version = 0x21425244;
constexpr std::uint32_t Dock = 5, Launch = 6, Repair = 7;
enum class StationAction : std::uint32_t
{
    SellAll = 1, BuyTern, FitTern, BuyPulse, AcceptHunt = 8, AbandonHunt,
    BuyPulseII, BuyPulseIII, BuyKiteI, BuyKiteII, BuyKiteIII, BuyKiteIV,
    BuyRookS, BuyRookH, BuyRackI, BuyRackII, FitRackI, FitRackII,
    // Each factory command has one contiguous range of twelve module IDs.
    Build = 22, Instant = 34, Rush = 46, CancelBuild = 58, Enable = 70, Disable = 82, LastModule = 93,
    Learn = 94, ResetSkills = 105,
    BuyMenderI, BuyMenderII, BuyWatchdog, FitMenderI, FitMenderII, FitWatchdog,
    StoreMender, StoreWatchdog, EnableWatchdog, DisableWatchdog,
    BuyGenerator = 116, FitGenerator = 130, StoreGenerator = 214, LastGenerator = 219,
    BuyLaser = 220, FitLaser = 225, StoreLaser = 245, LastLaser = 248, StoreRack, Dispatch, Express, FinishShipment,
    BuyCreditRobot = 253, BuyAdvancedRobot = 256, LastRobot = 258,
    SellAmount, SellResource, Refine,
    // Four groups in BoostGroup order for each command.
    ApplyBoost = 262, ReplaceBoost = 266, LastBoost = 269,
    Jump = 270,
    // Keep the original fitting IDs for slots
    // 1-4 (lasers) and 1-6 (generators), then continue in slot-major order.
    BuyShip = 271, SwitchShip = 283,
    FitMoreLasers = 295, StoreMoreLasers = 350,
    FitMoreGenerators = 361, StoreMoreGenerators = 487, LastShipyard = 495,
    DeliverStory = 500, SkipFoothold, SkipGroundwork,
    // Three consecutive job IDs for each Roll Call command.
    TrackJob = 510, PauseJob = 513, OutcomeOne = 516, OutcomeTwo = 519, LastJob = 521,
    // Vashar, Korrath and Sylith, in catalogue order.
    GateSignal = 530, GateAssemble = 533, LastGate = 535,
    // Catalog order from hunting_contracts.gd. Abandon names the accepted run in batches.
    AcceptOffer = 540, AbandonOffer = 552, LastOffer = 563,
    Engineer = 570, FitCopy, ReturnToStation,
    // Four consecutive models in Utilities::Catalog order, then explicit
    // settings. Replays can never invert a switch or cycle the Pulse tier.
    BuyUtility = 580, FitUtility = 584, StoreUtility = 588,
    DisableAmmo = 592, EnableAmmo, DisableBoost, EnableBoost, SelectPulseI, SelectPulseII, SelectPulseIII,
    FitController = 610 // Plus an exact Utilities::Controllers index.
};

constexpr bool acceptHunt(StationAction action)
{
    return action == StationAction::AcceptHunt ||
        (action >= StationAction::AcceptOffer && action < StationAction::AbandonOffer);
}

constexpr bool abandonHunt(StationAction action)
{
    return action == StationAction::AbandonHunt ||
        (action >= StationAction::AbandonOffer && action <= StationAction::LastOffer);
}

inline bool jobOrder(StationAction action)
{
    return action >= StationAction::TrackJob && action <= StationAction::LastJob;
}

constexpr StationAction slotAction(bool laser, std::uint32_t slot, bool store, std::uint32_t model = 0)
{
    using A = StationAction;
    const auto first = laser ? WaymarkSlots : ShipCatalog[Waymark].generators;
    const bool extended = slot >= first;
    if (extended) slot -= first;
    const auto start = laser ?
        (extended ? (store ? A::StoreMoreLasers : A::FitMoreLasers) : (store ? A::StoreLaser : A::FitLaser)) :
        (extended ? (store ? A::StoreMoreGenerators : A::FitMoreGenerators) : (store ? A::StoreGenerator : A::FitGenerator));
    const auto models = laser ? LaserCatalog.size() : GeneratorCatalog.size();
    return StationAction(std::uint32_t(start) + (store ? slot : slot * models + model));
}
static_assert(slotAction(true, MaxLasers - 1, false, 4) == StationAction(349));
static_assert(slotAction(false, MaxGenerators - 1, false, 13) == StationAction(486));
static_assert(slotAction(false, MaxGenerators - 1, true) == StationAction::LastShipyard);

inline bool collectorOrder(StationAction action)
{
    return action >= StationAction::BuyCreditRobot && action <= StationAction::LastRobot;
}

constexpr bool utilityOrder(StationAction action)
{
    return (action >= StationAction::BuyUtility && action <= StationAction::SelectPulseIII) ||
        unsigned(action) - unsigned(StationAction::FitController) < Utilities::NoCopy;
}

constexpr bool engineeringOrder(StationAction action)
{
    return action == StationAction::Engineer || action == StationAction::FitCopy;
}

constexpr bool equipmentPurchase(StationAction action)
{
    return action == StationAction::BuyTern ||
        (action >= StationAction::BuyLaser && action < StationAction::FitLaser) ||
        (action >= StationAction::BuyGenerator && action < StationAction::FitGenerator);
}

inline bool validOrderSize(StationAction action, std::uint32_t count)
{
    if (equipmentPurchase(action)) return Equipment::validQuantity(count);
    if (std::uint32_t(action) == std::uint32_t(TradeAction::Offer)) return count && count <= 4096;
    if (abandonHunt(action)) return count && count <= ProfileLimit;
    if (action == StationAction::AcceptHunt || action >= StationAction::BuyShip) return count == 1;
    return count && count <= (collectorOrder(action) ? CollectorRobots::OrderLimit : 10000u);
}

// Cargo actions share the shipment fields. Exactly one entry names the
// resource and amount. A whole-type sale uses 1 as the selection marker.
inline std::size_t cargoSelection(StationAction action, const Cargo& manifest)
{
    auto selected = manifest.size();
    for (std::size_t i = 0; i < manifest.size(); ++i)
    {
        if (!manifest[i]) continue;
        if (selected != manifest.size() || (action == StationAction::SellResource && manifest[i] != 1))
            return manifest.size();
        selected = i;
    }
    return selected;
}

struct Input
{
    std::uint32_t version = Version, sequence = 1;
    std::int8_t forward = 0, right = 0, up = 0;
    std::uint8_t boost = 0;
    float yaw = 0, pitch = 0;
    std::uint32_t cruise = 0, evade = 0;
    std::uint32_t fire = 0, encounter = 0, life = 0;

    std::uint32_t profile[4]{}; // Private test session token, never included in a snapshot.
    std::uint32_t action = 0, request = 0, transaction = 0;
    std::uint32_t pulse = 0, weapon = 0, press = 0; // 1-4 single, 5-6 launcher, 7-8 switch, 9 unload
    std::uint32_t batches = 1;

    Cargo manifest{};

    // One-based sector roster IDs. Zero means no lock. A pending rocket
    // press keeps its own ID and generation while the laser lock can change.
    std::uint32_t target = 0, rocketTarget = 0, rocketLife = 0;

    bool valid(std::uint32_t limit = MaxContacts) const
    {
        const bool shipping = action == std::uint32_t(StationAction::Dispatch) ||
            action == std::uint32_t(StationAction::Express);
        const bool cargo = action >= std::uint32_t(StationAction::SellAmount) && action <= std::uint32_t(StationAction::LastBoost);
        if (cargo && (batches != 1 || cargoSelection(StationAction(action), manifest) == manifest.size())) return false;
        const bool story = action >= std::uint32_t(StationAction::DeliverStory) &&
            action <= std::uint32_t(StationAction::SkipGroundwork);
        const bool trade = tradeAction(action);
        const bool engineering = engineeringOrder(StationAction(action));
        if (engineering && !Engineering::validOrder(manifest, action == std::uint32_t(StationAction::FitCopy))) return false;
        return (shipping || cargo || trade || engineering || manifest == Cargo{}) && version == Version &&
            limit <= MaxContacts && target <= limit && rocketTarget <= limit &&
            (action <= std::uint32_t(StationAction::LastShipyard) || story || trade || engineering ||
             action == std::uint32_t(StationAction::ReturnToStation) ||
             utilityOrder(StationAction(action)) || jobOrder(StationAction(action)) ||
             acceptHunt(StationAction(action)) || abandonHunt(StationAction(action)) ||
             (action >= std::uint32_t(StationAction::GateSignal) && action <= std::uint32_t(StationAction::LastGate))) &&
            (!action || request) &&
            validOrderSize(StationAction(action), batches) && pulse < 4 && weapon <= 9 && (!weapon || (press && !action)) &&
            sequence && forward >= -1 && forward <= 1 && right >= -1 && right <= 1 &&
            up >= -1 && up <= 1 && boost <= 1 && fire <= 1 && cruise <= 1 && evade <= 1 &&
            std::abs(yaw) <= 180.f && std::abs(pitch) <= PitchLimit;
    }
};

struct Ship
{
    std::uint32_t id = 0; // zero denotes an unused slot
    float x = 0, y = 0, z = 0, yaw = 0, pitch = 0;
    float vx = 0, vy = 0, vz = 0, energy = 100, budget = TurnLimit;
    std::uint32_t boost = 0, cruising = 0, braking = 0, burst = 0, cooldown = 0;

    std::uint32_t life = 0, locked = 0, rescue = 0, docked = 0;

    // Centimetres per second. Only the authority derives this from equipment.
    std::uint32_t speed = 4100;
    std::uint32_t map = 0, jumpCooldown = 0;
    std::uint32_t model = Waymark;
    double thrustMultiplier() const
    {
        const double fitted = std::fmax(4100., speed);
        const double inertia = .3 + .7 * std::exp(-(fitted - 4100.) / 4000.);
        return fitted / 4100. / inertia;
    }
    Vector position() const { return {x, y, z}; }
    Vector velocity() const { return {vx, vy, vz}; }
};

struct Collider
{
    Vector position, extent;
    double radius;
};

inline double clamp(double x, double limit)
{
    return std::fmax(-limit, std::fmin(x, limit));
}

struct Field
{
    const Collider* shapes = nullptr;
    int count = 0;

    void move(Vector& position, Vector& velocity) const
    {
        // Subdivide even cruise and burst motion to keep travel below the pilot radius.
        const int steps = 1 + int(std::sqrt(velocity.squared()) * TickSeconds / 200.);
        for (int step = 0; step < steps; ++step)
        {
            position = position + velocity * (TickSeconds / steps);
            for (int i = 0; i < count; ++i)
            {
                const auto& c = shapes[i];
                const Vector d = position - c.position;
                const Vector closest{clamp(d.x, c.extent.x), clamp(d.y, c.extent.y), clamp(d.z, c.extent.z)};
                const Vector gap = d - closest;
                const double radius = 220. + c.radius;
                if (gap.squared() >= radius * radius || gap.squared() == 0.) continue;
                const Vector normal = gap * (1. / std::sqrt(gap.squared()));
                position = c.position + closest + normal * radius;
                velocity = velocity - normal * std::fmin(0., velocity.dot(normal));
            }
        }
    }
};

inline Vector rotate(const Ship& ship, Vector local)
{
    const double cy = std::cos(ship.yaw * Radians), sy = std::sin(ship.yaw * Radians);
    const double cp = std::cos(ship.pitch * Radians), sp = std::sin(ship.pitch * Radians);
    const double horizontal = cp * local.x - sp * local.z;
    return {cy * horizontal - sy * local.y, sy * horizontal + cy * local.y, sp * local.x + cp * local.z};
}

// One Pilot.simulate_input tick, including all state needed to rewind and replay it.
inline void simulate(Ship& ship, const Input& input, Field field, std::uint32_t enginePercent = 0,
    double fixedBoostSpeed = 0.)
{
    if (ship.jumpCooldown) --ship.jumpCooldown;
    if (ship.rescue || input.life != ship.life) return;
    if (ship.docked)
    {
        if (ship.locked) --ship.locked;
        if (ship.cooldown) --ship.cooldown;
        return;
    }
    if (ship.locked) --ship.locked;
    ship.budget = std::fmin(TurnLimit, ship.budget + 12.f);
    const Vector turn = Vector{std::remainder(input.yaw - ship.yaw, 360.), input.pitch - ship.pitch, 0.}.limited(ship.budget);
    ship.budget = float(std::fmax(0., ship.budget - std::sqrt(turn.squared())));
    ship.yaw = float(std::remainder(ship.yaw + turn.x, 360.));
    ship.pitch = float(clamp(ship.pitch + turn.y, PitchLimit));

    Vector position = ship.position(), velocity = ship.velocity();
    const Vector axes{double(input.forward), double(input.right), double(input.up)};
    const Vector thrust = rotate(ship, axes.limited(1.));
    if (ship.cooldown) --ship.cooldown;
    if (input.evade && !ship.cooldown && ship.energy >= 25.f && !ship.cruising && !ship.braking)
    {
        const Vector side = input.right || input.up ? Vector{0., axes.y, axes.z}.limited(1.) : Vector{0., 1., 0.};
        const Vector direction = rotate(ship, side);
        velocity = velocity + direction * (ship.speed + 5500. - velocity.dot(direction));
        ship.energy -= 25.f;
        ship.burst = 18;
        ship.cooldown = 150;
    }
    const bool driving = ship.cruising || ship.braking;
    ship.cruising = input.cruise && allowsCruise(ship.map) && !ship.locked && !input.fire && !input.boost && axes.squared() > .01;
    ship.braking = driving && !ship.cruising && velocity.squared() > (ship.speed + 1.) * (ship.speed + 1.);
    ship.boost = input.boost && !ship.braking && axes.squared() > .01 && ship.energy > 1.f;
    ship.energy = float(std::fmax(0., std::fmin(100., ship.energy + (ship.boost ? -28. : 18.) * TickSeconds)));
    if (ship.burst) --ship.burst;
    else if (ship.cruising || ship.braking)
    {
        const Vector target = thrust * (ship.cruising ? ship.speed + 24000. : ship.speed);
        velocity = velocity + (target - velocity).limited((ship.cruising ? 11500. : 30000.) * TickSeconds);
    }
    else
    {
        const double boosted = fixedBoostSpeed > 0. ? fixedBoostSpeed : ship.speed + 42. * (100 + enginePercent);
        const Vector desired = thrust * (ship.boost ? boosted : ship.speed);
        const double rate = velocity.dot(desired) < 0. ? 8000. :
            (desired.squared() < velocity.squared() ? 6000. : 4000.);
        const Vector next = velocity + (desired - velocity).limited(rate * ship.thrustMultiplier() * TickSeconds);
        velocity = next.limited(std::sqrt(velocity.squared()) + 4000. * TickSeconds);
    }
    field.move(position, velocity);
    ship.x = float(position.x);
    ship.y = float(position.y);
    ship.z = float(position.z);
    ship.vx = float(velocity.x);
    ship.vy = float(velocity.y);
    ship.vz = float(velocity.z);
}
}
