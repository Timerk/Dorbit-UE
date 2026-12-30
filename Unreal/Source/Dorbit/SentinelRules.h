#pragma once

#include "ContactTactics.h"
#include "AssaultState.h"
#include "CampaignState.h"
#include "Expedition.h"
#include "RollCall.h"
#include "Cargo.h"
#include "HuntBoard.h"
#include "Armory.h"
#include "Research.h"
#include "RepairKit.h"
#include "Generators.h"
#include "LaserBay.h"
#include <algorithm>
#include <array>
#include <random>
#include <vector>

// One sector's contacts, 60 authority steps per second. Positions in cm.
// Balance from Dorbit 8f50b76e (ship, alien, alien_attacks, session_combat).
namespace DorbitFlight
{
struct SentinelInput
{
    // Stable authority slots and unique active IDs. Never trust client poses.
    std::uint32_t id = 0;
    Vector position{}, forward{1, 0, 0};
    bool fire = false;
    std::uint32_t encounter = 0, life = 0;
    bool docked = false, driving = false, protectedZone = false;
    std::uint32_t pulse = 0, weapon = 0, press = 0;
    Vector velocity{}; // Authoritative movement after simulate(), in cm/s.
    bool boosting = false;
    std::uint32_t target = 0, rocketTarget = 0, rocketLife = 0;
    bool safe() const { return docked || protectedZone; }
};

enum class Volley : std::uint32_t
{
    Idle, Stale, Unavailable, Reload, Cruise, Protection, Unfitted, Range, TooClose, Arc, Blocked, Ammo, Fired
};

enum class LancePhase : std::uint32_t { Idle, WindUp, Locked, Recovery, Charging };

inline constexpr unsigned MaxBolts = 5;

struct Bolt
{
    Vector position{}, direction{};
    double remaining = 0.;
};

struct Point
{
    float x = 0, y = 0, z = 0;
    Point() = default;
    Point(Vector v) : x(float(v.x)), y(float(v.y)), z(float(v.z)) {}
};

// One record per firing channel (Pulse, single rocket, launcher). Only
// accepted launches reach this buffer. It never contains a hit roll or stock.
struct WeaponEvent
{
    std::uint32_t sequence = 0, tick = 0, encounter = 0;
    std::uint8_t target = 0, ammo = 0, count = 0, active = 0;
    Point muzzle, impact;
};

struct SentinelState
{
    std::uint32_t id, life = 1, target = 0;
    ContactHome base;
    const ContactHome& home() const { return base; }
    const ContactStats& stats() const { return home().stats(); }
    bool mapOne() const
    {
        return base.species == Species::Sentinel || base.species == Species::Scout || base.species == Species::Heavy;
    }
    bool openingGuard() const { return id == 1 && base.species == Species::Sentinel; }
    bool limping() const { return base.species == Species::Grafter && shield <= 0.; }
    std::uint32_t mask() const { return 1u << (id - 1); }
    Vector position, velocity{}, facing{-1, 0, 0};
    double shield, hull;
    int respawn = 0, reload = 0, shieldDelay = 0, memory = 0, rest = 0;
    int returnTicks = 0;
    bool available() const { return !respawn && !returnTicks; }
    std::uint32_t lastAttacker = 0, escortAttacker = 0;
    LancePhase phase = LancePhase::Idle;
    int phaseTicks = 0;
    double lanceCooldown = 90.;
    Vector course{}, bend{}, origin{}, direction{};
    double span = 0., travel = 0.; // Next lock and furthest in-flight bolt can overlap.
    std::array<Bolt, MaxBolts> bolts{};
    std::array<std::uint32_t, Capacity> victims{};
    bool chargeHit = false;
    bool raider = false, hunter = false, barrier = false;
    Vector emitter{};
    double commandHull = 0.;
    bool paid = false; // Distinguish an assisted kill from a retreat or escort-only kill.
    int shotsLeft = 0;
    ContactTactics tactics{};
    GalaxyGates::Boss boss{};
    bool flagship() const
    {
        return base.species == Species::Mothership || base.species == Species::Siegebreaker ||
            base.species == Species::Ascendant || commandHull > 0.;
    }
    std::uint32_t shots = 0, launches = 0, warningSequence = 0;

    explicit SentinelState(std::uint32_t number) : SentinelState(number, MapOneContacts[number - 1]) {}
    SentinelState(std::uint32_t number, ContactHome patrol) : id(number), base(patrol), position(home().position),
        shield(stats().shield), hull(stats().hull) {}

    bool aiming() const { return phase == LancePhase::WindUp || phase == LancePhase::Locked; }
};

// Owner-only inventory and reward totals. Copy public health/life separately
// for remote pilots. Counters survive snapshots that skip intermediate steps.
struct SentinelPilot
{
    std::uint32_t id = 0, life = 0;
    bool escort = false; // Authority only. A combatant without a pilot account or reward eligibility.
    double shield = 1000, hull = 116000;
    int respawn = 0, reload = 0, shieldDelay = 0;
    int exposure = 0; // Continuous ticks outside the sector, authority only.
    int lasers = 4, rounds = 100, multiplier = 2; // Trial fitting, four Tern I and Pulse II.
    // Account pilots cache the fitted per-volley total. Bare gallery pilots
    // use the prototype Tern I fitting and count supplied to bind().
    double fittedDamage = 0.;
    ResourceBoosts boosts{};
    GeneratorStats baseStats{};
    Volley volley = Volley::Idle;
    std::uint32_t shots = 0, kills = 0, credits = 0;
    std::array<WeaponEvent, 3> weapons{};
    std::uint32_t weaponLife = 0;
    int share = 0;
    Vector position{};
    Cargo cargo{};
    Hunts::Run hunt{};
    Hunts::Slots hunts{};
    Campaign::State campaign{};
    std::uint8_t intercept = 0; // Owner's radio warning, mission number (one-based).
    int warningTicks = 0, scoutRetry = 0;
    double assaultDamage = 0.; // Consumed by the session director after this step.
    bool defender() const { return id && !escort && campaign.step >= Assault::Unlock; }
    RollCall::State jobs{};
    GalaxyGates::Progress gates{};
    GalaxyGates::Id victory = 0;
    bool wonItem = false;
    Expedition::State expedition{};
    // Per-tick authority events. Each contact can die only once in one step.
    std::array<Species, MaxContacts> defeated{};
    std::uint32_t defeatedCount = 0, combatMap = 0, salvaged = 0;
    std::uint32_t points = 0;
    std::uint32_t contributed = 0; // One bit per active contact life, cleared on rebind or dock.
    std::uint32_t arenaContributed = 0; // Unresolved arena kills after rescue to M1.
    std::array<int, MaxContacts> shares{};
    std::uint32_t shotTarget = 0, hitTarget = 0;
    std::array<std::uint32_t, 3> pulse{};
    RocketWeapons rockets{};
    Research skills{};
    RepairKit kit{};
    bool expandedHold = false;
    GeneratorStats generators = Generators{}.stats();
    bool requested = false, repairing = false;

    void tickBoosts()
    {
        const bool shieldExpired = boosts.groups[ShieldBoost].tick();
        const bool engineExpired = boosts.groups[EngineBoost].tick();
        if (!shieldExpired && !engineExpired) return;
        generators = boosts.stats(baseStats);
        shield = std::fmin(shield, generators.shield);
    }

    void repairTick(bool docked, bool firing, bool locked)
    {
        if (docked || firing || locked || respawn || !kit.model || hull >= maximumHull())
        {
            requested = repairing = false;
            return;
        }
        repairing = requested || kit.automatic();
        if (!repairing) return;
        hull = std::fmin(maximumHull(), hull + TickSeconds * maximumHull() / kit.seconds(skills.bonus(Skill::Repairs)));
        if (hull == maximumHull()) requested = repairing = false;
    }
    std::uint32_t handledPress = 0, hits = 0, missed = 0;
    RocketResult rocketResult = RocketResult::Idle;
    bool launched = false;
    std::uint32_t model = Waymark;
    std::array<std::uint32_t, MaxLasers> laserSlots{};
    std::array<std::uint8_t, MaxLasers> laserGrades{};

    double maximumHull() const { return skills.hull(ShipCatalog[model].hull); }
    std::uint32_t holdCapacity() const { return shipHold(model, skills, expandedHold); }
};

struct SentinelBox
{
    Vector position{};
    Cargo cargo{};
    int ticks = 0;
    std::uint32_t source = 1;
    GalaxyGates::Parts parts{};
    unsigned units() const
    {
        return unsigned(cargoUnits(cargo)) + parts[0] + parts[1] + parts[2];
    }
};

class SentinelRules
{
public:
    std::uint32_t sector = 0, combatTick = 0;
    bool fleetPaused = false;
    bool livePatrols = false;

    // Fixed flight checks, story interceptors and assault formations keep
    // their authored paths. Ordinary M1 patrols use the species tactics.
    bool scripted(const SentinelState& unit) const
    {
        return unit.mapOne() && (!livePatrols || unit.id > ContactCount);
    }

    // Lock previews and launch consume the same committed direction,
    // including the trial Heavy's vertical spread near the poles.
    Vector lane(const SentinelState& enemy, int index) const
    {
        const auto aim = enemy.direction;
        if (!index) return aim;
        const auto side = scripted(enemy) && std::abs(aim.z) >= .97 ?
            Vector{0., -aim.z, aim.y} * (1. / std::hypot(aim.z, aim.y)) : attackRight(aim);
        const double angle = .12 * ((index + 1) / 2);
        return aim * std::cos(angle) + side * (index % 2 ? std::sin(angle) : -std::sin(angle));
    }

    std::vector<SentinelState> enemies{
        SentinelState(1), SentinelState(2), SentinelState(3), SentinelState(4), SentinelState(5)};
    SentinelPilot pilots[Capacity]{};
    std::array<SentinelBox, 64> boxes{}; // Oldest first, zero ticks marks an unused entry.

    // The authority chooses a seed once per session. A copied fight replays the same rolls.
    void seed(std::uint32_t value) { random.seed(value); partRandom.seed(value ^ 0x7f43cb21u); }

    // Optional on join for a custom fitting. An ID change in step() otherwise
    // binds a fresh trial pilot. A zero ID disconnects and removes eligibility.
    void bind(int slot, std::uint32_t id, int lasers = 4, int rounds = 100, int multiplier = 2)
    {
        pilots[slot] = SentinelPilot{};
        pilots[slot].id = id;
        pilots[slot].lasers = lasers;
        pilots[slot].rounds = rounds;
        pilots[slot].multiplier = multiplier;
    }

    // Both disengagement and a director spawning a new life retire old claims.
    void clearCredit(const SentinelState& enemy, SentinelPilot* home)
    {
        for (int i = 0; i < Capacity; ++i)
        {
            pilots[i].contributed &= ~enemy.mask();
            pilots[i].shares[enemy.id - 1] = 0;
            if (home) home[i].arenaContributed &= ~enemy.mask();
        }
    }

    // Advance even with no pilots. The caller handles movement, input expiry
    // and returning rescued pilots to their berth when pilot.life increments.
    template<class Clear>
    void step(const SentinelInput (&sampled)[Capacity], Clear&& clear, Field field = {}, bool gallery = false,
        SentinelPilot* home = nullptr)
    {
        ++combatTick;
        SentinelInput inputs[Capacity];
        std::copy_n(sampled, Capacity, inputs);
        for (int i = 0; i < Capacity; ++i)
            if (inputs[i].id != pilots[i].id) bind(i, inputs[i].id);
        // A pilot finishing rescue still has the wreck's position in this tick's input.
        for (auto& pilot : pilots) pilot.defeatedCount = pilot.salvaged = 0;
        tickBoxes(inputs);
        const bool arena = GalaxyGates::find(sector) != nullptr;
        const double radius = arena ? GalaxyGates::ArenaRadius : MapOneRadius;
        for (int i = 0; i < Capacity; ++i)
        {
            auto& pilot = pilots[i];
            pilot.launched = false;
            if (pilot.respawn || inputs[i].docked || pilot.life != pilot.weaponLife) pilot.weapons = {};
            pilot.weaponLife = pilot.life;
            for (auto& event : pilot.weapons)
                if (event.target && combatTick - event.tick > 480) event = {};
            pilot.position = inputs[i].position;
            pilot.volley = Volley::Idle;
            if (!pilot.id) continue;
            pilot.tickBoosts();
            if (pilot.respawn)
            {
                pilot.exposure = 0;
                if (!--pilot.respawn)
                {
                    // Its position is still the wreck until Encounter moves it to the berth.
                    inputs[i].protectedZone = true;
                    pilot.rockets.unload();
                    ++pilot.life;
                    pilot.hull = pilot.maximumHull();
                    pilot.shield = pilot.generators.shield;
                    pilot.reload = pilot.shieldDelay = 0;
                }
                continue;
            }
            if (pilot.reload) --pilot.reload;
            recover(pilot.shield, pilot.generators.shield, pilot.shieldDelay, pilot.generators.regenBonus);
            // sector.gd integrates a linear rate over this tick, starting
            // at 1% of max hull per second and adding 0.5% each second.
            if (inputs[i].docked || (inputs[i].position - MapOneOrigin).squared() <= radius * radius)
                pilot.exposure = 0;
            else
            {
                const double midpoint = (pilot.exposure + .5) * TickSeconds;
                ++pilot.exposure;
                hit(i, pilot.maximumHull() * (.01 + .005 * midpoint) * TickSeconds);
            }
        }

        // Invalidate abandoned fights before accepting another shot. Respawn
        // after fire so even a prediction of the next life cannot spend ammo early.
        std::uint32_t waiting = 0;
        for (auto& enemy : enemies)
        {
            if (enemy.respawn)
            {
                waiting |= enemy.mask();
                continue;
            }
            if (enemy.raider && fleetPaused) continue;
            if (enemy.reload) --enemy.reload;
            if (!enemy.commandHull) recover(enemy.shield, enemy.stats().shield, enemy.shieldDelay);
            if (enemy.memory) --enemy.memory;
            if (livePatrols && enemy.id <= ContactCount)
            {
                checkRetreat(enemy, inputs);
                continue;
            }
            if (enemy.target && nearest(enemy, inputs, gallery) < 0)
            {
                if (!enemy.raider) reset(enemy, false, home);
                else
                {
                    // Resume the siege after a sortie, keeping the same health and life.
                    enemy.target = 0;
                    enemy.phase = LancePhase::Idle;
                    enemy.phaseTicks = 0;
                    enemy.travel = 0.;
                    enemy.bolts = {};
                }
            }
        }
        for (int i = 0; i < Capacity; ++i)
            if (pilots[i].id) tickRockets(pilots[i], inputs[i], home);
        for (int i = 0; i < Capacity; ++i)
        {
            if (!inputs[i].id || !inputs[i].fire) continue;
            auto& pilot = pilots[i];
            auto* locked = contact(inputs[i].target);
            pilot.volley = locked ? gate(*locked, inputs[i], pilot, clear) : Volley::Stale;
            if (pilot.volley != Volley::Fired) continue;
            const auto type = inputs[i].pulse;
            if (type) pilot.pulse[type - 1] -= pilot.lasers;
            else pilot.rounds -= pilot.lasers;
            pilot.reload = 26; // ceil(0.42 s * 60), as in Godot's fixed step.
            ++pilot.shots;
            pilot.shotTarget = locked->id;
            pilot.weapons[0] = {pilot.shots, combatTick, locked->life, std::uint8_t(locked->id),
                std::uint8_t(type), 1, 0, pilot.position + inputs[i].forward * 70., locked->position};
            auto& reserve = pilot.boosts.groups[LaserBoost];
            const double damage = reserve.remaining ? LaserBay::damage(pilot.laserSlots, pilot.skills.bonus(Skill::Targeting), pilot.boosts, pilot.laserGrades) :
                pilot.fittedDamage > 0. ? pilot.fittedDamage : double(TernDamage) * pilot.lasers;
            reserve.consume(pilot.lasers);
            strike(*locked, pilot, damage * (type ? int(type + 1) : pilot.multiplier), home);
        }
        for (auto& enemy : enemies)
        {
            if (enemy.respawn || (enemy.raider && fleetPaused)) continue;
            const int chosen = enemy.returnTicks ? -1 : nearest(enemy, inputs, gallery);
            Vector course{};
            if (chosen < 0)
            {
                if (!enemy.raider && enemy.rest && !--enemy.rest) enemy.hull = enemy.stats().hull;
            }
            else
            {
                enemy.rest = 1800;
                if (!scripted(enemy)) course = steer(enemy, inputs[chosen]);
                retaliate(enemy, inputs, chosen, clear);
            }
            if (livePatrols || !enemy.openingGuard()) fly(enemy, chosen >= 0 ? &inputs[chosen] : nullptr, field, course);
        }
        for (auto& enemy : enemies)
            if (!arena && enemy.id <= ContactCount && (waiting & enemy.mask()) && !--enemy.respawn) reset(enemy, true);
        patrolTime += TickSeconds;
    }

private:
    std::mt19937 random, partRandom;
    int collectClock = 0;
    double patrolTime = 0.;

    SentinelState* contact(std::uint32_t id)
    {
        return id && id <= enemies.size() ? &enemies[id - 1] : nullptr;
    }

    void dropBox(const SentinelState& enemy)
    {
        auto slot = std::find_if(boxes.begin(), boxes.end(), [](const SentinelBox& b) { return !b.ticks; });
        if (slot == boxes.end())
            slot = std::move(boxes.begin() + 1, boxes.end(), boxes.begin());
        const auto roll = [this](std::uint32_t low, std::uint32_t high)
        {
            // Same unbiased inclusive rolls across standard library implementations.
            const auto width = high - low + 1;
            const auto limit = (std::uint64_t{1} << 32) / width * width;
            auto value = random();
            while (value >= limit) value = random();
            return low + std::uint32_t(value % width);
        };
        Cargo cargo{};
        const auto& spec = enemy.stats();
        for (std::size_t i = 0; i < cargo.size(); ++i)
            if (spec.maximum[i]) cargo[i] = roll(spec.minimum[i], spec.maximum[i]);
        *slot = {enemy.position, cargo, 180 * 60, enemy.id};
        bool guaranteed = false;
        for (const auto& pilot : pilots)
            if ((pilot.contributed & enemy.mask()) && pilot.gates.guarantees(sector)) guaranteed = true;
        slot->parts = GalaxyGates::rollParts(sector, spec.model, guaranteed, partRandom);
    }

    void collect(SentinelBox& box, const SentinelInput* inputs)
    {
        // Each transfer either empties the box or fills one of the ten holds.
        while (cargoUnits(box.cargo))
        {
            SentinelPilot* first = nullptr;
            double best = 1200. * 1200.;
            for (int i = 0; i < Capacity; ++i)
            {
                auto& pilot = pilots[i];
                if (!pilot.id || pilot.escort || pilot.respawn || inputs[i].docked || cargoUnits(pilot.cargo) >= pilot.holdCapacity())
                    continue;
                const double distance = (inputs[i].position - box.position).squared();
                if (distance < best || (distance == best && (!first || pilot.id < first->id)))
                {
                    best = distance;
                    first = &pilot;
                }
            }
            if (!first) return;
            const auto before = first->cargo;
            const auto capacity = first->holdCapacity();
            collectCargo(first->cargo, box.cargo, capacity);
            const auto bonus = first->skills.bonus(Skill::Salvage);
            first->salvaged += std::uint32_t(cargoUnits(first->cargo) - cargoUnits(before));
            if (!bonus) continue;
            // Bonus ore belongs to the recipient and never drains the shared box.
            auto room = capacity - std::uint32_t(cargoUnits(first->cargo));
            for (std::size_t i = before.size(); i-- > 0 && room;)
            {
                const auto scaled = (first->cargo[i] - before[i]) * bonus;
                if (!scaled) continue;
                const auto extra = scaled / 100 + (double(random()) / 4294967296. < double(scaled % 100) / 100.);
                const auto taken = (std::min)(extra, room);
                first->cargo[i] += taken;
                first->salvaged += taken;
                room -= taken;
            }
        }
        if (!box.units()) box = {};
    }

    void tickBoxes(const SentinelInput* inputs)
    {
        // resource_loot.gd checks pickup every 0.2 s, and keeps time while empty.
        if (collectClock < 12) ++collectClock;
        const bool pickup = collectClock == 12;
        GalaxyGates::Collectors collectors{};
        const bool parts = pickup && sector >= 1 && sector <= 3;
        if (parts)
            for (int i = 0; i < Capacity; ++i)
                collectors[i] = {pilots[i].id, sector, inputs[i].position, pilots[i].gates, {},
                    !pilots[i].respawn && !pilots[i].escort, inputs[i].docked};
        std::size_t next = 0;
        for (auto& box : boxes)
        {
            if (!box.ticks) continue;
            if (!--box.ticks) box = {};
            else if (pickup)
            {
                collectClock = 0;
                if (parts) GalaxyGates::assign(box.parts, sector, box.position, collectors);
                collect(box, inputs);
            }
            if (!box.ticks) continue;
            if (&boxes[next] != &box)
            {
                boxes[next] = box;
                box = {};
            }
            ++next;
        }
        if (parts)
            for (int i = 0; i < Capacity; ++i)
            {
                auto& collector = collectors[i];
                auto& pilot = pilots[i];
                if (collector.pending != GalaxyGates::Parts{} &&
                    GalaxyGates::settle(collector, pilot.credits, pilot.points)) pilot.gates = collector.saved;
            }
    }

    static void recover(double& shield, double full, int& delay, double bonus = 0.)
    {
        if (delay) --delay;
        else shield = std::fmin(full, shield + full / 720. * (1. + bonus));
    }

    static void damage(double& shield, double& hull, int& delay, double amount, double fraction)
    {
        const double absorbed = std::fmin(shield, amount * fraction);
        shield -= absorbed;
        hull = std::fmax(0., hull - (amount - absorbed));
        delay = 360;
    }

    template<class Clear>
    Volley gate(const SentinelState& enemy, const SentinelInput& input, const SentinelPilot& pilot, Clear& clear) const
    {
        if (!enemy.available() || pilot.respawn || (enemy.raider && fleetPaused)) return Volley::Unavailable;
        if (input.life != pilot.life || input.encounter != enemy.life) return Volley::Stale;
        if (pilot.reload) return Volley::Reload;
        if (input.safe()) return Volley::Protection;
        if (input.driving) return Volley::Cruise;
        if (pilot.lasers < 1 || pilot.lasers > int(ShipCatalog[pilot.model].lasers) || pilot.multiplier < 1)
            return Volley::Unfitted;
        const Vector offset = enemy.position - input.position;
        const double distance = std::sqrt(offset.squared());
        if (!(distance <= 31000)) return Volley::Range;
        if (distance < 10) return Volley::TooClose;
        const double length = std::sqrt(input.forward.squared());
        if (!(length > 0 && input.forward.dot(offset) >= .25 * distance * length)) return Volley::Arc;
        if (!clear(input.position, enemy.position)) return Volley::Blocked;
        const int rounds = !input.pulse ? pilot.rounds :
            input.pulse <= 3 ? int(pilot.pulse[input.pulse - 1]) : 0;
        return rounds < pilot.lasers ? Volley::Ammo : Volley::Fired;
    }

    // Keep the automated launch route quiet until the opening guard is hit.
    // The other patrols detect passing pilots outside the unsaved gallery.
    int nearest(const SentinelState& enemy, const SentinelInput* inputs, bool gallery) const
    {
        int chosen = -1, fallback = -1;
        const auto& spec = enemy.stats();
        double best = spec.detection * spec.detection;
        for (int i = 0; i < Capacity; ++i)
        {
            const auto& pilot = pilots[i];
            if (!pilot.id || pilot.respawn || inputs[i].safe()) continue;
            if (enemy.raider)
            {
                const bool provoked = enemy.memory && enemy.lastAttacker == pilot.id;
                if ((!provoked && (!enemy.hunter || !pilot.defender())) ||
                    (inputs[i].position - enemy.emitter).squared() > 69000. * 69000.) continue;
            }
            if (((!livePatrols && enemy.openingGuard()) || gallery) && !(pilot.contributed & enemy.mask()) &&
                enemy.escortAttacker != pilot.id) continue;
            const double d2 = (inputs[i].position - enemy.position).squared();
            if (d2 < best)
            {
                best = d2;
                chosen = i;
            }
            if (enemy.memory && pilot.id == enemy.lastAttacker && d2 < (enemy.raider ? 46000. * 46000. : 4. * spec.leash * spec.leash))
                fallback = i;
        }
        return chosen >= 0 ? chosen : fallback;
    }

    // alien.gd checks the leash before any pilot weapon is resolved. A
    // withdrawal retires the fight without awarding a kill or resetting HP.
    void checkRetreat(SentinelState& enemy, const SentinelInput* inputs)
    {
        const auto& spec = enemy.stats();
        const auto distance = (enemy.position - enemy.home().position).squared();
        if (enemy.returnTicks)
        {
            const double inside = spec.leash - spec.speed * spec.speed / 4400. - 200.;
            if (distance <= inside * inside) enemy.returnTicks = 0;
            else if (!--enemy.returnTicks)
            {
                // A blocked route must never leave an invulnerable patrol.
                enemy.position = enemy.home().position;
                enemy.velocity = {};
            }
            return;
        }

        // A live attacker inside detection range sustains the extended
        // tether, even when the five-second hit timer has elapsed.
        if (enemy.lastAttacker)
        {
            bool hunting = false;
            for (int i = 0; i < Capacity; ++i)
                if (pilots[i].id == enemy.lastAttacker && !pilots[i].respawn && !inputs[i].safe())
                {
                    hunting = enemy.memory || (enemy.position - inputs[i].position).squared() <
                        spec.detection * spec.detection;
                    break;
                }
            if (!hunting) enemy.lastAttacker = enemy.memory = 0;
            else if (!enemy.memory) enemy.memory = 1;
        }
        const double tether = spec.leash * (enemy.memory ? 2. : 1.);
        if (distance < tether * tether && (!enemy.target || nearest(enemy, inputs, false) >= 0)) return;
        const auto velocity = enemy.velocity;
        reset(enemy, false);
        enemy.velocity = velocity;
        enemy.returnTicks = 30 * 60;
    }

    void reset(SentinelState& enemy, bool respawn, SentinelPilot* home = nullptr)
    {
        const auto old = enemy;
        enemy = SentinelState(old.id, old.home());
        // Only the director changes arena generations. Losing the last
        // target during rescue must not detach the survivor from its wave.
        enemy.life = GalaxyGates::find(sector) ? old.life : old.life + 1;
        if (enemy.life == old.life) enemy.warningSequence = old.warningSequence;
        if (enemy.id > ContactCount && !GalaxyGates::find(sector))
        {
            // A retreat ends the life without a wreck or a patrol respawn.
            enemy.respawn = 1;
            enemy.hull = enemy.shield = 0.;
        }
        else if (!respawn || (!livePatrols && old.openingGuard())) enemy.position = old.position;
        if (!respawn && !enemy.respawn)
        {
            enemy.shield = old.shield;
            enemy.hull = old.hull;
            enemy.shieldDelay = old.shieldDelay;
            enemy.reload = old.reload;
            enemy.rest = old.rest;
        }
        clearCredit(enemy, home);
    }

    void strike(SentinelState& enemy, SentinelPilot& pilot, double amount, SentinelPilot* home)
    {
        if (!enemy.available() || enemy.barrier || (enemy.raider && fleetPaused)) return;
        const auto before = enemy.hull + enemy.shield;
        if (pilot.escort) enemy.escortAttacker = pilot.id;
        else pilot.contributed |= enemy.mask();
        enemy.lastAttacker = pilot.id;
        enemy.memory = 300;
        if (enemy.commandHull && enemy.shield > 0.)
        {
            // Gate the shield break immediately, even for simultaneous rockets.
            enemy.shield = std::fmax(0., enemy.shield - amount);
            enemy.barrier = !enemy.shield;
        }
        else damage(enemy.shield, enemy.hull, enemy.shieldDelay, amount, .8);
        if (enemy.raider && pilot.defender()) pilot.assaultDamage += before - enemy.hull - enemy.shield;
        if (enemy.hull == 0) award(enemy, home);
    }

    void tickRockets(SentinelPilot& pilot, const SentinelInput& input, SentinelPilot* home)
    {
        RocketFrame frame;
        frame.position = input.position;
        frame.forward = input.forward;
        frame.life = pilot.life;
        frame.alive = !pilot.respawn;
        frame.docked = input.docked;
        frame.driving = input.driving;
        frame.protectedZone = input.protectedZone;
        auto& rack = pilot.rockets;
        rack.tick(frame, [this](std::uint32_t id, std::uint32_t life, Vector& position)
        {
            auto* enemy = contact(id);
            if (!enemy || !enemy->available() || (enemy->raider && fleetPaused) || enemy->life != life) return false;
            position = enemy->position;
            return true;
        }, [&](const RocketResolution& event)
        {
            if (event.hit)
            {
                ++pilot.hits;
                pilot.hitTarget = event.target;
                strike(*contact(event.target), pilot, event.damage, home);
            }
            else ++pilot.missed;
        });
        if (!input.weapon || input.weapon > 9 || input.press <= pilot.handledPress) return;
        pilot.handledPress = input.press;
        pilot.rocketResult = RocketResult::InvalidTarget;
        if (input.life != pilot.life || !frame.alive) return;
        if (input.weapon == 9)
        {
            rack.unload();
            pilot.rocketResult = RocketResult::Unloaded;
            return;
        }
        if (input.weapon >= 7)
        {
            rack.select(input.weapon - 3);
            pilot.rocketResult = RocketResult::Idle;
            return;
        }
        if (input.docked) return;
        const auto* enemy = contact(input.rocketTarget);
        if (enemy && !enemy->respawn && !(enemy->raider && fleetPaused) && input.rocketLife == enemy->life)
        {
            frame.available = enemy->available();
            frame.target = enemy->id;
            frame.encounter = enemy->life;
            frame.targetPosition = enemy->position;
        }
        rack.select(input.weapon - 1);
        auto& reserve = pilot.boosts.groups[RocketBoost];
        rack.resourceBonus = pilot.boosts.bonus(RocketBoost);
        rack.boosted = reserve.remaining;
        pilot.rocketResult = input.weapon <= 4 ? rack.fireSingle(frame, random) : rack.activate(frame, random);
        pilot.launched = pilot.rocketResult == RocketResult::Fired;
        if (pilot.launched)
        {
            reserve.consume(reserve.remaining - rack.boosted);
            const auto& last = rack.pending[rack.pendingCount - 1];
            pilot.weapons[last.kind < FirstLauncherRound ? 1 : 2] = {last.id, combatTick, last.encounter,
                std::uint8_t(last.target), std::uint8_t(last.kind), std::uint8_t(last.count), 0,
                frame.position + frame.forward * 300., frame.targetPosition};
        }
    }

    void award(SentinelState& enemy, SentinelPilot* home)
    {
        enemy.respawn = enemy.stats().respawn;
        if (enemy.id > ContactCount && !GalaxyGates::find(sector))
        {
            enemy.respawn = 1;
            enemy.shield = 0.;
        }
        enemy.phase = LancePhase::Idle;
        enemy.phaseTicks = 0;
        enemy.travel = 0;
        enemy.target = 0;
        enemy.bolts = {};
        // Only the arena can also pay pilots back on M1. Never interpret
        // their local contact IDs as arena contributions or vice versa.
        std::array<SentinelPilot*, Capacity> contributors{};
        int count = 0;
        for (int i = 0; i < Capacity; ++i)
        {
            if (pilots[i].contributed & enemy.mask()) contributors[count++] = &pilots[i];
            else if (home && (home[i].arenaContributed & enemy.mask())) contributors[count++] = &home[i];
        }
        if (!count) return; // An unaided escort earns no drop.
        enemy.paid = true;
        dropBox(enemy);
        // All connected contributors, including those awaiting rescue. Rank
        // by peer ID, independent of slot order or which shot was lethal.
        for (int i = 0; i < count; ++i)
        {
            auto& pilot = *contributors[i];
            int rank = 0;
            for (int j = 0; j < count; ++j)
                if (contributors[j]->id < pilot.id) ++rank;
            const int pool = enemy.stats().reward;
            auto share = std::uint32_t(pool / count + (rank < pool % count));
            share += share * pilot.skills.bonus(Skill::Bounty) / 100;
            pilot.credits = pilot.credits > ProfileLimit - share ? ProfileLimit : pilot.credits + share;
            ++pilot.kills;
            // M1 has its own shares and campaign events for this tick.
            if (home && (pilot.arenaContributed & enemy.mask()))
                pilot.arenaContributed &= ~enemy.mask();
            else
            {
                pilot.share = pilot.shares[enemy.id - 1] = int(share);
                pilot.defeated[pilot.defeatedCount++] = enemy.home().species;
                if (auto* run = Hunts::find(pilot, enemy.home().species); run && !run->ready()) ++run->progress;
            }
            Hunts::settle(pilot);
        }
        for (auto& pilot : pilots) pilot.contributed &= ~enemy.mask();
    }

    void hit(int slot, double amount)
    {
        auto& pilot = pilots[slot];
        damage(pilot.shield, pilot.hull, pilot.shieldDelay, amount, pilot.generators.absorption);
        if (!pilot.hull)
        {
            pilot.respawn = 180;
            if (pilot.escort) return; // The guest handles relaunch separately.
            pilot.credits = pilot.credits > 10 ? pilot.credits - 10 : 0;
            Hunts::settle(pilot);
        }
    }

    // A fan shares one victim list. A charging ship keeps moving after
    // the first hit and needs a longer recovery when it strikes cover.
    template<class Clear>
    void travelAttack(SentinelState& enemy, const SentinelInput* inputs, Clear& clear)
    {
        const auto& spec = enemy.stats();
        const bool charge = enemy.phase == LancePhase::Charging;
        enemy.travel = 0.;
        for (auto& bolt : enemy.bolts)
        {
            if (bolt.remaining <= 0.) continue;
            const double step = std::fmin(bolt.remaining, spec.projectileSpeed * TickSeconds);
            const Vector start = bolt.position, end = start + bolt.direction * step;
            if ((charge && enemy.raider && (end - Outpost01).squared() < Assault::Clearance * Assault::Clearance) ||
                !clear(start, end))
            {
                bolt.remaining = 0.;
                if (charge) enemy.phaseTicks = 150;
                continue;
            }
            bolt.position = end;
            bolt.remaining -= step;
            if (charge) enemy.position = end;
            int victim = -1;
            double nearestAlong = step + 1.;
            for (int i = 0; i < Capacity; ++i)
            {
                if (!pilots[i].id || pilots[i].respawn || inputs[i].safe() ||
                    (enemy.raider && !pilots[i].defender() && !pilots[i].escort && enemy.lastAttacker != pilots[i].id) ||
                    enemy.victims[i] == pilots[i].id || enemy.chargeHit) continue;
                const Vector delta = inputs[i].position - start;
                const double along = std::fmax(0., std::fmin(step, delta.dot(bolt.direction)));
                if (along < nearestAlong && (delta - bolt.direction * along).squared() <= spec.radius * spec.radius
                    && clear(start, inputs[i].position))
                {
                    victim = i;
                    nearestAlong = along;
                }
            }
            if (victim >= 0)
            {
                if (spec.attack == AttackKind::Fan) enemy.victims[victim] = pilots[victim].id;
                if (charge) enemy.chargeHit = true;
                else bolt.remaining = 0.;
                hit(victim, spec.damage * spec.multiplier);
            }
            enemy.travel = std::fmax(enemy.travel, bolt.remaining);
        }
        if (charge && !enemy.travel) enemy.phase = LancePhase::Recovery;
    }

    static double chargeRoom(const SentinelState& enemy, Vector direction)
    {
        const auto& spec = enemy.stats();
        const auto reach = spec.leash * (enemy.memory ? 2. : 1.) - 2700. - spec.speed * spec.speed / 4400.;
        const auto offset = enemy.position - enemy.home().position;
        const double along = offset.dot(direction);
        return std::fmax(0., std::sqrt(std::fmax(0., along * along + reach * reach - offset.squared())) - along);
    }

    static void wind(SentinelState& enemy, const SentinelInput& pilot, int ticks)
    {
        ++enemy.warningSequence;
        enemy.phase = LancePhase::WindUp;
        enemy.phaseTicks = ticks;
        enemy.course = pilot.velocity;
        enemy.bend = {};
        const auto line = pilot.position - enemy.position;
        if (line.squared() > 0.) enemy.direction = line * (1. / std::sqrt(line.squared()));
    }

    void launch(SentinelState& enemy, const SentinelInput* marked) const
    {
        const auto& spec = enemy.stats();
        enemy.phase = spec.attack == AttackKind::Charge ? LancePhase::Charging : LancePhase::Recovery;
        enemy.phaseTicks = 36;
        enemy.lanceCooldown = spec.cooldown;
        enemy.victims = {};
        enemy.chargeHit = false;
        enemy.travel = std::fmax(enemy.travel, enemy.span);
        enemy.bolts[spec.shots - enemy.shotsLeft] = {enemy.origin, enemy.direction, enemy.span};
        for (int i = 1; i < spec.bolts; ++i)
            enemy.bolts[i] = {enemy.origin, lane(enemy, i), enemy.span};
        ++enemy.launches;
        // A Raider tracks the same pilot again for 0.45 s. Its first
        // lance keeps flying independently throughout the second aim.
        if (--enemy.shotsLeft > 0 && marked) wind(enemy, *marked, 27);
    }

    // alien_attacks.gd drift: continue the observed turn for at most a
    // quarter circle and extrapolate a change of pace for half a second.
    static Vector drift(const SentinelState& enemy, double seconds, double top)
    {
        const auto& course = enemy.course;
        const auto& bend = enemy.bend;
        const auto heading = course.limited(top);
        const double speed = std::sqrt(heading.squared());
        if (speed < 1200.) return (heading + bend * .5).limited(top) * seconds;
        const auto along = heading * (1. / speed);
        const auto turn = bend - along * bend.dot(along);
        const double pace = clamp(speed + bend.dot(along) * .5, top);
        const double sideways = std::sqrt(turn.squared());
        const double angle = std::fmin(1.5707963267948966, sideways / speed * seconds);
        if (angle < .05) return along * (pace * seconds);
        const auto arc = along * std::sin(angle) + turn * ((1. - std::cos(angle)) / sideways);
        return arc * (pace * seconds / angle);
    }

    static void aim(SentinelState& enemy, const SentinelInput& marked, const GeneratorStats& fitted)
    {
        auto& course = enemy.course;
        auto& bend = enemy.bend;
        const auto& spec = enemy.stats();
        const auto acceleration = ((marked.velocity - course) * 60.).limited(4500.);
        bend = bend + (acceleration - bend) * (1. - std::exp(-TickSeconds / .2));
        course = marked.velocity;
        const double top = 100. * (marked.boosting ? fitted.boost : fitted.speed);
        const Vector offset = marked.position - enemy.position;
        Vector meeting = offset;
        for (int i = 0; i < 6; ++i)
            meeting = offset + drift(enemy, .4 + std::fmin(spec.reach + 12000.,
                std::sqrt(meeting.squared())) / spec.projectileSpeed, top);
        const double length = std::sqrt(meeting.squared());
        if (length > 0.) enemy.direction = meeting * (1. / length);
        if (!--enemy.phaseTicks)
        {
            enemy.phase = LancePhase::Locked;
            enemy.phaseTicks = 24;
            enemy.origin = enemy.position;
            const double span = std::fmin(spec.reach + 12000., length + 7000.);
            enemy.span = spec.attack == AttackKind::Charge ?
                std::fmin(span, chargeRoom(enemy, enemy.direction)) : std::fmax(spec.reach, span);
        }
    }

    bool threatened(std::uint32_t id) const
    {
        for (const auto& other : enemies)
            if (other.target == id && other.aiming()) return true;
        return false;
    }

    // alien_tactics.gd: the Custodian warns for two seconds, holds still
    // and fires three ordinary lasers. Cover or a target change closes it.
    template<class Clear>
    void burst(SentinelState& enemy, const SentinelInput& input, int chosen, Clear& clear)
    {
        const auto& spec = enemy.stats();
        const bool changed = enemy.target != input.id;
        enemy.target = input.id;
        if (!enemy.aiming() && enemy.reload) return;
        const auto line = input.position - enemy.position;
        const double distance = std::sqrt(line.squared());
        if ((enemy.aiming() && changed) || distance < 10. || distance > spec.range ||
            !clear(enemy.position, input.position))
        {
            enemy.phase = LancePhase::Idle;
            enemy.phaseTicks = enemy.shotsLeft = 0;
            return;
        }
        enemy.direction = line * (1. / distance);
        if (!enemy.aiming())
        {
            ++enemy.warningSequence;
            enemy.phase = LancePhase::WindUp;
            enemy.shotsLeft = spec.shots;
            enemy.phaseTicks = enemy.reload = spec.windUp;
            return;
        }
        if (--enemy.phaseTicks) return;
        ++enemy.shots;
        hit(chosen, spec.damage);
        if (--enemy.shotsLeft)
        {
            enemy.phase = LancePhase::Locked;
            ++enemy.warningSequence;
            enemy.phaseTicks = enemy.reload = spec.interval;
        }
        else
        {
            enemy.phase = LancePhase::Idle;
            enemy.reload = spec.cooldown;
        }
    }

    template<class Clear>
    void retaliate(SentinelState& enemy, const SentinelInput* inputs, int chosen, Clear& clear)
    {
        const auto& spec = enemy.stats();
        if (spec.attack == AttackKind::Burst) return burst(enemy, inputs[chosen], chosen, clear);
        if (enemy.phase == LancePhase::Charging) return travelAttack(enemy, inputs, clear);
        if (enemy.travel > 0) travelAttack(enemy, inputs, clear);
        if (enemy.aiming())
        {
            int marked = -1;
            for (int i = 0; i < Capacity; ++i)
                if (pilots[i].id == enemy.target && !pilots[i].respawn && !inputs[i].safe())
                    marked = i;
            if (enemy.phase == LancePhase::Locked)
            {
                if (!--enemy.phaseTicks) launch(enemy, marked >= 0 ? &inputs[marked] : nullptr);
                return;
            }
            if (marked >= 0) return aim(enemy, inputs[marked], pilots[marked].generators);
            // Do not transfer a departed pilot's warning to someone else.
            enemy.phase = LancePhase::Recovery;
            enemy.phaseTicks = 36;
            enemy.lanceCooldown = spec.cooldown;
            return;
        }
        if (enemy.phase == LancePhase::Recovery)
        {
            if (!--enemy.phaseTicks) enemy.phase = LancePhase::Idle;
            return;
        }
        if (pilots[chosen].respawn) return;
        enemy.target = pilots[chosen].id;
        const Vector position = inputs[chosen].position;
        const auto line = position - enemy.position;
        const double distance = std::sqrt(line.squared());
        if (spec.attack != AttackKind::Laser)
            enemy.lanceCooldown -= enemy.lastAttacker ? (distance > spec.range ? 2. : 1.) : .25;
        if (spec.attack != AttackKind::Laser && enemy.lanceCooldown <= 0)
        {
            if ((!enemy.flagship() || distance > spec.range) && distance >= 2500 && distance <= spec.reach - 1500 && !threatened(enemy.target) && !enemy.tactics.sidestep &&
                (spec.attack != AttackKind::Charge || chargeRoom(enemy, line * (1. / distance)) >= 4500.) &&
                clear(enemy.position, position))
            {
                enemy.shotsLeft = spec.shots;
                wind(enemy, inputs[chosen], spec.windUp);
                return;
            }
            enemy.lanceCooldown = 15;
        }
        if (!enemy.reload && enemy.tactics.canFire && distance >= 10 && distance <= spec.range)
        {
            if (!clear(enemy.position, position))
            {
                if (!scripted(enemy) && !enemy.flagship() && !enemy.tactics.sidestep)
                    enemy.tactics.sidestep = 90;
                return;
            }
            enemy.reload = spec.interval * (enemy.limping() ? 2 : 1);
            ++enemy.shots;
            hit(chosen, spec.damage);
        }
    }

    Vector steer(SentinelState& enemy, const SentinelInput& pilot) const
    {
        auto& tactics = enemy.tactics;
        if (enemy.flagship())
        {
            tactics.focus = pilot.id;
            const auto course = enemy.boss.steer(sector, enemy.hull, enemy.shield, pilot.position - enemy.position, pilot.velocity, enemy.commandHull);
            tactics.canFire = enemy.boss.canFire;
            return course;
        }
        if (tactics.focus != pilot.id)
        {
            tactics = {};
            tactics.focus = pilot.id;
            tactics.wing = enemy.id % 2 ? 1. : -1.; // Godot IDs start at zero.
        }
        tactics.clock += TickSeconds;
        // Chargers attacking one pilot take alternating lanes and keep
        // clear of that pilot's nearest guard. Refresh every quarter second.
        if ((enemy.stats().attack == AttackKind::Charge || enemy.home().species == Species::Shardling) &&
            --tactics.formationDue <= 0)
        {
            tactics.formationDue = 15;
            tactics.lane = 0;
            tactics.screen = {};
            double best = 32000. * 32000.;
            int members = 1;
            for (const auto& other : enemies)
            {
                if (other.id == enemy.id || other.respawn || other.tactics.focus != pilot.id) continue;
                if (other.home().species == enemy.home().species)
                {
                    ++members;
                    if (other.id < enemy.id)
                    {
                        if (!tactics.lane) tactics.clock = other.tactics.clock;
                        ++tactics.lane;
                    }
                }
                else
                {
                    const auto delta = other.position - enemy.position;
                    if (delta.squared() >= best) continue;
                    best = delta.squared();
                    tactics.screen = delta;
                }
            }
            tactics.wing = members > 1 ? (tactics.lane % 2 ? -1. : 1.) : (enemy.id % 2 ? 1. : -1.);
        }
        return tactics.steer(enemy.home(), enemy.position, pilot.position - enemy.position, pilot.velocity,
            enemy.reload, patrolTime);
    }

    void fly(SentinelState& enemy, const SentinelInput* chosen, Field field, Vector course) const
    {
        const auto& spec = enemy.stats();
        if (enemy.aiming() || enemy.phase == LancePhase::Charging)
        {
            enemy.velocity = {};
            enemy.facing = enemy.direction;
            return;
        }
        const double time = patrolTime + enemy.id;
        const auto home = enemy.home().position;
        Vector destination = home + Vector{0., 1800. * std::sin(time * .22), 800. * std::sin(time * .35)};
        double speed = spec.speed;
        if (enemy.returnTicks)
        {
            destination = home;
            speed = spec.pursuit;
        }
        else if (chosen)
        {
            const auto offset = chosen->position - enemy.position;
            const double distance = std::sqrt(offset.squared());
            if (enemy.memory && distance > spec.range * .9) speed = spec.pursuit;
            if (enemy.limping()) speed *= .5;
            const double leash = spec.leash * (enemy.memory ? 2. : 1.) - speed * speed / 4400. - 200.;
            const auto goal = scripted(enemy) ? chosen->position - offset.limited(spec.range * .55) : enemy.position + course;
            destination = home + (goal - home).limited(leash);
        }
        if (enemy.raider)
        {
            if (enemy.base.species == Species::ShieldDrone) destination = home;
            else if (chosen) destination = enemy.emitter + (destination - enemy.emitter).limited(Assault::Tether);
        }
        const auto line = (chosen ? chosen->position : destination) - enemy.position;
        if (line.squared() > 1.) enemy.facing = line * (1. / std::sqrt(line.squared()));
        if (chosen && enemy.flagship() && enemy.boss.aim.squared()) enemy.facing = enemy.boss.aim;
        const auto desired = (destination - enemy.position).limited(speed);
        enemy.velocity = enemy.velocity + (desired - enemy.velocity).limited(2200. * TickSeconds);
        const auto previous = enemy.position;
        field.move(enemy.position, enemy.velocity);
        if (enemy.raider && (enemy.position - Outpost01).squared() < Assault::Clearance * Assault::Clearance)
        {
            // Slide around the launch corridor when switching to another emitter.
            const auto normal = GalaxyGates::Boss::normalized(previous - Outpost01);
            auto tangent = desired - normal * desired.dot(normal);
            if (tangent.squared() < 1.) tangent = attackRight(normal);
            enemy.position = previous;
            enemy.velocity = GalaxyGates::Boss::normalized(tangent) * speed;
            field.move(enemy.position, enemy.velocity);
            if ((enemy.position - Outpost01).squared() < Assault::Clearance * Assault::Clearance)
                enemy.position = previous;
        }
    }
};
}
