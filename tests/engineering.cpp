// C++17 portable authority, fitting, live combat, saved copies and trade.
#include "../Unreal/Server/PlayerTrading.h"
#include "../Unreal/Source/Dorbit/EngineeringBoard.h"
#include "../Unreal/Source/Dorbit/FlightPrediction.h"
#include <cassert>
#include <cmath>

namespace
{
using namespace DorbitFlight;
namespace E = Engineering;
using A = StationAction;
using R = StationResult;
constexpr E::Item laser{1, Waymark, 0, 0, 1}, shield{6, Waymark, 0, 0, 1}, ion{19, Waymark, 1, 0, 1};
bool near(double a, double b) { return std::abs(a - b) < .00001; }

StationProfile starter()
{
    StationProfile p;
    p.credits = 18000;
    assert(p.foundry.advance(800));
    p.foundry.stock = {0,0,0,110,55,0,28,15};
    assert(p.valid());
    return p;
}

void order(StationProfile& p, A action, Cargo data = {}, R result = R::Ok)
{
    const auto before = p;
    assert(applyStation(p, {}, {}, action, p.revision + 1, 1, 800, data) == result);
    assert(p.valid());
    if (result != R::Ok) assert(!std::memcmp(&before, &p, sizeof(p)));
}

void paths()
{
    for (unsigned offset : {0u, 10u})
    for (auto item : {laser, shield, ion})
    {
        auto p = starter();
        p.credits = 100000;
        p.expedition.memories = 1;
        const auto plan = E::cost(item.model, 0, 10, 5);
        const auto preview = E::metrics(p, item, offset + 10);
        assert(plan.stock == p.foundry.stock && plan.credits == (item.model == 19 ? 52250u : 13065u));
        for (unsigned rank = 1; rank <= 10; ++rank)
        {
            const auto payload = item.order(offset + rank);
            if (rank == 6)
            {
                p.expedition.signals = 0xfffff;
                p.expedition.archive = 3;
                order(p, A::Engineer, payload, R::NeedSurveys);
                p.expedition.archive |= 1u << 19;
            }
            order(p, A::Engineer, payload);
            order(p, A::Engineer, payload, R::CopyChanged);
            item.grade = offset + rank;
            assert(item.owned(p));
            if (rank < 10) order(p, A::Engineer, item.order(10 - offset + rank + 1), R::PathLocked);
        }
        order(p, A::Engineer, item.order(10), R::GradeMax);
        assert(p.revision == 10 && p.foundry.stock == Cargo{} && p.credits == 100000 - plan.credits);
        const auto stats = shipStats(p);
        const auto& g = stats.generators;
        assert(near(preview.damage, stats.damage) && near(preview.generators.shield, g.shield) &&
            near(preview.generators.regenPerSecond(), g.regenPerSecond()) &&
            near(preview.generators.speed, g.speed) && near(preview.generators.boost, g.boost));
        if (item.model == 1) assert(near(stats.damage, offset ? 68.9 : 67.6));
        if (item.model == 6) assert(near(g.shield, offset ? 1000 : 1040) && near(g.regenBonus, offset ? .04 : 0));
        if (item.model == 19) assert(near(g.speed, offset ? 41 : 41.8) && near(g.boost, offset ? 84.6 : 83.8));
    }
    assert(E::cost(5, 0, 1, 0).credits == 10000 && E::cost(10, 0, 1, 0).credits == 2500);
    assert(E::cost(1, 4, 10, 0).stock[3] == 90 && E::cost(1, 0, 10, 0).credits == 13750);
    assert(E::cost(18, 5, 6, 5).credits == 11400);
}

void guards()
{
    auto p = starter();
    auto bad = p;
    bad.engineering.fitted[Waymark].lasers[0] = 1;
    assert(!bad.valid()); // No revision budget on an untouched starter.
    bad.revision = 100;
    bad.engineering.fitted[Waymark].lasers[0] = 21;
    assert(!bad.valid());
    bad.engineering.fitted[Waymark].lasers[0] = 0;
    bad.engineering.fitted[Waymark].generators[2] = 1;
    assert(!bad.valid());
    bad = p;
    bad.revision = ProfileLimit;
    bad.engineering.stored[0][0] = 1;
    assert(!bad.valid()); // Fitted starter cannot also be stored.
    bad.engineering.stored[0][0] = UINT32_MAX;
    assert(!bad.valid());

    Input cmd;
    cmd.request = cmd.transaction = 1;
    cmd.action = unsigned(A::Engineer);
    cmd.manifest = laser.order(1);
    assert(cmd.valid());
    for (unsigned i = 0; i < cmd.manifest.size(); ++i)
    {
        auto forged = cmd;
        forged.manifest[i] = UINT32_MAX;
        assert(!forged.valid());
        order(p, A::Engineer, forged.manifest, R::Invalid);
    }
    cmd.batches = 2;
    assert(!cmd.valid());
    order(p, A::Engineer, laser.order(2), R::CopyChanged);
    order(p, A::Engineer, E::Item{2, Waymark, 0, 0, 1}.order(1), R::CopyChanged);
    p.credits = 249;
    order(p, A::Engineer, laser.order(1), R::InsufficientCredits);
    p.credits = 250;
    p.foundry.stock[4] = 0;
    p.cargo[4] = 20;
    order(p, A::Engineer, laser.order(1), R::NeedStock);
    p.foundry.stock = {0,0,0,2,1};
    order(p, A::Engineer, laser.order(1));
    assert(!p.credits && p.foundry.stock == Cargo{} && p.cargo[4] == 20);
    assert(applyStation(p, {}, {}, A::Engineer, 1, 1, 800, laser.order(1)) == R::Duplicate);
}

void copies()
{
    auto p = starter();
    E::Board board;
    assert(board.find(p).model == 1 && board.find(p, -1).model == 19 && board.find(p, 1).model == 6);
    order(p, A::BuyTern);
    order(p, A::StoreLaser);
    E::Item spare{1, E::Storage, 0, 0, 2};
    const auto payload = spare.order(11);
    order(p, A::Engineer, payload);
    order(p, A::Engineer, payload, R::CopyChanged);
    spare.copies = 1;
    order(p, A::FitCopy, spare.order(0)); // Explicit factory copy.
    assert(shipStats(p).damage == 65);
    order(p, A::FitTern); // Highest available grade.
    assert(near(shipStats(p).damage, 130.39) && !storedLaser(p, 1));
    order(p, A::BuyShip);
    order(p, A::SwitchShip);
    assert(!shipStats(p).lasers && near(shipStats(p, Waymark).damage, 130.39));
    E::Item parked{1, Waymark, 1, 11, 1};
    order(p, A::Engineer, parked.order(12));
    assert(!shipStats(p).damage && near(shipStats(p, Waymark).damage, 130.78));
    order(p, A(unsigned(A::SwitchShip) + Waymark));
    order(p, slotAction(true, 1, true));
    order(p, A::SwitchShip);
    spare.grade = 12;
    board.selected = E::key(spare);
    assert(board.find(p).grade == 12 && board.freeSlot(p, spare) == 0);
    order(p, A::FitCopy, spare.order(0));
    assert(near(shipStats(p).damage, 65.78) && shipStats(p, Waymark).damage == 65);
    assert(!storedLaser(p, 1) && !p.engineering.stored[0][11]);
}

void exchange()
{
    TradeStore::Journal journal;
    auto& a = journal.pilots[0];
    auto& b = journal.pilots[1];
    a.key[0] = 1;
    b.key[0] = 2;
    a.before = starter();
    a.before.credits = 100000;
    a.before.expedition.archive = a.before.expedition.signals = 7;
    auto item = ion;
    for (unsigned rank = 1; rank <= 8; ++rank)
    {
        order(a.before, A::Engineer, item.order(10 + rank));
        item.grade = 10 + rank;
    }
    constexpr unsigned code = FirstUpgrade + 18 * 20 + 17;
    const TradeOffer offers[2]{{0, {code}}, {}};
    assert(offers[0].batches() == 2 && TradeOffer::decode(offers[0].encode({}), 2) == offers[0]);
    assert(checkOffer(a.before, offers[0]) == TradeResult::NotStored);
    order(a.before, slotAction(false, 1, true));
    assert(checkOffer(a.before, {0, {19}}) == TradeResult::NotStored);
    assert(checkOffer(a.before, {0, {code, code}}) == TradeResult::NotStored);
    a.after = a.before;
    b.after = b.before = starter();
    assert(stageTrade(journal, offers, {a.before.revision, 0}) == TradeResult::Ok);
    assert(a.after.valid() && b.after.valid() && !storedGenerator(a.after, Generators::Ion));
    assert(b.after.engineering.stored[18][17] == 1 && b.after.revision == 9);
    E::Item traded{19, E::Storage, 0, 18, 1};
    order(b.after, A::Engineer, traded.order(19), R::NeedSurveys);
    order(b.after, A::FitCopy, traded.order(2));
    assert(near(shipStats(b.after).generators.boost, 92.28) && shipStats(b.after).generators.speed == 49);
    assert(!b.after.engineering.stored[18][17] && !storedGenerator(b.after, Generators::Ion));
}

void live()
{
    PilotAccount account;
    auto& p = account.profile;
    p = starter();
    p.credits = 100000;
    p.expedition.memories = 15;
    p.revision = 30;
    p.owned = p.fitted = 2;
    p.bay.slots[1] = 1;
    p.engineering.fitted[Waymark].lasers[1] = 13;
    p.engineering.fitted[Waymark].generators[0] = 15;
    p.engineering.fitted[Waymark].generators[1] = 20;
    p.generators.owned[Generators::VectorII] = 1;
    p.generators.slots[2] = Generators::VectorII;
    p.engineering.fitted[Waymark].generators[2] = 1;
    p.skills.levels[8] = 5;
    p.boosts.groups[LaserBoost] = {FoundryBalance::Violetite, 1};
    p.boosts.groups[EngineBoost] = {FoundryBalance::Sunsteel, 1, 59};
    assert(p.valid());
    account.production = p.foundry;
    Encounter scene;
    scene.fight.bind(0, 1);
    auto& pilot = scene.fight.pilots[0];
    account.equip(pilot, true);
    Ship ships[Capacity]{{1}};
    auto& ship = ships[0];
    ship.x = 17000;
    pilot.shield = 500;
    Input orderInput;
    orderInput.action = unsigned(A::Engineer);
    orderInput.request = 1;
    orderInput.transaction = p.revision + 1;
    orderInput.manifest = laser.order(1);
    assert(account.request(orderInput, ship, pilot, 0, 800) && account.result == R::Ok);
    assert(account.request(orderInput, ship, pilot, 0, 800) && p.credits == 99800 && pilot.shield == 500);
    assert(pilot.laserGrades[0] == 1 && p.foundry.stock[3] == 108);
    Input actions[Capacity]{};
    auto& cmd = actions[0];
    cmd.fire = cmd.target = cmd.encounter = cmd.boost = cmd.forward = 1;
    ship.vx = 10600;
    Prediction client;
    assert(client.reconcile(ship, 0, {}, pilot.boosts.groups[EngineBoost], pilot.baseStats));
    client.predict(cmd, {});
    // At this range the guard fires immediately. Give Recovery one clear
    // tick, then check the next tick's regeneration and incoming hit together.
    auto& guard = scene.fight.enemies[0];
    guard.reload = 2;
    scene.advance(ships, actions, {});
    assert(ship.speed == 4403 && ship.speed == client.ship.speed && ship.vx == client.ship.vx);
    assert(std::abs(ship.vx - 10515.6) < .01);
    const auto damage = 65.26 * 1.12 * 1.6 + 65. * 1.138;
    assert(pilot.rounds == 9998 && near(scene.fight.enemies[0].hull, 4000. - damage * .2));
    constexpr double recovery = 1000. * 1.02 / 720.;
    assert(!guard.shots && near(pilot.shield, 500. + recovery));
    assert(account.settle(pilot, true));
    auto view = observe(scene.fight, 0);
    account.describe(view);
    assert(validOwner(view, ship) && near(shipStats(ownerProfile(view)).damage, pilot.fittedDamage));
    view.engineering.fitted[Waymark].generators[2] = 0;
    assert(!validOwner(view, ship));
    const auto hull = pilot.hull;
    scene.advance(ships, actions, {});
    assert(guard.shots == 1 && !pilot.shield && pilot.shieldDelay == 360);
    assert(near(pilot.hull, hull - guard.stats().damage + 500. + 2. * recovery));
}
}

int main()
{
    paths();
    guards();
    copies();
    exchange();
    live();
}
