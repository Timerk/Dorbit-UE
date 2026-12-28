// Standalone C++17 rules checks. Reference: Dorbit 8f50b76e skylab_test.gd.
#include "../Unreal/Source/Dorbit/FoundryRules.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
using namespace DorbitFlight;
using namespace DorbitFlight::FoundryBalance;
using Action = FoundryAction;
using Result = FoundryResult;
using Kind = RobotKind;
constexpr auto Lifetime = CollectorRobots::Lifetime;

void require(bool passed, const char* expression, int line)
{
    if (passed) return;
    std::fprintf(stderr, "foundry_rules.cpp:%d failed: %s\n", line, expression);
    std::exit(1);
}
#define REQUIRE(expression) require((expression), #expression, __LINE__)

bool same(const Foundry& a, const Foundry& b)
{
    return std::memcmp(&a, &b, sizeof(a)) == 0;
}

Foundry isolated()
{
    Foundry f;
    REQUIRE(f.advance(0));
    f.stock = {};
    f.enabled = {1, 1};
    return f;
}

void bootstrap()
{
    Foundry f;
    REQUIRE(f.valid() && !f.started());
    REQUIRE(f.advance(0) && f.started() && f.valid());
    REQUIRE((f.stock == FoundryStock{1200, 1200, 1200}));
    REQUIRE((f.capacities() == FoundryStock{10000, 10000, 10000, 500, 500, 100, 100, 25}));
    REQUIRE(f.power().capacity == 160 && f.power().demand == 102 && f.power().used == 102);
    REQUIRE(f.advance(59) && f.stock[Cinderite] == 1200);
    REQUIRE(f.advance(60) && (f.stock == FoundryStock{1210, 1210, 1210, 1, 1}));
    REQUIRE(f.advance(3600) && (f.stock == FoundryStock{1800, 1800, 1800, 10, 10, 0, 5}));
    // The reference forecast first fills Cinderite at minute 878, before
    // refining consumes 20 that minute. Sunsteel first runs at minute 19.
    REQUIRE(f.advance(877 * 60) && f.stock[Cinderite] == 9970);
    REQUIRE(f.advance(878 * 60) && f.stock[Cinderite] == 9980);
    REQUIRE(f.advance(86400));
    REQUIRE((f.stock == FoundryStock{9980, 9980, 9980, 10, 10, 0, 13, 13}));
    REQUIRE(f.carry[VioletRefinery] == 32 * Unit / 100);
    REQUIRE(f.carry[Catalyst] == Unit / 10 && f.carry[SunRefinery] == Unit / 10);
    REQUIRE(f.valid());
}

// Inventory and power snapshots observed in headless Godot 4.7.2 at
// 8f50b76e. Start seven seconds into a minute to include partial ticks.
void referenceCases()
{
    auto check = [](int rank, int config, unsigned elapsed, unsigned watts, FoundryStock expected)
    {
        Foundry f;
        REQUIRE(f.advance(6007));
        for (unsigned i = 0; i < 12; ++i)
        {
            if (i != Transport) f.level[i] = std::uint8_t(config ? (std::max)(1, rank - int(i % 4)) : rank);
            if (config == 1 && (i == CinderCollector || i == EmberRefinery)) f.enabled[i] = 0;
        }
        if (config == 2) f.stock = {0, 10};
        REQUIRE(f.advance(6007 + elapsed) && f.valid());
        REQUIRE(f.power().used == watts && f.stock == expected && !f.fairTurn);
    };
    check(1, 0, 14539, 102, {3636, 3636, 3636, 11, 11, 0, 13, 1});
    check(5, 1, 4080, 245, {1200, 4031, 413, 0, 226});
    check(13, 2, 14539, 1476, {93547, 47599, 4049, 11, 2188, 0, 11, 27});
    check(20, 0, 4080, 4029, {37413, 37413, 37413, 10, 10, 0, 11, 35});
}

void offline()
{
    Foundry whole;
    std::uint32_t wallet = 19000;
    REQUIRE(whole.buyRobots(FrostCollector, Kind::Credit, 36, wallet, 17) == Result::Ok);
    REQUIRE(whole.command(Action::Instant, Basic, wallet, 17) == Result::Ok);
    REQUIRE(whole.command(Action::Upgrade, Storage, wallet, 17) == Result::Ok);
    REQUIRE(whole.command(Action::Upgrade, LimeCollector, wallet, 28) == Result::Ok);
    Foundry split = whole, bounded = whole;
    REQUIRE(whole.advance(400000, 10000));
    REQUIRE(whole.robots[Frostspar].started[0] == 17 + 2 * Lifetime);
    for (std::uint32_t at = 31; at < 400000; at += 137) REQUIRE(split.advance(at));
    REQUIRE(split.advance(400000) && same(split, whole));
    auto buying = bounded;
    REQUIRE(buying.buyRobots(FrostCollector, Kind::Advanced, 1, wallet, 400000) == Result::CatchingUp);
    REQUIRE(buying.lastUtc < 400000 && !buying.robots[Frostspar].advanced && wallet == 8000);
    REQUIRE(bounded.command(Action::Disable, Solar, wallet, 400000) == Result::CatchingUp);
    REQUIRE(bounded.lastUtc < 400000 && bounded.enabled[Solar] && wallet == 8000);
    while (bounded.lastUtc < 400000)
    {
        const auto before = bounded.lastUtc;
        const bool done = bounded.advance(400000, 17);
        REQUIRE(done == (bounded.lastUtc == 400000));
        REQUIRE(bounded.valid() && bounded.lastUtc > before && bounded.lastUtc - before <= 17 * 60);
    }
    REQUIRE(same(whole, bounded));
    REQUIRE(split.advance(400000) && split.advance(399000) && same(whole, split));

    auto f = isolated();
    f.enabled[CinderCollector] = 1;
    REQUIRE(f.advance(3600) && f.stock[Cinderite] == 1800);
    REQUIRE(f.advance(100000000) && f.stock[Cinderite] == 10000);
    REQUIRE(f.advance(1000000000, 3) && f.stock[Cinderite] == 10000);
    f.stock[Cinderite] -= 60;
    REQUIRE(f.advance(1000000120) && f.stock[Cinderite] == 10000);
    REQUIRE(f.advance(UINT32_MAX, 3) && f.valid());
    REQUIRE(f.command(Action::Upgrade, Basic, wallet, UINT32_MAX) == Result::Invalid);

    // At a fixed point a pending job still wakes the simulation. The first
    // post-build minute starts partway through a real Unix minute.
    constexpr std::uint32_t epoch = 1800000017;
    f = isolated();
    REQUIRE(f.advance(epoch));
    f.level[Basic] = 5;
    f.level[CinderCollector] = 4;
    f.enabled[CinderCollector] = 1;
    f.stock = {160, 160, 160};
    REQUIRE(f.command(Action::Upgrade, CinderCollector, wallet, epoch) == Result::Ok);
    REQUIRE(f.advance(epoch + 480 + 43, 4));
    REQUIRE(f.level[CinderCollector] == 5 && f.stock[Cinderite] == 71);
}

void robotOrders()
{
    auto f = isolated();
    auto& group = f.robots[Cinderite];
    std::uint32_t wallet = 66000;
    // skylab_test.gd: advanced robots wait behind active credit robots.
    REQUIRE(f.buyRobots(CinderCollector, Kind::Credit, 24, wallet, 0) == Result::Ok);
    REQUIRE(f.buyRobots(CinderCollector, Kind::Advanced, 12, wallet, 0) == Result::Ok);
    REQUIRE(!wallet && group.count == 12 && group.credit == 12 && group.advanced == 12);
    REQUIRE(group.bonusPercent() == 12 && !f.rates()[CinderCollector]);
    REQUIRE(f.advance(Lifetime - 1, 2) && group.expires(0) == Lifetime);
    REQUIRE(f.advance(Lifetime, 1) && group.started[0] == Lifetime);
    REQUIRE(group.credit == 12 && !group.advanced && group.bonusPercent() == 48);
    REQUIRE(f.advance(2 * Lifetime, 1) && group.started[11] == 2 * Lifetime);
    REQUIRE(!group.credit && group.bonusPercent() == 12);
    REQUIRE(f.advance(3 * Lifetime, 1) && !group.count && !group.bonusPercent());
    REQUIRE(f.valid() && f.stock == FoundryStock{});

    f = isolated();
    f.enabled[CinderCollector] = 1;
    wallet = 5000;
    REQUIRE(f.buyRobots(CinderCollector, Kind::Advanced, 1, wallet, 0) == Result::Ok);
    REQUIRE(!wallet && group.bonusPercent() == 4 && f.rates()[CinderCollector] == 18720);
    const auto before = f;
    wallet = 4999;
    REQUIRE(f.buyRobots(CinderCollector, Kind::Advanced, 1, wallet, 0) == Result::NeedCredits);
    REQUIRE(f.buyRobots(CinderCollector, Kind::Credit, 0, wallet, 0) == Result::Invalid);
    REQUIRE(f.buyRobots(CinderCollector, Kind::Credit, 1000001, wallet, 0) == Result::Invalid);
    REQUIRE(f.buyRobots(CinderCollector, Kind(7), 1, wallet, 0) == Result::Invalid);
    REQUIRE(f.buyRobots(Transport, Kind::Credit, 1, wallet, 0) == Result::Invalid);
    REQUIRE(f.buyRobots(EmberRefinery, Kind::Credit, 1, wallet, 0) == Result::Invalid);
    REQUIRE(wallet == 4999 && same(before, f));
    wallet = 2000000000;
    REQUIRE(f.buyRobots(CinderCollector, Kind::Advanced, 1000000, wallet, 0) == Result::NeedCredits);
    REQUIRE(wallet == 2000000000 && same(before, f)); // Five billion must not wrap.
    REQUIRE(f.buyRobots(CinderCollector, Kind::Credit, 1000000, wallet, 0) == Result::Ok);
    REQUIRE(wallet == 1750000000 && group.credit == 999989 && group.bonusPercent() == 15);
    group.credit = CollectorRobots::QueueLimit - 1;
    REQUIRE(f.buyRobots(CinderCollector, Kind::Credit, 1, wallet, 0) == Result::Ok);
    REQUIRE(f.buyRobots(CinderCollector, Kind::Credit, 1, wallet, 0) == Result::QueueFull);
    REQUIRE(group.credit == 2000000000 && wallet == 1749999750);
    REQUIRE(f.buyRobots(CinderCollector, Kind::Advanced, 1, wallet, 0) == Result::Ok);
    REQUIRE(group.advanced == 1 && group.credit == 2000000000 && f.valid());
    f.level[FrostCollector] = 0;
    REQUIRE(f.buyRobots(FrostCollector, Kind::Credit, 1, wallet, 0) == Result::Unbuilt);

    // At a fixed point, skip idle minutes but spend budget on every refill.
    REQUIRE(f.command(Action::Disable, CinderCollector, wallet, 0) == Result::Ok);
    REQUIRE(!f.advance(65 * Lifetime, 64) && f.lastUtc == 64 * Lifetime);
    REQUIRE(group.started[0] == f.lastUtc && !group.advanced && group.credit == 2000000000 - (64 * 12 - 1));
    REQUIRE(f.advance(65 * Lifetime, 1) && group.credit == 2000000000 - (65 * 12 - 1) && f.valid());
}

void robotTiming()
{
    auto f = isolated();
    auto& group = f.robots[Cinderite];
    std::uint32_t wallet = 1000000;
    REQUIRE(f.buyRobots(CinderCollector, Kind::Advanced, 12, wallet, 17) == Result::Ok);
    REQUIRE(f.buyRobots(CinderCollector, Kind::Credit, 1, wallet, 9) == Result::Ok);
    REQUIRE(f.advance(Lifetime, 2));
    REQUIRE(f.command(Action::Enable, CinderCollector, wallet, Lifetime) == Result::Ok);
    REQUIRE(!f.advance(Lifetime + 60, 1));
    REQUIRE(f.lastUtc == Lifetime + 17 && group.count == 1 && group.started[0] == f.lastUtc);
    REQUIRE(f.valid() && f.carry[CinderCollector] == 17 * 26640);
    REQUIRE(f.advance(Lifetime + 60, 1));
    const auto earned = 17 * 26640 + 43 * 18180;
    REQUIRE(f.stock[Cinderite] == earned / Unit && f.carry[CinderCollector] == earned % Unit);

    // Power returns for the final minute. Its entire output still earns
    // the bonus when expiry falls exactly on the settlement boundary.
    f = isolated();
    f.enabled[CinderCollector] = 1;
    f.enabled[Solar] = 0;
    REQUIRE(f.buyRobots(CinderCollector, Kind::Advanced, 12, wallet, 0) == Result::Ok);
    REQUIRE(!f.rates()[CinderCollector]);
    REQUIRE(f.command(Action::Enable, Solar, wallet, Lifetime - 60) == Result::Ok);
    Foundry::Minute minute;
    REQUIRE(f.advance(Lifetime, 1, &minute) && minute.rates[CinderCollector] == 26640);
    REQUIRE(f.stock[Cinderite] == 44 && !group.count && f.rates()[CinderCollector] == 18000);

    f = isolated();
    f.level[Basic] = 2;
    f.stock = {40, 40, 40};
    f.enabled[CinderCollector] = 1;
    REQUIRE(f.command(Action::Upgrade, CinderCollector, wallet, 0) == Result::Ok);
    REQUIRE(f.buyRobots(CinderCollector, Kind::Credit, 2, wallet, 17) == Result::Ok);
    REQUIRE(f.buyRobots(CinderCollector, Kind::Advanced, 2, wallet, 49) == Result::Ok);
    REQUIRE(f.buyRobots(CinderCollector, Kind::Credit, 10, wallet, 48) == Result::Ok);
    REQUIRE(!f.rates()[CinderCollector] && group.started[11] == 49);
    REQUIRE(f.advance(120) && !f.stock[Cinderite] && f.rates()[CinderCollector] == 28320);
    REQUIRE(f.advance(Lifetime + 17) && group.advancedMask == 3 && !group.credit);
    REQUIRE(group.started[0] == 49 && group.started[10] == Lifetime + 17);
    REQUIRE(f.advance(Lifetime + 49) && group.count == 2 && !group.advancedMask);
    REQUIRE(f.valid() && group.started[0] == Lifetime + 17 && !group.started[2]);

    // Neither expiry nor the next activation may wrap into the past.
    f = isolated();
    REQUIRE(f.buyRobots(LimeCollector, Kind::Advanced, 13, wallet, UINT32_MAX - Lifetime) == Result::Ok);
    REQUIRE(f.advance(UINT32_MAX) && f.valid());
    REQUIRE(f.robots[Limespar].count == 1 && f.robots[Limespar].expires(0) > UINT32_MAX);
}

void robotValidation()
{
    Foundry f;
    auto& group = f.robots[Cinderite];
    group.count = 1;
    REQUIRE(!f.valid());
    f = isolated();
    group.credit = 1;
    REQUIRE(!f.valid());
    group.count = 13;
    REQUIRE(!f.valid());
    group.count = 12;
    group.credit = CollectorRobots::QueueLimit + 1;
    REQUIRE(!f.valid());
    group = {};
    group.started[2] = 1;
    REQUIRE(!f.valid());
    group.count = 3;
    REQUIRE(!f.valid());
    f.lastUtc = 1;
    REQUIRE(f.valid());
    group.started[0] = 1;
    REQUIRE(!f.valid());
    group.started[0] = 0;
    group.advancedMask = 8;
    REQUIRE(!f.valid());
    group.advancedMask = 7;
    REQUIRE(f.valid());
    f.level[CinderCollector] = 0;
    REQUIRE(!f.valid());
    f.level[CinderCollector] = 1;
    f.lastUtc = Lifetime;
    REQUIRE(!f.valid() && !f.advance(Lifetime + 1));
}

void powerAndStorage()
{
    Foundry f;
    REQUIRE(f.advance(0));
    f.level = {9, 8, 8, 1, 7, 7, 7, 6, 6, 4, 5, 3};
    f.enabled[EmberRefinery] = f.enabled[JadeRefinery] = f.enabled[VioletRefinery] = 0;
    REQUIRE(f.valid() && f.power().capacity == 870 && f.power().demand == 454);
    f.level = {10, 1, 1, 1, 4, 1, 1, 1, 1, 1, 1, 1};
    f.enabled.fill(1);
    const auto grid = f.power();
    REQUIRE(grid.used == 154 && grid.missing[CinderCollector] == 9);
    REQUIRE(!grid.admitted[CinderCollector] && grid.admitted[FrostCollector]);
    std::uint32_t wallet = 0;
    REQUIRE(f.command(Action::Disable, Storage, wallet, 0) == Result::Ok);
    REQUIRE(f.power().admitted[CinderCollector] && f.capacities()[Frostspar] == 10000);
    REQUIRE(f.command(Action::Disable, Solar, wallet, 11) == Result::Ok);
    REQUIRE(!f.power().admitted[Basic] && f.power().used == 0);
    REQUIRE(f.carry[CinderCollector] != 0);
    REQUIRE(f.command(Action::Disable, CinderCollector, wallet, 11) == Result::Ok);
    REQUIRE(f.carry[CinderCollector] == 0);
    REQUIRE(f.command(Action::Enable, Solar, wallet, 11) == Result::Ok);
    REQUIRE(f.power().admitted[Basic] && !f.power().admitted[CinderCollector]);
}

void recipes()
{
    auto f = isolated();
    f.enabled[EmberRefinery] = f.enabled[JadeRefinery] = 1;
    f.stock = {40, 10, 40};
    REQUIRE(f.advance(60) && (f.stock == FoundryStock{20, 0, 40, 1}));
    REQUIRE(f.fairTurn == 1);
    f.stock[Frostspar] = 10;
    REQUIRE(f.advance(120) && (f.stock == FoundryStock{20, 0, 20, 1, 1}));
    REQUIRE(f.fairTurn == 0);
    f.level[Basic] = f.level[EmberRefinery] = 5;
    f.stock = {100, 30, 100};
    REQUIRE(f.advance(180) && (f.stock == FoundryStock{60, 0, 80, 2, 1}));
    REQUIRE(f.carry[EmberRefinery] == Unit / 3 && !f.fairTurn);
    REQUIRE(f.advance(240) && !f.carry[EmberRefinery]);
    f.stock = {100, 100, 0, 500};
    REQUIRE(f.advance(300) && f.stock[Cinderite] == 100 && f.stock[Frostspar] == 100);
    f.stock[Emberglass] = 0;
    REQUIRE(f.advance(360) && f.stock[Emberglass] == 3);

    for (bool slowerCatalyst : {true, false})
    {
        f = isolated();
        f.level[Basic] = 2;
        f.enabled[SunRefinery] = f.enabled[Catalyst] = 1;
        f.level[slowerCatalyst ? SunRefinery : Catalyst] = 2;
        f.stock[Emberglass] = f.stock[Jadesteel] = 200;
        REQUIRE(f.advance(3600) && (f.stock == FoundryStock{0, 0, 0, 140, 140, 0, 6}));
        REQUIRE(f.carry[Catalyst] < 2 * Unit && f.valid());
    }
    f = isolated();
    f.stock = {0, 0, 0, 20, 20, 5};
    f.enabled[SunRefinery] = f.enabled[Catalyst] = 1;
    REQUIRE(f.advance(600) && f.stock[Sunsteel] == 1 && f.stock[Chalksalt] == 5);
    std::uint32_t wallet = 0;
    REQUIRE(f.command(Action::Disable, Catalyst, wallet, 600) == Result::Ok);
    REQUIRE(f.advance(1200) && (f.stock == FoundryStock{0, 0, 0, 0, 0, 4, 2}));
    f.stock[Sunsteel] = 10;
    f.enabled[VioletRefinery] = 1;
    REQUIRE(f.advance(7200) && (f.stock == FoundryStock{0, 0, 0, 0, 0, 4, 0, 1}));
}

void construction()
{
    Foundry f;
    std::uint32_t wallet = 999;
    REQUIRE(f.advance(0));
    const auto start = f;
    REQUIRE(f.command(Action::Disable, Basic, wallet, 0) == Result::Fixed);
    REQUIRE(f.command(Action::Upgrade, Transport, wallet, 0) == Result::Fixed);
    REQUIRE(f.command(Action::Upgrade, Solar, wallet, 0) == Result::NeedBasic);
    REQUIRE(f.command(Action::Instant, Basic, wallet, 0) == Result::NeedCredits);
    REQUIRE(f.command(Action::Upgrade, 12, wallet, 0) == Result::Invalid);
    REQUIRE(same(start, f) && wallet == 999);
    f.stock[Limespar] = 39;
    REQUIRE(f.command(Action::Upgrade, Basic, wallet, 0) == Result::NeedOre);
    REQUIRE(wallet == 999 && f.stock[Cinderite] == 1200);
    f = start;
    REQUIRE(f.command(Action::Upgrade, Basic, wallet, 0) == Result::Ok);
    REQUIRE(f.finish[Basic] == 120 && f.rushCost(Basic) == 500);
    REQUIRE(f.command(Action::Upgrade, Basic, wallet, 0) == Result::Busy);
    REQUIRE(f.command(Action::Upgrade, Solar, wallet, 0) == Result::NeedBasic);
    REQUIRE(f.command(Action::Rush, Basic, wallet, 0) == Result::NeedCredits);
    REQUIRE(f.command(Action::Cancel, Basic, wallet, 0) == Result::Ok);
    REQUIRE(f.level[Basic] == 1 && wallet == 499 && (f.stock == FoundryStock{1160, 1160, 1160}));
    wallet = 5000;
    REQUIRE(f.command(Action::Upgrade, Basic, wallet, 0) == Result::Ok);
    REQUIRE(f.advance(59) && f.rushCost(Basic) == 255);
    REQUIRE(f.command(Action::Rush, Basic, wallet, 60) == Result::Ok);
    REQUIRE(f.command(Action::Rush, Basic, wallet, 60) == Result::NoJob);
    REQUIRE(wallet == 4250 && f.level[Basic] == 2);
    REQUIRE(f.command(Action::Upgrade, Solar, wallet, 60) == Result::Ok);
    REQUIRE(f.command(Action::Upgrade, Storage, wallet, 60) == Result::Ok);
    REQUIRE(f.command(Action::Upgrade, CinderCollector, wallet, 60) == Result::Ok);
    REQUIRE(f.power().capacity == 160 && f.power().demand == 108);
    REQUIRE(f.capacities()[Cinderite] == 10000 && !f.rates()[CinderCollector]);
    REQUIRE(f.command(Action::Disable, CinderCollector, wallet, 61) == Result::Ok);
    REQUIRE(f.power().demand == 100 && f.advance(180));
    REQUIRE(f.level[CinderCollector] == 2 && !f.enabled[CinderCollector]);
    REQUIRE(f.power().capacity == 220 && f.capacities()[Cinderite] == 20000);

    // A job finishing 17 seconds into the minute earns only the last 43s.
    f = isolated();
    f.stock = {100, 100, 100};
    f.level[Basic] = 2;
    f.enabled[CinderCollector] = 1;
    REQUIRE(f.command(Action::Upgrade, CinderCollector, wallet, 17) == Result::Ok);
    REQUIRE(f.advance(180) && f.stock[Cinderite] == 88 && f.carry[CinderCollector] == 2 * Unit / 3);
    // Old capacity still applies to the minute ending at completion.
    f.stock[Cinderite] = 10000;
    REQUIRE(f.command(Action::Upgrade, Storage, wallet, 180) == Result::Ok);
    f.stock[Cinderite] = 10000;
    REQUIRE(f.advance(300) && f.stock[Cinderite] == 10000);
    REQUIRE(f.advance(360) && f.stock[Cinderite] == 10040);
}

void validation()
{
    Foundry f;
    f.lastUtc = 1;
    REQUIRE(!f.valid() && !f.advance(42));
    f = isolated();
    f.fairTurn = 2;
    REQUIRE(!f.valid());
    f = isolated();
    f.level[Solar] = 2;
    REQUIRE(!f.valid());
    f.level[Basic] = 2;
    f.finish[Solar] = 180;
    REQUIRE(!f.valid());
    f = isolated();
    f.finish[Basic] = 121;
    REQUIRE(!f.valid());
    f.finish[Basic] = 120;
    REQUIRE(f.valid());
    f.finish[Transport] = 120;
    REQUIRE(!f.valid());
    f = isolated();
    f.stock[Violetite] = 26;
    REQUIRE(!f.valid());
    f = isolated();
    f.enabled[Catalyst] = 2;
    REQUIRE(!f.valid());
    f.enabled[Catalyst] = 1;
    f.carry[Catalyst] = 2 * Unit;
    REQUIRE(!f.valid());
    f = isolated();
    f.level[Basic] = f.level[Storage] = 20;
    REQUIRE(f.capacities()[Violetite] == 21000 && f.capacities()[Cinderite] == 8400000);
    std::uint32_t wallet = 1000000;
    REQUIRE(f.command(Action::Upgrade, Basic, wallet, 0) == Result::MaxLevel);
    f.level[Solar] = 19;
    f.stock = f.capacities();
    REQUIRE(f.command(Action::Upgrade, Solar, wallet, 0) == Result::Ok);
    REQUIRE(f.rushCost(Solar) == 102000 && f.finish[Solar] == 18000);
    REQUIRE(f.advance(18000) && f.power().capacity == 6700 && f.valid());

    f = isolated();
    f.level[JadeRefinery] = 0;
    f.stock = {20, 20, 20};
    REQUIRE(f.command(Action::Enable, JadeRefinery, wallet, 0) == Result::Unbuilt);
    REQUIRE(f.command(Action::Instant, JadeRefinery, wallet, 0) == Result::Ok);
    REQUIRE(f.level[JadeRefinery] == 1 && f.stock == FoundryStock{} && f.valid());
}
}

int main()
{
    bootstrap();
    referenceCases();
    offline();
    robotOrders();
    robotTiming();
    robotValidation();
    powerAndStorage();
    recipes();
    construction();
    validation();
}
