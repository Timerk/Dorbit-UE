#pragma once

#include "MapOneContacts.h"
#include "Cargo.h"
#include "Armory.h"
#include "Research.h"
#include "RepairKit.h"
#include "Generators.h"
#include "LaserBay.h"
#include <algorithm>
#include <array>
#include <random>

// Map One contacts, 60 authority steps per second. Positions in cm.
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

struct Bolt
{
    Vector position{}, direction{};
    double remaining = 0.;
};

struct SentinelState
{
    std::uint32_t id, life = 1, target = 0;
    const ContactHome& home() const { return MapOneContacts[id - 1]; }
    const ContactStats& stats() const { return home().stats(); }
    std::uint32_t mask() const { return 1u << (id - 1); }
    Vector position, velocity{}, facing{-1, 0, 0};
    double shield, hull;
    int respawn = 0, reload = 0, shieldDelay = 0, memory = 0, rest = 0;
    std::uint32_t lastAttacker = 0;
    LancePhase phase = LancePhase::Idle;
    int phaseTicks = 0;
    double lanceCooldown = 90.;
    Vector course{}, bend{}, origin{}, direction{};
    double travel = 0.; // Committed distance, then furthest remaining bolt.
    std::array<Bolt, 3> bolts{};
    std::array<std::uint32_t, Capacity> victims{};
    bool chargeHit = false;
    std::uint32_t shots = 0, launches = 0;

    explicit SentinelState(std::uint32_t number) : id(number), position(home().position),
        shield(stats().shield), hull(stats().hull) {}

    bool aiming() const { return phase == LancePhase::WindUp || phase == LancePhase::Locked; }
};

// Owner-only inventory and reward totals. Copy public health/life separately
// for remote pilots. Counters survive snapshots that skip intermediate steps.
struct SentinelPilot
{
    std::uint32_t id = 0, life = 0;
    double shield = 1000, hull = 116000;
    int respawn = 0, reload = 0, shieldDelay = 0;
    int exposure = 0; // Continuous ticks outside the sector, authority only.
    int lasers = 4, rounds = 100, multiplier = 2; // Trial fitting, four Tern I and Pulse II.
    // Account pilots cache the fitted per-volley total. Bare gallery pilots
    // use the prototype Tern I fitting and count supplied to bind().
    double fittedDamage = 0.;
    LaserBay bay{};
    ResourceBoosts boosts{};
    GeneratorStats baseStats{};
    Volley volley = Volley::Idle;
    std::uint32_t shots = 0, kills = 0, credits = 0;
    int share = 0;
    Vector position{};
    Cargo cargo{};
    SentinelHunt hunt{};
    std::uint32_t points = 0;
    std::uint32_t contributed = 0; // One bit per active contact life, cleared on rebind or dock.
    std::array<int, ContactCount> shares{};
    std::uint32_t shotTarget = 0, hitTarget = 0;
    std::array<std::uint32_t, 3> pulse{};
    RocketWeapons rockets{};
    Research skills{};
    RepairKit kit{};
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
        if (docked || firing || locked || respawn || !kit.model || hull >= skills.hull())
        {
            requested = repairing = false;
            return;
        }
        repairing = requested || kit.automatic();
        if (!repairing) return;
        hull = std::fmin(skills.hull(), hull + TickSeconds * skills.hull() / kit.seconds(skills.bonus(Skill::Repairs)));
        if (hull == skills.hull()) requested = repairing = false;
    }
    std::uint32_t handledPress = 0, hits = 0, missed = 0;
    RocketResult rocketResult = RocketResult::Idle;
    bool launched = false;
};

struct SentinelBox
{
    Vector position{};
    Cargo cargo{};
    int ticks = 0;
    std::uint32_t source = 1;
};

class SentinelRules
{
public:
    std::array<SentinelState, ContactCount> enemies{
        SentinelState(1), SentinelState(2), SentinelState(3), SentinelState(4), SentinelState(5)};
    SentinelPilot pilots[Capacity]{};
    std::array<SentinelBox, 64> boxes{}; // Oldest first, zero ticks marks an unused entry.

    // The authority chooses a seed once per session. A copied fight replays the same rolls.
    void seed(std::uint32_t value) { random.seed(value); }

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

    // Advance even with no pilots. The caller handles movement, input expiry
    // and returning rescued pilots to their berth when pilot.life increments.
    template<class Clear>
    void step(const SentinelInput (&sampled)[Capacity], Clear&& clear, Field field = {}, bool gallery = false)
    {
        SentinelInput inputs[Capacity];
        std::copy_n(sampled, Capacity, inputs);
        for (int i = 0; i < Capacity; ++i)
            if (inputs[i].id != pilots[i].id) bind(i, inputs[i].id);
        // A pilot finishing rescue still has the wreck's position in this tick's input.
        tickBoxes(inputs);
        for (int i = 0; i < Capacity; ++i)
        {
            auto& pilot = pilots[i];
            pilot.launched = false;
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
                    pilot.hull = pilot.skills.hull();
                    pilot.shield = pilot.generators.shield;
                    pilot.reload = pilot.shieldDelay = 0;
                }
                continue;
            }
            if (pilot.reload) --pilot.reload;
            recover(pilot.shield, pilot.generators.shield, pilot.shieldDelay, pilot.generators.regenBonus);
            // sector.gd integrates a linear rate over this tick, starting
            // at 1% of max hull per second and adding 0.5% each second.
            if (inputs[i].docked || (inputs[i].position - MapOneOrigin).squared() <= MapOneRadius * MapOneRadius)
                pilot.exposure = 0;
            else
            {
                const double midpoint = (pilot.exposure + .5) * TickSeconds;
                ++pilot.exposure;
                hit(i, pilot.skills.hull() * (.01 + .005 * midpoint) * TickSeconds);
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
            if (enemy.reload) --enemy.reload;
            recover(enemy.shield, enemy.stats().shield, enemy.shieldDelay);
            if (enemy.memory) --enemy.memory;
            if (enemy.target && nearest(enemy, inputs, gallery) < 0) reset(enemy, false);
        }
        for (int i = 0; i < Capacity; ++i)
            if (pilots[i].id) tickRockets(pilots[i], inputs[i]);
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
            auto& reserve = pilot.boosts.groups[LaserBoost];
            const double damage = reserve.remaining ? pilot.bay.damage(pilot.skills.bonus(Skill::Targeting), pilot.boosts) :
                pilot.fittedDamage > 0. ? pilot.fittedDamage : double(TernDamage) * pilot.lasers;
            reserve.consume(pilot.lasers);
            strike(*locked, pilot, damage * (type ? int(type + 1) : pilot.multiplier));
        }
        for (auto& enemy : enemies)
        {
            if (enemy.respawn) continue;
            const int chosen = nearest(enemy, inputs, gallery);
            if (chosen < 0)
            {
                if (enemy.rest && !--enemy.rest) enemy.hull = enemy.stats().hull;
            }
            else
            {
                enemy.rest = 1800;
                retaliate(enemy, inputs, chosen, clear);
            }
            if (enemy.id != 1) fly(enemy, chosen >= 0 ? &inputs[chosen] : nullptr, field);
        }
        for (auto& enemy : enemies)
            if ((waiting & enemy.mask()) && !--enemy.respawn) reset(enemy, true);
        patrolTime += TickSeconds;
    }

private:
    std::mt19937 random;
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
                if (!pilot.id || pilot.respawn || inputs[i].docked || cargoUnits(pilot.cargo) >= pilot.skills.hold())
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
            const auto capacity = first->skills.hold();
            collectCargo(first->cargo, box.cargo, capacity);
            const auto bonus = first->skills.bonus(Skill::Salvage);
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
                room -= taken;
            }
        }
        box = {};
    }

    void tickBoxes(const SentinelInput* inputs)
    {
        // resource_loot.gd checks pickup every 0.2 s, and keeps time while empty.
        if (collectClock < 12) ++collectClock;
        const bool pickup = collectClock == 12;
        std::size_t next = 0;
        for (auto& box : boxes)
        {
            if (!box.ticks) continue;
            if (!--box.ticks) box = {};
            else if (pickup)
            {
                collectClock = 0;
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
        if (enemy.respawn || pilot.respawn) return Volley::Unavailable;
        if (input.life != pilot.life || input.encounter != enemy.life) return Volley::Stale;
        if (pilot.reload) return Volley::Reload;
        if (input.safe()) return Volley::Protection;
        if (input.driving) return Volley::Cruise;
        if (pilot.lasers < 1 || pilot.lasers > int(WaymarkSlots) || pilot.multiplier < 1)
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
            if ((enemy.id == 1 || gallery) && !(pilot.contributed & enemy.mask())) continue;
            const double d2 = (inputs[i].position - enemy.position).squared();
            if (d2 < best)
            {
                best = d2;
                chosen = i;
            }
            if (enemy.memory && pilot.id == enemy.lastAttacker && d2 < 4. * spec.leash * spec.leash)
                fallback = i;
        }
        return chosen >= 0 ? chosen : fallback;
    }

    void reset(SentinelState& enemy, bool respawn)
    {
        const auto old = enemy;
        enemy = SentinelState(old.id);
        enemy.life = old.life + 1;
        if (!respawn || old.id == 1) enemy.position = old.position;
        if (!respawn)
        {
            enemy.shield = old.shield;
            enemy.hull = old.hull;
            enemy.shieldDelay = old.shieldDelay;
            enemy.reload = old.reload;
            enemy.rest = old.rest;
        }
        for (auto& pilot : pilots)
        {
            pilot.contributed &= ~enemy.mask();
            pilot.shares[enemy.id - 1] = 0;
        }
    }

    void strike(SentinelState& enemy, SentinelPilot& pilot, double amount)
    {
        pilot.contributed |= enemy.mask();
        enemy.lastAttacker = pilot.id;
        enemy.memory = 300;
        damage(enemy.shield, enemy.hull, enemy.shieldDelay, amount, .8);
        if (enemy.hull == 0) award(enemy);
    }

    void tickRockets(SentinelPilot& pilot, const SentinelInput& input)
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
            if (!enemy || enemy->respawn || enemy->life != life) return false;
            position = enemy->position;
            return true;
        }, [&](const RocketResolution& event)
        {
            if (event.hit)
            {
                ++pilot.hits;
                pilot.hitTarget = event.target;
                strike(*contact(event.target), pilot, event.damage);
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
        if (enemy && !enemy->respawn && input.rocketLife == enemy->life)
        {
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
        if (pilot.launched) reserve.consume(reserve.remaining - rack.boosted);
    }

    void award(SentinelState& enemy)
    {
        enemy.respawn = enemy.stats().respawn;
        enemy.phase = LancePhase::Idle;
        enemy.phaseTicks = 0;
        enemy.travel = 0;
        enemy.target = 0;
        enemy.bolts = {};
        dropBox(enemy);
        // All connected contributors, including those awaiting rescue. Rank
        // by peer ID, independent of slot order or which shot was lethal.
        for (auto& pilot : pilots)
        {
            if (!(pilot.contributed & enemy.mask())) continue;
            int count = 0, rank = 0;
            for (const auto& other : pilots)
            {
                if (!(other.contributed & enemy.mask())) continue;
                ++count;
                if (other.id < pilot.id) ++rank;
            }
            const int pool = enemy.stats().reward;
            pilot.share = pool / count + (rank < pool % count);
            pilot.share += int(std::uint32_t(pilot.share) * pilot.skills.bonus(Skill::Bounty) / 100);
            pilot.shares[enemy.id - 1] = pilot.share;
            const auto share = static_cast<std::uint32_t>(pilot.share);
            pilot.credits = pilot.credits > ProfileLimit - share ? ProfileLimit : pilot.credits + share;
            ++pilot.kills;
            if (enemy.home().species == Species::Sentinel && pilot.hunt.progress < pilot.hunt.required) ++pilot.hunt.progress;
            pilot.hunt.settle(pilot.credits, pilot.points);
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
            pilot.credits = pilot.credits > 10 ? pilot.credits - 10 : 0;
            pilot.hunt.settle(pilot.credits, pilot.points);
        }
    }

    // A fan shares one victim list. A charging Scout keeps moving after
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
            if (!clear(start, end))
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
                enemy.victims[victim] = pilots[victim].id;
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

    static void launch(SentinelState& enemy)
    {
        enemy.phase = enemy.home().species == Species::Scout ? LancePhase::Charging : LancePhase::Recovery;
        enemy.phaseTicks = 36;
        enemy.lanceCooldown = enemy.stats().cooldown;
        enemy.victims = {};
        enemy.chargeHit = false;
        enemy.bolts[0] = {enemy.origin, enemy.direction, enemy.travel};
        if (enemy.home().species == Species::Heavy)
        {
            const auto aim = enemy.direction;
            auto side = std::abs(aim.z) < .97 ? Vector{-aim.y, aim.x, 0} : Vector{0, -aim.z, aim.y};
            side = side * (std::sin(.12) / std::sqrt(side.squared()));
            enemy.bolts[1] = {enemy.origin, aim * std::cos(.12) + side, enemy.travel};
            enemy.bolts[2] = {enemy.origin, aim * std::cos(.12) - side, enemy.travel};
        }
        ++enemy.launches;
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
            enemy.travel = enemy.home().species == Species::Scout ?
                std::fmin(span, chargeRoom(enemy, enemy.direction)) : std::fmax(spec.reach, span);
        }
    }

    bool threatened(std::uint32_t id) const
    {
        for (const auto& other : enemies)
            if (other.target == id && other.aiming()) return true;
        return false;
    }

    template<class Clear>
    void retaliate(SentinelState& enemy, const SentinelInput* inputs, int chosen, Clear& clear)
    {
        const auto& spec = enemy.stats();
        if (enemy.phase == LancePhase::WindUp)
        {
            for (int i = 0; i < Capacity; ++i)
                if (pilots[i].id == enemy.target && !pilots[i].respawn && !inputs[i].safe())
                    return aim(enemy, inputs[i], pilots[i].generators);
            // Do not transfer a departed pilot's warning to someone else.
            enemy.phase = LancePhase::Recovery;
            enemy.phaseTicks = 36;
            enemy.lanceCooldown = spec.cooldown;
            return;
        }
        if (enemy.phase == LancePhase::Locked)
        {
            if (!--enemy.phaseTicks) launch(enemy);
            return;
        }
        if (enemy.phase == LancePhase::Charging) return travelAttack(enemy, inputs, clear);
        if (enemy.travel > 0) travelAttack(enemy, inputs, clear);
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
        enemy.lanceCooldown -= enemy.lastAttacker ? (distance > spec.range ? 2. : 1.) : .25;
        if (enemy.lanceCooldown <= 0)
        {
            if (distance >= 2500 && distance <= spec.reach - 1500 && !threatened(enemy.target) &&
                (enemy.home().species != Species::Scout || chargeRoom(enemy, line * (1. / distance)) >= 4500.) &&
                clear(enemy.position, position))
            {
                enemy.phase = LancePhase::WindUp;
                enemy.phaseTicks = spec.windUp;
                enemy.course = inputs[chosen].velocity;
                enemy.bend = {};
                enemy.direction = line * (1. / distance);
                return;
            }
            enemy.lanceCooldown = 15;
        }
        if (!enemy.reload && distance >= 10 && distance <= spec.range && clear(enemy.position, position))
        {
            enemy.reload = spec.interval;
            ++enemy.shots;
            hit(chosen, spec.damage);
        }
    }

    // Fixed patrols use the original map homes. Approach to weapons range,
    // brake for a telegraph and fly back to patrol when the pilot disengages.
    void fly(SentinelState& enemy, const SentinelInput* chosen, Field field) const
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
        if (chosen)
        {
            const auto offset = chosen->position - enemy.position;
            const double distance = std::sqrt(offset.squared());
            if (enemy.memory && distance > spec.range * .9) speed = spec.pursuit;
            const double leash = spec.leash * (enemy.memory ? 2. : 1.) - speed * speed / 4400. - 200.;
            destination = home + (chosen->position - offset.limited(spec.range * .55) - home).limited(leash);
        }
        const auto line = (chosen ? chosen->position : destination) - enemy.position;
        if (line.squared() > 1.) enemy.facing = line * (1. / std::sqrt(line.squared()));
        const auto desired = (destination - enemy.position).limited(speed);
        enemy.velocity = enemy.velocity + (desired - enemy.velocity).limited(2200. * TickSeconds);
        field.move(enemy.position, enemy.velocity);
    }
};
}
