#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../Unreal/Source/Dorbit/Generators.h"
#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include "../Unreal/Source/Dorbit/FlightPrediction.h"
#include <cassert>
#include <cmath>
#include <cstring>

namespace
{
using namespace DorbitFlight;
using G = Generators;
using R = GeneratorResult;

bool nearValue(double actual, double expected)
{
    return std::abs(actual - expected) < 1.e-10;
}

void catalog()
{
    // equipment_catalog_test.gd, plus the hidden Ion.
    constexpr std::uint32_t prices[] = {8000,16000,256000,128000,0,250000,1000000,
                                        2000,4000,8000,16000,100000,200000,0};
    constexpr double shields[] = {1000,2000,3200,5000,9000,9500,10000,0,0,0,0,0,0,0};
    constexpr double absorption[] = {.4,.5,.7,.6,.7,.7,.8,0,0,0,0,0,0,0};
    constexpr double speeds[] = {0,0,0,0,0,0,0,2,3,4,5,7,10,8};
    constexpr const char* names[] = {"Ward I", "Ward II", "Ward Flux", "Ward III", "Ward IV",
        "Ward V", "Ward VI", "Vector I", "Vector II", "Vector III", "Vector IV", "Vector V", "Vector VI", "Ion"};
    for (std::size_t i = 0; i < GeneratorCatalog.size(); ++i)
    {
        G g;
        const auto& spec = GeneratorCatalog[i];
        assert(!std::strcmp(spec.name, names[i]) && spec.price == prices[i]);
        assert(spec.shield == shields[i] && spec.absorption == absorption[i] && spec.speed == speeds[i]);
        assert(spec.regenBonus == (i == G::WardFlux ? .0625 : 0.));
        if (!prices[i])
        {
            std::uint32_t money = 1000000;
            assert(g.buy(i, money) == R::Unavailable && money == 1000000 && g.valid(0));
            if (i == G::Ion) continue;
            ++g.owned[i]; // Korrath reward.
        }
        else
        {
            std::uint32_t money = prices[i] - 1;
            assert(g.buy(i, money) == R::InsufficientCredits && money == prices[i] - 1 && g.valid(0));
            ++money;
            assert(g.buy(i, money) == R::Ok && !money);
        }
        assert(!g.valid(0) && g.valid(1) && g.stored(i) == 1);
        assert(g.stats().shield == 1000 && g.stats().speed == 41);
        assert(g.fit(i, 2) == R::Ok && !g.valid(1) && g.valid(2) && !g.stored(i));
        const auto stats = g.stats();
        assert(stats.shield == 1000 + shields[i]);
        assert(nearValue(stats.absorption, (400 + shields[i] * absorption[i]) / stats.shield));
        assert(stats.speed == 41 + speeds[i] && stats.boost == 83 + speeds[i]);
        assert(g.store(2) == R::Ok && g.stored(i) == 1 && g.stats().shield == 1000);
    }
}

void fitting()
{
    G g;
    assert(g.valid(0) && g.owned[G::WardI] == 1 && g.owned[G::Ion] == 1);
    assert(g.slots[0] == G::WardI && g.slots[1] == G::Ion && g.slots[5] == G::Empty);
    const auto starter = g.stats();
    assert(starter.shield == 1000 && starter.absorption == .4 && starter.regenBonus == 0.);
    assert(starter.speed == 41 && starter.boost == 83 && nearValue(starter.regenPerSecond(), 1000. / 12.));
    assert(g.fit(G::Ion, 0) == R::NoStored && g.fit(G::Ion, 1) == R::AlreadyFitted);
    assert(g.store(5) == R::Empty && g.valid(0));

    std::uint32_t money = 2000;
    assert(g.buy(G::VectorI, money) == R::Ok && g.fit(G::VectorI, 0) == R::Ok);
    assert(g.valid(2) && g.stored(G::WardI) == 1 && !g.stored(G::VectorI));
    assert(g.fit(G::VectorI, 1) == R::NoStored && g.slots[1] == G::Ion);
    const auto engines = g.stats(25, 12);
    assert(engines.speed == 43 && engines.boost == 85);
    assert(engines.shield == 0. && engines.absorption == 0. && engines.regenPerSecond() == 0.);
    assert(g.fit(G::WardI, 1) == R::Ok && g.fit(G::Ion, 0) == R::Ok);
    assert(g.stored(G::VectorI) == 1 && g.valid(4) && !g.valid(3));
    assert(g.store(0) == R::Ok && g.store(1) == R::Ok);
    const auto empty = g.stats();
    assert(empty.shield == 0. && empty.absorption == 0. && empty.speed == 33 && empty.boost == 75);
    assert(g.fit(G::Ion, 5) == R::Ok && g.stats().speed == 41);
}

void mixed()
{
    // equipment_catalog_test.gd lines 72-97.
    G g;
    std::uint32_t money = 1712000;
    const G::Model models[] = {G::WardFlux, G::WardFlux, G::WardVI, G::VectorVI};
    std::size_t slot = 2;
    for (auto model : models)
    {
        assert(g.buy(model, money) == R::Ok);
        assert(g.fit(model, slot++) == R::Ok);
    }
    // The two Ward Flux units can also come from one order.
    assert(!money && !g.valid(6) && g.valid(7) && g.valid(8));
    const auto stats = g.stats();
    assert(stats.speed == 51 && stats.boost == 93 && stats.shield == 17400);
    assert(nearValue(stats.absorption, 12880. / 17400.));
    assert(stats.regenBonus == .125 && stats.regenPerSecond() == 1631.25);
    const auto researched = g.stats(25, 12);
    assert(researched.shield == 21750 && nearValue(researched.absorption, stats.absorption + .12));
    assert(researched.regenPerSecond() == 2039.0625 && g.stats(0, 30).absorption == 1.);
    assert(g.store(3) == R::Ok && g.stats().regenBonus == .0625);
    assert(g.store(2) == R::Ok && g.stats().regenBonus == 0. && g.stored(G::WardFlux) == 2);
}

void fittedFlight()
{
    PilotAccount account;
    assert(account.open("", ProfileKind::Server, PilotStart::Automation));
    Encounter scene;
    scene.fight.bind(0, 1);
    auto& pilot = scene.fight.pilots[0];
    account.equip(pilot, true);
    Ship ships[Capacity]{Ship{1}};
    auto& ship = ships[0];
    Input input[Capacity]{};
    auto& command = input[0];
    auto order = [&](unsigned code, StationResult expected)
    {
        command.action = code;
        command.transaction = account.profile.revision + 1;
        ++command.request;
        account.wait = 0;
        assert(account.request(command, ship, pilot, 0, 600) && account.result == expected);
    };
    using S = StationResult;
    order(120, S::UnavailableGenerator);
    order(129, S::UnavailableGenerator);
    order(123, S::Ok);
    order(137, S::SlotOccupied);
    ship.x = 30000;
    order(165, S::OutOfService);
    ship.x = 0;
    order(165, S::Ok);
    order(116, S::Ok);
    order(172, S::Ok);
    assert(pilot.shield == 1000 && pilot.generators.shield == 2000 && pilot.credits == 8000);
    scene.advance(ships, input, {});
    assert(ship.speed == 4300 && nearValue(pilot.shield, 1000. + 2000. / 720.));
    order(217, S::Ok);
    assert(pilot.shield == 1000);
    order(214, S::Ok);
    assert(!pilot.shield && !pilot.generators.absorption);
    order(215, S::Ok);
    scene.advance(ships, input, {});
    assert(ship.speed == 3500);
    order(216, S::Ok);
    scene.advance(ships, input, {});
    assert(ship.speed == 3300);
    for (auto speed : {3300u, 4100u, 4300u, 9300u})
    {
        Ship authority{1};
        authority.speed = speed;
        Input sample;
        sample.forward = 1;
        auto move = [&](int n) { while (n--) simulate(authority, sample, {}); };
        move(1);
        assert(std::abs(authority.vx - 4000. / 60.) < .001);
        move(159);
        assert(authority.vx == speed);
        sample.boost = 1;
        move(75);
        assert(authority.vx == speed + 4200);
        sample.boost = 0;
        sample.cruise = 1;
        move(140);
        assert(authority.vx == speed + 24000);
        sample.cruise = 0;
        move(50);
        assert(!authority.braking && authority.vx == speed);
        sample.forward = -1;
        const double fitted = std::fmax(speed, 4100.);
        const double inertia = .3 + .7 * std::exp(-(fitted-4100.) / 4000.);
        move(1);
        assert(std::abs(authority.vx - (speed - 8000. / 60. * fitted / 4100. / inertia)) < .001);
        sample = {};
        sample.right = 1;
        sample.evade = 1;
        move(1);
        assert(authority.vy == speed + 5500);
    }

    Prediction client;
    Ship authority{1};
    assert(client.reconcile(authority, 0, {}));
    authority.speed = 9300;
    Input sample;
    sample.forward = 1;
    for (int i = 0; i < 80; ++i) client.predict(sample, {});
    assert(client.ship.vx == 4100);
    assert(client.reconcile(authority, 0, {}));
    for (int i = 0; i < 80; ++i) simulate(authority, sample, {});
    assert(client.ship.speed == 9300 && client.ship.vx == authority.vx && client.ship.x == authority.x);
}

void godotFlight()
{
    // Godot 4.7.2, Dorbit 8f50b76e, pilot.gd thrust at a fixed heading.
    // The UE simulation stores centimetres and maps forward/right to X/Y.
    Ship ship{1};
    ship.speed = 9300;
    for (int n = 0; n < 720; ++n)
    {
        Input in;
        in.forward = (n < 270 || (n >= 380 && n < 650)) ? 1 : (n < 320 ? -1 : 0);
        in.right = n >= 300 && n < 380;
        in.boost = n >= 170 && n < 260;
        in.cruise = n >= 380 && n < 575;
        in.evade = n == 335;
        simulate(ship, in, {});
        auto check = [&](double forward, double right, double energy)
        {
            assert(std::abs(ship.vx * .01 - forward) < .001);
            assert(std::abs(ship.vy * .01 - right) < .001);
            assert(std::abs(ship.energy - energy) < .001);
        };
        switch (n)
        {
        case 259: check(135., 0., 58.); assert(ship.boost); break;
        case 281: check(19.049835, 0., 64.6); break;
        case 307: check(-12.380916, 9.969152, 72.4); break;
        case 335: check(-3.124830, 148., 55.8); assert(ship.burst == 17 && ship.cooldown == 150); break;
        case 379: check(0., 93., 69.); assert(ship.cooldown == 106); break;
        case 574: check(333., 0., 100.); assert(ship.cruising); break;
        case 620: check(103., 0., 100.); assert(ship.braking); break;
        }
    }
}

void malformed()
{
    G g;
    std::uint32_t credits = 8000;
    assert(!g.valid(UINT32_MAX) && g.valid(G::RevisionLimit));
    assert(g.buy(UINT32_MAX, credits) == R::Invalid && g.buy(G::Empty, credits) == R::Invalid);
    assert(g.fit(UINT32_MAX, 0) == R::Invalid && g.fit(G::WardI, 6) == R::Invalid);
    assert(g.store(UINT32_MAX) == R::Invalid && !g.stored(UINT32_MAX));
    assert(credits == 8000 && g.valid(0));
    g.slots[5] = UINT32_MAX;
    assert(!g.valid(G::RevisionLimit) && g.stats().shield == 0.);
    assert(g.store(5) == R::Invalid && g.fit(G::Ion, 5) == R::Invalid);
    g.slots[5] = G::WardI;
    assert(!g.valid(G::RevisionLimit) && !g.stored(G::WardI));
    g.slots.fill(G::Empty);
    assert(!g.valid(1) && g.valid(2));
    g.owned[G::Ion] = 2;
    assert(!g.valid(G::RevisionLimit));
    g.owned[G::Ion] = 0;
    assert(!g.valid(G::RevisionLimit));
    g.owned[G::Ion] = 1;
    g.owned[G::WardI] = 0;
    assert(!g.valid(G::RevisionLimit));
    g = {};
    g.owned[G::WardI] = UINT32_MAX;
    g.owned[G::WardII] = 2; // The acquisition total wraps in 32 bits.
    assert(!g.valid(G::RevisionLimit) && g.buy(G::WardI, credits) == R::Invalid);
    assert(credits == 8000 && g.owned[G::WardI] == UINT32_MAX);
    g = {};
    g.owned[G::WardI] = G::RevisionLimit;
    assert(g.buy(G::WardI, credits) == R::Ok && g.valid(G::RevisionLimit));
    assert(g.buy(G::WardI, credits) == R::Invalid); // Starter plus the ownership ceiling.
    const auto minimum = (G::RevisionLimit + Equipment::MaxQuantity - 1) / Equipment::MaxQuantity;
    assert(!g.valid(minimum - 1) && g.valid(minimum));
}
}

int main()
{
    catalog();
    fitting();
    mixed();
    fittedFlight();
    godotFlight();
    malformed();
}
