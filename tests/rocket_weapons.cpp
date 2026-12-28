#include "../Unreal/Source/Dorbit/RocketWeapons.h"
#include <cstdio>
#include <cstdlib>
#include <type_traits>

using namespace DorbitFlight;

static_assert(std::is_trivially_copyable_v<RocketWeapons>);
static_assert(std::is_trivially_copyable_v<RocketAmmo>);

#define REQUIRE(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "rocket_weapons.cpp:%d failed %s\n", __LINE__, #condition); \
    std::exit(1); } } while (false)

namespace
{
using Result = RocketResult;

struct Flight
{
    RocketWeapons weapons;
    RocketFrame frame;
    std::mt19937 random{0};
    std::array<RocketResolution, 20> events{};
    std::size_t resolved = 0;
    bool lethal = false;

    Flight()
    {
        frame.target = 7;
        frame.encounter = 9;
        frame.targetPosition = {7000, 0, 0};
    }

    Result fire() { return weapons.fireSingle(frame, random); }
    Result activate() { return weapons.activate(frame, random); }
    void advance(int ticks = 1)
    {
        for (int i = 0; i < ticks; ++i)
            weapons.tick(frame, [this](unsigned id, unsigned life, Vector& position)
            {
                position = frame.targetPosition;
                return frame.available && frame.map == frame.targetMap && frame.target == id && frame.encounter == life;
            }, [this](const RocketResolution& event)
            {
                REQUIRE(resolved < events.size());
                events[resolved++] = event;
                if (lethal && event.hit) frame.available = false;
            });
    }
};

void singleRounds()
{
    constexpr RocketAmmo prices{10000, 50000, 50000, 70000, 150000, 250000};
    constexpr double damages[]{1000, 2000, 4000, 6000};
    constexpr double speeds[]{15000, 17000, 19000, 19000};
    constexpr double accuracy[]{.70, .80, .90, .65};
    for (std::uint32_t kind = 0; kind < prices.size(); ++kind)
    {
        REQUIRE(RocketCatalog[kind].price == prices[kind]);
        if (kind >= 4) continue;
        Flight f;
        auto& w = f.weapons;
        REQUIRE(w.select(kind));
        w.ammo[kind] = 2;
        f.frame.targetPosition.x = kind < 2 ? 31000 : 33500;
        ++f.frame.targetPosition.x;
        REQUIRE(f.fire() == Result::Range);
        --f.frame.targetPosition.x;
        REQUIRE(f.fire() == Result::Fired);
        REQUIRE(w.singleCooldown == 120 && w.ammo[kind] == 1 && w.pendingCount == 1);
        const auto shot = w.pending[0];
        REQUIRE(shot.kind == kind && shot.hit && shot.position.x == 300);
        REQUIRE(RocketCatalog[kind].accuracy == accuracy[kind]);
        REQUIRE(shot.damage >= damages[kind] * .8 && shot.damage <= damages[kind]);
        REQUIRE(w.select((kind + 1) % 4));
        f.frame.targetPosition.x = 7000;
        f.advance();
        REQUIRE(std::abs(w.pending[0].position.x - 300. - speeds[kind] / 60.) < 1e-8);
        REQUIRE(!f.resolved);
        f.advance(118);
        REQUIRE(f.resolved == 1 && f.events[0].hit && f.events[0].damage == shot.damage);
        REQUIRE(f.events[0].kind == kind && f.events[0].id == shot.id);
        REQUIRE(f.fire() == Result::SingleCooldown);
        f.advance();
        REQUIRE(w.select(kind));
        f.random.seed(4); // First draw exceeds .96.
        REQUIRE(f.fire() == Result::Fired && !w.ammo[kind]);
        f.advance(120);
        REQUIRE(f.resolved == 2 && !f.events[1].hit && !f.events[1].damage);
        REQUIRE(f.events[1].position.x == 7000 && f.fire() == Result::NoSingleAmmo);
    }
}

void rejected()
{
    Flight f;
    auto& w = f.weapons;
    REQUIRE(w.ammo == StarterRockets && w.ammo[0] == 100 && !w.capacity);
    REQUIRE(!w.select(6) && !w.available(6) && !w.equip(6));
    REQUIRE(f.activate() == Result::Unfitted);
    REQUIRE(w.equip(3) && f.activate() == Result::NoLauncherAmmo);
    f.frame.docked = true;
    REQUIRE(f.activate() == Result::Unavailable && f.fire() == Result::InvalidTarget);
    f.frame.docked = false;
    f.frame.driving = true;
    REQUIRE(f.fire() == Result::Cruise);
    f.frame.driving = false;
    f.frame.protectedZone = true;
    REQUIRE(f.fire() == Result::Protection);
    f.frame.protectedZone = false;
    f.frame.available = false;
    REQUIRE(f.fire() == Result::Returning);
    f.frame.available = true;
    f.frame.targetMap = 1;
    REQUIRE(f.fire() == Result::InvalidTarget);
    f.frame.targetMap = 0;
    f.frame.target = 0;
    REQUIRE(f.fire() == Result::InvalidTarget);
    REQUIRE(w.ammo == StarterRockets && !w.singleCooldown && !w.launcherCooldown && !w.pendingCount);
    REQUIRE(f.random == std::mt19937{0});
}

void loading()
{
    Flight f;
    auto& w = f.weapons;
    w.ammo[4] = 2;
    w.ammo[5] = 5;
    const auto inventory = w.ammo;
    REQUIRE(w.equip(3));
    f.frame.target = 0;
    REQUIRE(f.activate() == Result::Loading);
    f.advance(59);
    REQUIRE(!w.loaded && w.loadClock == 1 && f.activate() == Result::Loading);
    f.advance();
    REQUIRE(w.loaded == 1 && w.loading && w.available(4) == 1 && w.ammo == inventory);
    REQUIRE(f.activate() == Result::InvalidTarget && w.loaded == 1);
    REQUIRE(w.select(4) && w.equip(3) && w.select(2) && w.loaded == 1);
    f.advance(60);
    REQUIRE(w.loaded == 2 && !w.loading && !w.available(4));
    REQUIRE(w.select(5) && !w.loaded && w.available(4) == 2);
    REQUIRE(f.activate() == Result::Loading);
    f.advance(180);
    REQUIRE(w.loaded == 3 && !w.loading);
    REQUIRE(w.equip(5) && !w.loaded && w.ammo == inventory);
    REQUIRE(f.activate() == Result::Loading);
    f.advance(90);
    w.unload();
    REQUIRE(!w.loading && !w.loaded && !w.loadClock && w.ammo == inventory);
    REQUIRE(f.activate() == Result::Loading);
    f.advance(120);
    f.frame.target = 7;
    REQUIRE(f.activate() == Result::Fired && w.ammo[5] == 3 && w.pendingCount == 2);
    REQUIRE(!w.loading && !w.loaded && w.launcherCooldown == 180);
    REQUIRE(w.select(4) && f.activate() == Result::LauncherCooldown);
    f.advance(179);
    REQUIRE(f.resolved == 2 && f.events[0].damage == 4000 && f.events[1].damage == 4000);
    REQUIRE(f.activate() == Result::LauncherCooldown);
    f.advance();
    REQUIRE(f.activate() == Result::Loading);
    f.advance(120);
    REQUIRE(f.activate() == Result::Fired && !w.ammo[4]);
    f.advance(60);
    REQUIRE(f.resolved == 4 && f.events[2].damage == 2000 && f.events[3].damage == 2000);
}

void volley()
{
    Flight f;
    auto& w = f.weapons;
    w.ammo[4] = 5;
    REQUIRE(w.equip(5) && f.activate() == Result::Loading);
    f.advance(300);
    REQUIRE(w.loaded == 5 && !w.loading);
    f.frame.targetPosition = {300, 0, 0};
    REQUIRE(f.fire() == Result::Fired);
    w.boosted = 2;
    w.resourceBonus = .6;
    REQUIRE(f.activate() == Result::Fired);
    REQUIRE(w.pendingCount == 6 && w.singleCooldown == 120 && w.launcherCooldown == 180);
    REQUIRE(!w.ammo[4] && !w.boosted && !f.resolved);
    for (std::uint32_t i = 0; i < 5; ++i)
    {
        const auto& shot = w.pending[i + 1];
        REQUIRE(shot.index == i && shot.count == 5 && shot.position.y == (double(i) - 2.) * 120.);
        REQUIRE(shot.hit && shot.damage == (i < 2 ? 3200 : 2000));
    }
    f.lethal = true;
    f.advance();
    REQUIRE(!w.pendingCount && f.resolved == 6 && f.events[0].id == 6 && f.events[0].hit);
    for (std::size_t i = 1; i < f.resolved; ++i)
        REQUIRE(!f.events[i].hit && !f.events[i].damage);
    f.advance();
    REQUIRE(f.resolved == 6);
}

void homing()
{
    Flight f;
    REQUIRE(f.fire() == Result::Fired);
    f.advance();
    f.frame.driving = true;
    f.frame.targetPosition = {550, 500, 0};
    f.advance();
    const auto& shot = f.weapons.pending[0];
    REQUIRE(!f.resolved && shot.position.x == 550 && shot.position.y == 250);
    f.advance();
    REQUIRE(f.resolved == 1 && f.events[0].hit && f.events[0].position.y == 500);

    Flight chase;
    REQUIRE(chase.fire() == Result::Fired);
    chase.frame.targetPosition.x = 120550;
    chase.advance(480);
    REQUIRE(!chase.resolved && chase.weapons.pending[0].position.x == 120300);
    chase.advance();
    REQUIRE(chase.resolved == 1 && !chase.events[0].hit && chase.events[0].position.x == 120300);
}

void overlappingShots()
{
    Flight f;
    f.frame.targetPosition.x = 31000;
    REQUIRE(f.fire() == Result::Fired);
    f.advance(120);
    auto& w = f.weapons;
    REQUIRE(w.pendingCount == 1 && w.pending[0].position.x == 30300);
    w.accuracyBonus = .30;
    w.damageBonus = .25;
    f.random.seed(4);
    auto staged = f;
    REQUIRE(staged.fire() == Result::Fired);
    // Discarding an uncommitted debit leaves the authority and RNG intact.
    REQUIRE(w.ammo[0] == 99 && w.pendingCount == 1 && !w.singleCooldown);
    REQUIRE(f.fire() == Result::Fired && w.pendingCount == 2);
    REQUIRE(w.pending[1].hit && w.pending[1].damage == staged.weapons.pending[1].damage);
    REQUIRE(w.pending[1].damage >= 1000 && w.pending[1].damage <= 1250);
    f.advance(3);
    REQUIRE(f.resolved == 1 && f.events[0].id == 1 && w.pendingCount == 1);
    REQUIRE(w.pending[0].id == 2 && w.pending[0].age == 3 && w.pending[0].position.x == 1050);
    f.advance(120);
    REQUIRE(f.resolved == 2 && f.events[1].id == 2 && !w.pendingCount && w.ammo[0] == 98);
}

void invalidation()
{
    for (int i = 0; i < 7; ++i)
    {
        Flight f;
        REQUIRE(f.fire() == Result::Fired);
        switch (i)
        {
        case 0: ++f.frame.life; break;
        case 1: ++f.frame.encounter; break;
        case 2: ++f.frame.target; break;
        case 3: ++f.frame.targetMap; break;
        case 4: ++f.frame.map; ++f.frame.targetMap; break;
        case 5: f.frame.available = false; break;
        case 6: f.frame.docked = true; break;
        }
        f.advance();
        REQUIRE(f.resolved == 1 && !f.events[0].hit && !f.events[0].damage);
        REQUIRE(f.events[0].position.x == 300 && f.events[0].target == 7 && f.events[0].encounter == 9);
        REQUIRE(f.weapons.ammo[0] == 99 && !f.weapons.pendingCount);
    }
    Flight f;
    REQUIRE(f.fire() == Result::Fired);
    f.frame.protectedZone = true;
    f.advance(26);
    REQUIRE(!f.resolved);
    f.advance();
    REQUIRE(f.resolved == 1 && !f.events[0].hit && f.events[0].position.x == 7000);
}
}

int main()
{
    singleRounds();
    rejected();
    loading();
    volley();
    homing();
    overlappingShots();
    invalidation();
}
