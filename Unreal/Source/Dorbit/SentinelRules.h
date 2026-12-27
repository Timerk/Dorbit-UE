#pragma once

#include "FlightCore.h"
#include "Cargo.h"
#include "Armory.h"
#include "Research.h"
#include "RepairKit.h"
#include "Generators.h"
#include <algorithm>
#include <array>
#include <random>

// Map One opening encounter, 60 authority steps per second. Positions in cm.
// Balance from Dorbit 8f50b76e (ship, alien, alien_attacks, session_combat).
namespace DorbitFlight
{
struct SentinelInput
{
    // Stable authority slots and unique active IDs. Only the fire intent and
    // its two life numbers come from the client. Never trust a client pose.
    std::uint32_t id = 0;
    Vector position{}, forward{1, 0, 0};
    bool fire = false;
    std::uint32_t encounter = 0, life = 0;
    bool docked = false, driving = false, protectedZone = false;
    std::uint32_t pulse = 0, weapon = 0, press = 0;
    Vector velocity{}; // Authoritative movement after simulate(), in cm/s.
    bool boosting = false;
    bool safe() const { return docked || protectedZone; }
};

enum class Volley : std::uint32_t
{
    Idle, Stale, Unavailable, Reload, Cruise, Protection, Unfitted, Range, TooClose, Arc, Blocked, Ammo, Fired
};

enum class LancePhase : std::uint32_t { Idle, WindUp, Locked, Recovery };

struct SentinelState
{
    Vector position{7150, -1150, 300};
    std::uint32_t life = 1, target = 0;
    double shield = 2000, hull = 4000;
    int respawn = 0, reload = 0;
    LancePhase phase = LancePhase::Idle;
    int phaseTicks = 0, lanceCooldown = 90;
    Vector origin{}, direction{}, bolt{};
    double travel = 0; // At lock, committed length. After launch, distance remaining.
    std::uint32_t shots = 0, launches = 0;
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
    Volley volley = Volley::Idle;
    std::uint32_t shots = 0, kills = 0, credits = 0;
    int share = 0;
    Cargo cargo{};
    SentinelHunt hunt{};
    std::uint32_t points = 0;
    bool contributed = false;
    std::array<std::uint32_t, 3> pulse{};
    RocketWeapons rockets{};
    Research skills{};
    RepairKit kit{};
    GeneratorStats generators = Generators{}.stats();
    bool requested = false, repairing = false;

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
};

class SentinelRules
{
public:
    SentinelState enemy;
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
    void step(const SentinelInput (&sampled)[Capacity], Clear&& clear)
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
            pilot.volley = inputs[i].fire && (pilot.respawn || enemy.respawn)
                ? Volley::Unavailable : Volley::Idle;
            if (!pilot.id) continue;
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

        const bool waiting = enemy.respawn != 0;
        if (!waiting)
        {
            if (enemy.reload) --enemy.reload;
            recover(enemy.shield, 2000, enemyDelay);
            if (memory) --memory;
            // Retreat precedes fire so a stale killing shot cannot claim a new life.
            if (enemy.target && nearest(inputs) < 0) reset(false);
        }
        for (int i = 0; i < Capacity; ++i)
            if (pilots[i].id) tickRockets(pilots[i], inputs[i]);
        if (waiting && !--enemy.respawn) reset(true);
        if (waiting || enemy.respawn) return;
        for (int i = 0; i < Capacity; ++i)
        {
            if (!inputs[i].id || !inputs[i].fire) continue;
            auto& pilot = pilots[i];
            pilot.volley = gate(inputs[i], pilot, clear);
            if (pilot.volley != Volley::Fired) continue;
            const auto type = inputs[i].pulse;
            if (type) pilot.pulse[type - 1] -= pilot.lasers;
            else pilot.rounds -= pilot.lasers;
            pilot.reload = 26; // ceil(0.42 s * 60), as in Godot's fixed step.
            ++pilot.shots;
            const double damage = pilot.fittedDamage > 0. ? pilot.fittedDamage : double(TernDamage) * pilot.lasers;
            strike(pilot, damage * (type ? int(type + 1) : pilot.multiplier));
        }
        if (enemy.respawn) return;
        const int chosen = nearest(inputs);
        if (chosen < 0)
        {
            if (rest && !--rest) enemy.hull = 4000;
            return;
        }
        rest = 1800;
        retaliate(inputs, chosen, clear);
    }

private:
    std::mt19937 random;
    int collectClock = 0;
    int enemyDelay = 0;
    int memory = 0, rest = 0;
    std::uint32_t lastAttacker = 0;
    Vector course{}, bend{};

    void dropBox()
    {
        auto slot = std::find_if(boxes.begin(), boxes.end(), [](const SentinelBox& b) { return !b.ticks; });
        if (slot == boxes.end())
            slot = std::move(boxes.begin() + 1, boxes.end(), boxes.begin());
        const auto cargo = rollSentinel([this](std::uint32_t low, std::uint32_t high)
        {
            // Same unbiased inclusive rolls across standard library implementations.
            const auto width = high - low + 1;
            const auto limit = (std::uint64_t{1} << 32) / width * width;
            auto value = random();
            while (value >= limit) value = random();
            return low + std::uint32_t(value % width);
        });
        *slot = {enemy.position, cargo, 180 * 60};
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
    Volley gate(const SentinelInput& input, const SentinelPilot& pilot, Clear& clear) const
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

    // The opening guard stays on station. Only contributors draw aggro, so
    // the launch pad is safe until somebody engages it.
    int nearest(const SentinelInput* inputs) const
    {
        int chosen = -1, fallback = -1;
        double best = 25000. * 25000.;
        for (int i = 0; i < Capacity; ++i)
        {
            const auto& pilot = pilots[i];
            if (!pilot.contributed || pilot.respawn || inputs[i].safe()) continue;
            const double d2 = (inputs[i].position - enemy.position).squared();
            if (d2 < best)
            {
                best = d2;
                chosen = i;
            }
            if (memory && pilot.id == lastAttacker && d2 < 69000. * 69000.) fallback = i;
        }
        return chosen >= 0 ? chosen : fallback;
    }

    void reset(bool respawn)
    {
        const auto old = enemy;
        enemy = SentinelState{};
        enemy.position = old.position;
        enemy.life = old.life + 1;
        if (respawn) enemyDelay = 0;
        else
        {
            enemy.shield = old.shield;
            enemy.hull = old.hull;
            enemy.reload = old.reload;
        }
        for (auto& pilot : pilots) pilot.contributed = false;
        lastAttacker = 0;
        memory = 0;
    }

    void strike(SentinelPilot& pilot, double amount)
    {
        pilot.contributed = true;
        lastAttacker = pilot.id;
        memory = 300;
        damage(enemy.shield, enemy.hull, enemyDelay, amount, .8);
        if (enemy.hull == 0) award();
    }

    void tickRockets(SentinelPilot& pilot, const SentinelInput& input)
    {
        RocketFrame frame;
        frame.position = input.position;
        frame.forward = input.forward;
        frame.life = pilot.life;
        frame.target = 1;
        frame.encounter = enemy.life;
        frame.targetPosition = enemy.position;
        frame.available = !enemy.respawn;
        frame.alive = !pilot.respawn;
        frame.docked = input.docked;
        frame.driving = input.driving;
        frame.protectedZone = input.protectedZone;
        auto& rack = pilot.rockets;
        rack.tick(frame, [&](const RocketResolution& event)
        {
            if (event.hit)
            {
                ++pilot.hits;
                strike(pilot, event.damage);
            }
            else ++pilot.missed;
            return !enemy.respawn;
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
        if (input.encounter != enemy.life || enemy.respawn) frame.target = 0;
        rack.select(input.weapon - 1);
        pilot.rocketResult = input.weapon <= 4 ? rack.fireSingle(frame, random) : rack.activate(frame, random);
        pilot.launched = pilot.rocketResult == RocketResult::Fired;
    }

    void award()
    {
        enemy.respawn = 720;
        enemy.phase = LancePhase::Idle;
        enemy.phaseTicks = 0;
        enemy.travel = 0;
        enemy.target = 0;
        dropBox();
        // All connected contributors, including those awaiting rescue. Rank
        // by peer ID, independent of slot order or which shot was lethal.
        for (auto& pilot : pilots)
        {
            pilot.share = 0;
            if (!pilot.contributed) continue;
            int count = 0, rank = 0;
            for (const auto& other : pilots)
            {
                if (!other.contributed) continue;
                ++count;
                if (other.id < pilot.id) ++rank;
            }
            pilot.share = 1500 / count + (rank < 1500 % count);
            pilot.share += int(std::uint32_t(pilot.share) * pilot.skills.bonus(Skill::Bounty) / 100);
            const auto share = static_cast<std::uint32_t>(pilot.share);
            pilot.credits = pilot.credits > ProfileLimit - share ? ProfileLimit : pilot.credits + share;
            ++pilot.kills;
            if (pilot.hunt.progress < pilot.hunt.required) ++pilot.hunt.progress;
            pilot.hunt.settle(pilot.credits, pilot.points);
        }
        for (auto& pilot : pilots) pilot.contributed = false;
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

    // Sweep each 1/60 s segment. The first pilot in the path takes one hit,
    // even if the marked pilot dodged. Solid geometry stops the bolt.
    template<class Clear>
    void flyBolt(const SentinelInput* inputs, Clear& clear)
    {
        const double travel = std::fmin(enemy.travel, 34000. / 60.);
        const Vector start = enemy.bolt;
        enemy.bolt = start + enemy.direction * travel;
        enemy.travel -= travel;
        if (!clear(start, enemy.bolt))
        {
            enemy.travel = 0;
            return;
        }
        int victim = -1;
        double nearestAlong = travel + 1.;
        for (int i = 0; i < Capacity; ++i)
        {
            if (!pilots[i].id || pilots[i].respawn || inputs[i].safe()) continue;
            const Vector delta = inputs[i].position - start;
            const double along = std::fmax(0., std::fmin(travel, delta.dot(enemy.direction)));
            if (along < nearestAlong && (delta - enemy.direction * along).squared() <= 700. * 700.
                && clear(start, inputs[i].position))
            {
                victim = i;
                nearestAlong = along;
            }
        }
        if (victim >= 0)
        {
            enemy.travel = 0;
            hit(victim, 25000);
        }
    }

    // alien_attacks.gd drift: continue the observed turn for at most a
    // quarter circle and extrapolate a change of pace for half a second.
    Vector drift(double seconds, double top) const
    {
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

    void aim(const SentinelInput& marked, const GeneratorStats& fitted)
    {
        const auto acceleration = ((marked.velocity - course) * 60.).limited(4500.);
        bend = bend + (acceleration - bend) * (1. - std::exp(-TickSeconds / .2));
        course = marked.velocity;
        const double top = 100. * (marked.boosting ? fitted.boost : fitted.speed);
        const Vector offset = marked.position - enemy.position;
        Vector meeting = offset;
        for (int i = 0; i < 6; ++i)
            meeting = offset + drift(.4 + std::fmin(46500., std::sqrt(meeting.squared())) / 34000., top);
        const double length = std::sqrt(meeting.squared());
        if (length > 0.) enemy.direction = meeting * (1. / length);
        if (!--enemy.phaseTicks)
        {
            enemy.phase = LancePhase::Locked;
            enemy.phaseTicks = 24;
            enemy.origin = enemy.position;
            enemy.travel = std::fmax(34500., std::fmin(46500., length + 7000.));
        }
    }

    template<class Clear>
    void retaliate(const SentinelInput* inputs, int chosen, Clear& clear)
    {
        if (enemy.phase == LancePhase::WindUp)
        {
            for (int i = 0; i < Capacity; ++i)
                if (pilots[i].id == enemy.target && !pilots[i].respawn && !inputs[i].safe())
                    return aim(inputs[i], pilots[i].generators);
            // Do not transfer a departed pilot's warning to someone else.
            enemy.phase = LancePhase::Recovery;
            enemy.phaseTicks = 36;
            enemy.lanceCooldown = 330;
            return;
        }
        if (enemy.phase == LancePhase::Locked)
        {
            if (!--enemy.phaseTicks)
            {
                enemy.phase = LancePhase::Recovery;
                enemy.phaseTicks = 36;
                enemy.lanceCooldown = 330;
                enemy.bolt = enemy.origin;
                ++enemy.launches;
            }
            return;
        }
        if (enemy.travel > 0) flyBolt(inputs, clear);
        if (enemy.phase == LancePhase::Recovery)
        {
            if (!--enemy.phaseTicks) enemy.phase = LancePhase::Idle;
            return;
        }
        if (pilots[chosen].respawn) return;
        enemy.target = pilots[chosen].id;
        const Vector position = inputs[chosen].position;
        const double distance = std::sqrt((position - enemy.position).squared());
        enemy.lanceCooldown -= distance > 23500 ? 2 : 1;
        if (enemy.lanceCooldown <= 0)
        {
            if (distance >= 2500 && distance <= 33000 && clear(enemy.position, position))
            {
                enemy.phase = LancePhase::WindUp;
                enemy.phaseTicks = 60;
                course = inputs[chosen].velocity;
                bend = {};
                enemy.direction = (position - enemy.position) * (1. / distance);
                return;
            }
            enemy.lanceCooldown = 15;
        }
        if (!enemy.reload && distance >= 10 && distance <= 23500 && clear(enemy.position, position))
        {
            enemy.reload = 45;
            ++enemy.shots;
            hit(chosen, 5000);
        }
    }
};
}
