// Portable authority and Linux trade ledger. Run in a disposable directory.
#include "../Unreal/Server/PlayerTrading.h"
#include <cassert>
#include <cstdio>

namespace
{
using namespace DorbitFlight;
using A = StationAction;
using R = StationResult;
constexpr auto vectorI = A(unsigned(A::BuyGenerator) + Generators::VectorI);

void reject(StationProfile& p, A action, unsigned count, R expected, unsigned sequence = 1, Cargo payload = {})
{
    const auto before = p;
    assert(applyStation(p, {}, {}, action, sequence, count, 0, payload) == expected);
    assert(!std::memcmp(&before, &p, sizeof(p)));
}

void catalog(A action, unsigned price, bool laser, unsigned model)
{
    Input request;
    request.action = unsigned(action);
    request.request = request.transaction = 1;
    StationProfile p;
    p.credits = ProfileLimit;
    for (unsigned count : {0u, 1000u, 10000u, UINT32_MAX})
    {
        request.batches = count;
        assert(!request.valid());
        reject(p, action, count, R::Invalid);
    }
    request.batches = 999;
    assert(request.valid());
    request.manifest[0] = 1;
    assert(!request.valid());
    reject(p, action, 999, R::Invalid, 1, request.manifest);
    if (!price)
    {
        reject(p, action, 999, laser ? R::RewardLaser : R::UnavailableGenerator);
        return;
    }
    for (unsigned count : {1u, 12u, 999u})
    {
        p = {};
        const auto cost = price * count;
        p.credits = cost - 1;
        const auto shortByOne = Equipment::quote(price, count, p.credits);
        assert(!shortByOne.affordable() && shortByOne.total == cost && shortByOne.shortfall == 1);
        reject(p, action, count, R::InsufficientCredits);
        p.credits = cost;
        const auto exact = Equipment::quote(price, count, p.credits);
        assert(exact.affordable() && exact.total == cost && !exact.remaining);
        reject(p, action, count, R::OutOfSequence, 2);
        assert(applyStation(p, {}, {}, action, 1, count) == R::Ok);
        assert(!p.credits && p.revision == 1 && p.valid());
        assert((laser ? storedLaser(p, model + 1) : storedGenerator(p, model)) == count);
        assert(p.fitted == 1 && p.generators.slots == Generators{}.slots && p.bay.slots == LaserBay{}.slots);
        reject(p, action, count, R::Duplicate);
        reject(p, action, 1, R::Duplicate);
        --p.revision;
        assert(!p.valid());
    }
}

void bounds()
{
    assert(Equipment::select(1, -10, 2000, 0, false, false) == 1);
    assert(Equipment::select(1, 10, 2000, 0, false, false) == 11);
    assert(Equipment::select(998, 10, 2000, 0, false, false) == 999);
    assert(Equipment::select(998, 1, 2000, 0, true, false) == 1);
    assert(Equipment::select(1, 0, 2000, 1999, false, true) == 1);
    assert(Equipment::select(1, 0, 2000, 9000, false, true) == 4);
    assert(Equipment::select(1, 0, 2000, ProfileLimit, false, true) == 999);
    assert(Equipment::select(1, 0, 0, ProfileLimit, false, true) == 1);
    assert(!Equipment::quote(UINT32_MAX, 999, ProfileLimit).affordable());
    assert(!Equipment::quote(1, UINT32_MAX, ProfileLimit).affordable());
    assert(Equipment::quote(2000, 9, 18500).remaining == 500);
    StationProfile p;
    p.credits = ProfileLimit;
    p.owned += 999;
    p.generators.owned[Generators::WardI] += 999;
    p.revision = 1;
    assert(!p.valid());
    ++p.revision;
    assert(p.valid());
    ++p.owned;
    assert(!p.valid());
    ++p.revision;
    assert(p.valid());
    ++p.generators.owned[Generators::WardI];
    assert(!p.valid());
    ++p.revision;
    assert(p.valid());
    for (auto* unavailable : {&p.bay.owned.back(), &p.generators.owned[Generators::WardIV],
         &p.generators.owned[Generators::Ion]})
    {
        *unavailable += 2;
        ++p.revision;
        assert(!p.valid());
        ++p.revision;
        assert(p.valid());
    }
    p.revision = ProfileLimit - 1;
    p.owned = ProfileLimit;
    p.generators.owned[Generators::VectorI] = ProfileLimit - 1;
    assert(p.valid());
    reject(p, A::BuyTern, 2, R::Invalid, ProfileLimit);
    reject(p, vectorI, 2, R::Invalid, ProfileLimit);
    p.owned = UINT32_MAX;
    assert(!p.valid());
    p.owned = 1;
    p.generators.owned[Generators::VectorI] = UINT32_MAX;
    assert(!p.valid());
}

void restart(ProfileKind kind)
{
    const char* path = "equipment-orders.profile";
    ProfileFile file{path, kind};
    StationProfile p;
    p.credits = 12 * TernPrice + 9 * 2000;
    assert(file.create(p) == R::Ok);
    assert(file.transact(p, {}, {}, A::BuyTern, 1, 12) == R::Ok);
    PilotAccount account;
    assert(account.open(path, kind) && account.profile.owned == 13 && account.profile.credits == 18000);
    Encounter scene;
    scene.fight.bind(0, 1);
    auto& pilot = scene.fight.pilots[0];
    account.equip(pilot);
    Ship ship{1};
    Input request;
    request.action = unsigned(vectorI);
    request.request = 1;
    request.transaction = 2;
    request.batches = 9;
    request.life = ship.life;
    assert(request.valid() && account.request(request, ship, pilot, 0) && account.result == R::Ok);
    EncounterView view;
    account.describe(view);
    assert(ownerProfile(view).valid() && view.revision == 2 && view.stored == 12 && !pilot.credits);
    PilotAccount resumed;
    assert(resumed.open(path, kind) && resumed.request(request, ship, pilot, 0) && resumed.result == R::Duplicate);
    const auto& saved = resumed.profile;
    assert(!saved.credits && saved.revision == 2 && storedGenerator(saved, Generators::VectorI) == 9);
    assert(std::remove(path) == 0);
}

void transfer()
{
    TradeStore::Journal journal;
    auto& seller = journal.pilots[0];
    auto& buyer = journal.pilots[1];
    seller.key = {1};
    buyer.key = {2};
    auto& p = seller.before;
    p.credits = 12 * TernPrice + 250;
    assert(p.foundry.advance(800));
    p.foundry.stock = {0,0,0,2,1};
    assert(applyStation(p, {}, {}, A::BuyLaser, 1, 11) == R::Ok);
    const Engineering::Item spare{1, Engineering::Storage, 0, 0, 11};
    assert(applyStation(p, {}, {}, A::Engineer, 2, 1, 800, spare.order(1)) == R::Ok);
    assert(applyStation(p, {}, {}, A::BuyTern, 3) == R::Ok && !p.credits && p.valid());
    assert(p.engineering.count(1, 0, 12) == 11 && p.engineering.count(1, 1, 12) == 1);
    assert(applyStation(p, {}, {}, A::FitTern, 4) == R::Ok && p.engineering.fitted[Waymark].lasers[1] == 1);
    seller.after = p;
    const TradeOffer offers[2]{{0, {1}}, {}};
    assert(stageTrade(journal, offers, {4,0}) == TradeResult::Ok);
    assert(seller.after.valid() && buyer.after.valid());
    assert(storedLaser(seller.after, 1) == 10 && storedLaser(buyer.after, 1) == 1);
    assert(seller.after.engineering.fitted[Waymark].lasers[1] == 1 && buyer.after.engineering.best(1) == 0);
}
}

int main()
{
    catalog(A::BuyTern, TernPrice, true, 0);
    for (unsigned i = 0; i < LaserCatalog.size(); ++i)
        catalog(A(unsigned(A::BuyLaser) + i), LaserCatalog[i].price, true, i);
    for (unsigned i = 0; i < GeneratorCatalog.size(); ++i)
        catalog(A(unsigned(A::BuyGenerator) + i), GeneratorCatalog[i].price, false, i);
    bounds();
    restart(ProfileKind::Offline);
    restart(ProfileKind::Server);
    transfer();
}
