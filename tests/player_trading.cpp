// Linux C++17 rules, private profile directory and interrupted trade recovery.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../Unreal/Server/PlayerTrading.h"
#include "../Unreal/Source/Dorbit/TradeDraft.h"
#include <cassert>
#include <filesystem>
#include <fstream>

namespace
{
using namespace DorbitFlight;
namespace fs = std::filesystem;
using namespace TradeStore;
using R = TradeResult;
using A = TradeAction;
const Key keys[] = {{10}, {20}, {30}};

struct Directory
{
    char name[32] = "trading-XXXXXX";
    Directory() { assert(mkdtemp(name)); }
    ~Directory() { fs::remove_all(name); }

    StationProfile load(int index) const
    {
        StationProfile profile;
        const auto file = path(name, keys[index]);
        const ProfileFile store{file.c_str(), ProfileKind::Server};
        assert(store.load(profile) == StationResult::Ok);
        return profile;
    }
};

void ledger()
{
    Journal journal;
    auto& a = journal.pilots[0];
    auto& b = journal.pilots[1];
    a.key = keys[0];
    b.key = keys[1];
    a.after.credits = 100;
    TradeOffer offers[2]{};
    std::uint32_t revisions[2]{};
    assert(stageTrade(journal, offers, revisions) == R::Empty);
    offers[0].credits = 100;
    b.key = a.key;
    assert(stageTrade(journal, offers, revisions) == R::Invalid);
    b.key = keys[1];
    revisions[1] = 1;
    assert(stageTrade(journal, offers, revisions) == R::Changed);
    revisions[1] = 0;
    b.after.credits = ProfileLimit;
    auto copy = journal;
    assert(stageTrade(copy, offers, revisions) == R::Limit);
    offers[1].credits = ProfileLimit;
    copy = journal;
    assert(stageTrade(copy, offers, revisions) == R::Ok);
    assert(copy.pilots[0].after.credits == ProfileLimit && copy.pilots[1].after.credits == 100);
    offers[0].credits = 101;
    assert(stageTrade(journal, offers, revisions) == R::Unaffordable);
    assert(checkOffer(a.after, {0, {1}}) == R::NotStored);
    assert(checkOffer(a.after, {0, {6}}) == R::NotStored);
    assert(checkOffer(a.after, {0, {0, 1}}) == R::Invalid);
    assert(checkOffer(a.after, {0, {29}}) == R::Invalid);
    assert(checkOffer(a.after, {0, {2, 1}}) == R::Invalid);
    assert(checkOffer(a.after, {UINT32_MAX}) == R::Invalid);
    // The starter laser and generators can leave only after being stored,
    // whether the Waymark is active or parked. All 12 units arrive intact.
    auto& p = a.after;
    p.revision = 15;
    p.yard.owned |= 1;
    assert(switchShip(p, 0) == ShipyardResult::Ok);
    assert(checkOffer(p, {0, {1}}) == R::NotStored);
    assert(checkOffer(p, {0, {19}}) == R::NotStored);
    p.yard.parked[Waymark] = {};
    p.kit.owned = {1, 1, 1};
    p.arms.owned = {1, 1};
    p.bay.owned[3] = 4;
    assert(p.valid());
    offers[0] = {0, {1, 5, 5, 5, 5, 6, 19, 20, 21, 22, 23, 24}};
    offers[1] = {};
    revisions[0] = 15;
    a.before = p;
    assert(TradeOffer::decode(offers[0].encode({3, 5, 7, 9})) == offers[0]);
    assert(stageTrade(journal, offers, revisions) == R::Ok);
    assert(p.valid() && b.after.valid() && !p.owned && !p.generators.owned[Generators::Ion]);
    assert(b.after.owned == 2 && b.after.generators.owned[Generators::Ion] == 2);
    assert(b.after.arms.owned[1] == 1 && b.after.kit.owned[2] == 1 && b.after.bay.owned[3] == 4);
    assert(applyStation(b.after, {}, {}, StationAction::BuyGenerator, b.after.revision + 1) == StationResult::Ok);
    assert(b.after.valid());
}

void controllerSubsets()
{
    // One of each configuration, in wire order. Every nonempty subset
    // must be transferable without changing any copy left behind.
    constexpr std::uint16_t codes[] = {24, 27, 28, 412, 413, 414, 415, 416, 417, 418};
    static_assert(std::size(codes) == Utilities::NoCopy);
    for (unsigned mask = 1; mask < (1u << std::size(codes)); ++mask)
    {
        Journal journal;
        auto& a = journal.pilots[0];
        auto& b = journal.pilots[1];
        a.key = keys[0];
        b.key = keys[1];
        a.before.revision = 10;
        a.before.kit.owned[2] = 2;
        a.before.utilities.owned = {0, 0, 6, 2};
        a.before.controllers.fill(1);
        a.after = a.before;
        TradeOffer offers[2]{};
        auto& gift = offers[0];
        for (unsigned i = 0; i < std::size(codes); ++i)
            if (mask & (1u << i)) gift.items[gift.size()] = codes[i];
        assert(TradeOffer::decode(gift.encode({}), gift.batches()) == gift);
        assert(stageTrade(journal, offers, {10, 0}) == R::Ok);
        journal.checksum = journal.digest();
        assert(journal.valid());
        ShipStock sender, recipient;
        assert(sender.load(a.after) && recipient.load(b.after));
        for (unsigned i = 0; i < std::size(codes); ++i)
        {
            const auto sent = (mask >> i) & 1u;
            assert(recipient.controllers[i] == sent && sender.controllers[i] == 1 - sent);
            auto p = sent ? b.after : a.after;
            assert(applyStation(p, {}, {}, StationAction(610 + i), p.revision + 1) == StationResult::Ok);
            const auto& c = Utilities::Controllers[i];
            const auto& fit = p.utilities.hulls[Waymark];
            if (c.bit == Utilities::Watchdog) assert(p.kit.controller && p.kit.enabled == c.enabled);
            else assert((fit.fitted & c.bit) && bool(fit.enabled & c.bit) == bool(c.enabled) && fit.pulse == c.pulse);
        }
    }
}

void controllerGift()
{
    Journal journal;
    auto& a = journal.pilots[0];
    auto& b = journal.pilots[1];
    a.key = keys[0];
    b.key = keys[1];
    auto& p = a.before;
    p.revision = 2;
    p.utilities.owned[2] = 2;
    for (auto action : {586u, 593u, 598u, 590u})
        assert(applyStation(p, {}, {}, StationAction(action), p.revision + 1) == StationResult::Ok);
    a.after = a.before;
    b.before.credits = 10000;
    b.after = b.before;
    const TradeOffer offers[2]{{0, {417}}, {}};
    assert(TradeOffer::decode(offers[0].encode({}), offers[0].batches()) == offers[0]);
    assert(checkOffer(p, {0, {417, 417}}) == R::NotStored);
    assert(checkOffer(p, {0, {27, 27}}) == R::NotStored);
    assert(checkOffer(p, {0, {27, 417}}) == R::Ok);
    assert(checkOffer(p, {0, {419}}) == R::Invalid);
    assert(stageTrade(journal, offers, {p.revision, 0}) == R::Ok);
    assert(checkOffer(a.after, offers[0]) == R::NotStored && checkOffer(a.after, {0, {27}}) == R::Ok);
    assert(checkOffer(b.after, offers[0]) == R::Ok && checkOffer(b.after, {0, {27}}) == R::NotStored);
    Directory dir;
    for (const auto& entry : journal.pilots)
    {
        const auto file = path(dir.name, entry.key);
        assert((ProfileFile{file.c_str(), ProfileKind::Server}.create(entry.before) == StationResult::Ok));
    }
    {
        Store writer(dir.name);
        assert(writer.openAndRecover() && writer.prepare(journal));
    }
    {
        Store restart(dir.name);
        assert(restart.openAndRecover());
    }
    auto sender = dir.load(0), recipient = dir.load(1);
    assert(same(sender, a.after) && same(recipient, b.after));
    for (auto* profile : {&sender, &recipient})
        assert(applyStation(*profile, {}, {}, StationAction(586), profile->revision + 1) == StationResult::Ok);
    assert(!sender.utilities.hulls[Waymark].enabled);
    assert(Utilities::supply(recipient) && !recipient.credits && !recipient.arms.pulse[0] && recipient.arms.pulse[1] == 10000);
}

void utilities()
{
    Journal journal;
    auto& a = journal.pilots[0];
    auto& b = journal.pilots[1];
    a.key = keys[0];
    b.key = keys[1];
    auto& p = a.before;
    p.revision = 4;
    p.utilities.owned = {1, 1, 1, 1};
    const TradeOffer offers[2]{{0, {25, 26, 27, 28}}, {}};
    assert(checkOffer(p, offers[0]) == R::Ok);
    for (auto action : {586u, 587u, 271u, 283u})
        assert(applyStation(p, {}, {}, StationAction(action), p.revision + 1) == StationResult::Ok);
    assert(checkOffer(p, offers[0]) == R::NotStored); // Parked controllers
    for (auto action : {284u, 590u, 591u})
        assert(applyStation(p, {}, {}, StationAction(action), p.revision + 1) == StationResult::Ok);
    a.after = a.before;
    assert(stageTrade(journal, offers, {p.revision, 0}) == R::Ok);
    assert(a.after.utilities.owned == Utilities::State{}.owned && b.after.utilities.owned == p.utilities.owned);
    assert(checkOffer(b.after, offers[0]) == R::Ok);
}

// Removing a unique starter and acquiring its replacement both count.
// Exercise tight revision budgets with either pilot sending the starter.
void starterSwaps()
{
    using S = StationAction;
    for (int sender : {0, 1})
    for (unsigned model : {1u, 6u, 19u, 0u})
    {
        Journal journal;
        TradeOffer offers[2]{};
        auto& a = journal.pilots[sender];
        auto& b = journal.pilots[1 - sender];
        a.key = keys[sender];
        b.key = keys[1 - sender];
        auto& outgoing = offers[sender];
        auto& incoming = offers[1 - sender];
        const auto order = [](StationProfile& p, S action)
        {
            assert(applyStation(p, {}, {}, action, p.revision + 1) == StationResult::Ok && p.valid());
        };
        if (!model || model == 1) order(a.before, S::StoreLaser);
        if (!model || model == 6) order(a.before, S::StoreGenerator);
        if (!model || model == 19) order(a.before, S(215));
        outgoing = model ? TradeOffer{0, {std::uint8_t(model)}} : TradeOffer{0, {1, 6, 19}};
        b.before.credits = 40000;
        const bool laser = model == 1;
        order(b.before, laser ? S(221) : S(123)); // Tern II or Vector I
        incoming.items[0] = laser ? 2 : 13;
        for (auto& e : journal.pilots) e.after = e.before;
        assert(stageTrade(journal, offers, {journal.pilots[0].before.revision,
            journal.pilots[1].before.revision}) == R::Ok);
        for (auto& e : journal.pilots)
            assert(e.after.valid() && e.after.revision == e.before.revision + outgoing.size() + 1);
        assert(checkOffer(a.after, incoming) == R::Ok && checkOffer(b.after, outgoing) == R::Ok);
        assert(checkOffer(a.after, outgoing) == R::NotStored);
        order(a.after, slotAction(laser, model == 19 ? 1 : 0, false, laser ? 1u : unsigned(Generators::VectorI)));
        if (!model || model == 1) order(b.after, slotAction(true, 1, false));
        if (!model || model == 6) order(b.after, slotAction(false, 2, false, Generators::WardI));
        if (!model || model == 19) order(b.after, slotAction(false, 3, false, Generators::Ion));
    }
}

void recovery()
{
    for (int installed = 0; installed <= 2; ++installed)
    {
        Directory dir;
        Journal journal;
        for (int i = 0; i < 2; ++i)
        {
            auto& e = journal.pilots[i];
            e.key = keys[i];
            e.before.credits = 1000;
            e.before.owned = 2;
            e.before.revision = 1;
            e.after = e.before;
            const auto file = path(dir.name, e.key);
            const ProfileFile profile{file.c_str(), ProfileKind::Server};
            assert(profile.create(e.before) == StationResult::Ok);
        }
        const TradeOffer offers[2]{{125, {1}}, {30}};
        assert(stageTrade(journal, offers, {1, 1}) == R::Ok);
        const auto pending = fs::path(dir.name) / "trade.pending";
        {
            Store store(dir.name), second(dir.name);
            assert(store.openAndRecover() && !second.openAndRecover());
            auto stale = journal;
            ++stale.pilots[1].before.credits;
            assert(store.commit(stale) == Outcome::Failed);
            auto altered = journal;
            altered.pilots[0].after.premium = !altered.pilots[0].before.premium;
            assert(store.commit(altered) == Outcome::Failed);
            // Block journal publication before any profile can be changed.
            fs::create_directory(pending);
            assert(store.commit(journal) == Outcome::Failed);
            fs::remove(pending);
            for (int i = 0; i < 2; ++i) assert(same(dir.load(i), journal.pilots[i].before));
            assert(store.prepare(journal));
            assert(store.commit(journal) == Outcome::Failed); // never overwrite a pending trade
            for (int i = 0; i < installed; ++i)
            {
                const auto& e = journal.pilots[i];
                auto current = e.before;
                const auto file = path(dir.name, e.key);
                const ProfileFile profile{file.c_str(), ProfileKind::Server};
                assert(profile.commit(current, e.after) == StationResult::Ok);
            }
        }
        // A divergent profile must block recovery before it can touch
        // even the first file. Put the original back to retry recovery.
        if (!installed)
        {
            const auto file = path(dir.name, keys[1]);
            const auto backup = file + ".backup";
            fs::rename(file, backup);
            auto conflict = journal.pilots[1].before;
            ++conflict.credits;
            const ProfileFile profile{file.c_str(), ProfileKind::Server};
            assert(profile.create(conflict) == StationResult::Ok);
            Store blocked(dir.name);
            assert(!blocked.openAndRecover() && fs::exists(pending));
            assert(same(dir.load(0), journal.pilots[0].before) && same(dir.load(1), conflict));
            fs::rename(backup, file);
        }
        // Simulate process loss before either, between, or after both renames.
        for (int restart = 0; restart < 2; ++restart)
        {
            Store store(dir.name);
            assert(store.openAndRecover() && !fs::exists(pending));
            for (int i = 0; i < 2; ++i) assert(same(dir.load(i), journal.pilots[i].after));
            assert(store.commit(journal) == Outcome::Failed);
        }
        std::ofstream(pending, std::ios::binary) << "damaged";
        Store broken(dir.name);
        assert(!broken.openAndRecover() && fs::exists(pending));
        for (int i = 0; i < 2; ++i) assert(same(dir.load(i), journal.pilots[i].after));
    }
}

// Fail the second profile installation only after the real journal has
// reached disk. The first file must already contain the hunt payout.
StationResult failSecond(const char* file, const StationStorage::Record& record, bool replace)
{
    static int writes = 0;
    if (++writes == 2) return StationResult::IoError;
    return StationStorage::publish(file, record, replace);
}

void pendingPayout(bool interrupt)
{
    Directory dir;
    PilotAccount accounts[2];
    SentinelPilot pilots[2];
    PlayerTrading desk;
    Ship ships[2]{{10}, {11}};
    for (int i = 0; i < 2; ++i)
    {
        StationProfile initial;
        initial.credits = i ? 1000 : ProfileLimit;
        initial.jobs.tracked = 1;
        initial.jobs.steps[1] = 3;
        initial.gates.gates[0] = {7, GalaxyGates::SignalState::Active, 2};
        initial.expedition.signals = initial.expedition.archive = 15;
        initial.expedition.legs[0] = 3 + i;
        initial.expedition.memories = 1u << i;
        for (unsigned action : {540u, 541u, 551u})
            assert(applyStation(initial, {}, {}, StationAction(action), initial.revision + 1) == StationResult::Ok);
        initial.hunt.progress = 1;
        if (!i) Hunts::find(initial, Species::Sentinel)->progress = 2;
        const auto file = path(dir.name, keys[i]);
        ProfileFile storage{file.c_str(), ProfileKind::Server};
        assert(storage.create(initial) == StationResult::Ok && accounts[i].open(file, ProfileKind::Server));
        accounts[i].equip(pilots[i], true);
        desk.bind(i, ships[i], keys[i], accounts[i], pilots[i]);
    }
    const auto pending = fs::path(dir.name) / "trade.pending";
    {
        Store store(dir.name, interrupt ? failSecond : StationStorage::publish);
        assert(store.openAndRecover());
        auto send = [&](int slot, A action, TradeOffer offer = {}, Outcome expected = Outcome::Saved)
        {
            const auto view = desk.describe(slot, 0);
            Input input;
            input.action = unsigned(action);
            input.request = accounts[slot].handled + 1;
            input.transaction = view.version;
            input.manifest = action == A::Invite ? Cargo{11} : offer.encode(view.token);
            assert(input.valid() && desk.request(slot, input, 0, store) == expected);
        };
        send(0, A::Invite);
        send(1, A::Join);
        send(0, A::Offer, {5000});
        send(0, A::Confirm);
        const auto review = desk.describe(0, 0);
        send(1, A::Confirm, {}, interrupt ? Outcome::NeedsRecovery : Outcome::Saved);
        assert(fs::exists(pending) == interrupt);
        assert(dir.load(0).credits == ProfileLimit - 500 && dir.load(1).credits == (interrupt ? 1000u : 6000u));
        for (int i = 0; i < 2; ++i)
        {
            assert(desk.describe(i, 0).result == R::Completed);
            assert(pilots[i].credits == (i ? 6000u : ProfileLimit - 500));
            assert(pilots[i].points == (i ? 0u : 2u) && Hunts::count(pilots[i]) == (i ? 3 : 2));
            assert(!accounts[i].inventoryChanged(pilots[i]));
        }
        if (!interrupt)
        {
            Input late;
            late.action = unsigned(A::Cancel);
            late.request = accounts[0].handled + 1;
            late.transaction = review.version;
            late.manifest = TradeOffer{}.encode(review.token);
            assert(desk.request(0, late, 1, store) == Outcome::Saved);
            assert(accounts[0].handled == late.request && desk.describe(0, 1).result == R::Completed);
            // Make room for a second payment and force another checkpoint.
            pilots[0].credits -= 5000;
            accounts[0].progress(ships[0], pilots[0]);
            assert(accounts[0].settle(pilots[0]) && pilots[0].points == 2);
        }
    }
    for (int restart = 0; restart < 2; ++restart)
    {
        Store store(dir.name);
        assert(store.openAndRecover() && !fs::exists(pending));
        for (int i = 0; i < 2; ++i)
        {
            PilotAccount resumed;
            assert(resumed.open(path(dir.name, keys[i]), ProfileKind::Server));
            const auto& p = resumed.profile;
            assert(same(p, accounts[i].profile) && p.revision == 4);
            assert(p.credits == (i ? 6000u : ProfileLimit - (interrupt ? 500 : 5500)));
            assert(p.points == (i ? 0u : 2u) && Hunts::count(p) == (i ? 3 : 2));
            assert(p.jobs.tracked == 1 && p.jobs.steps[1] == 3 && p.gates.gates[0].progress == 2);
            assert(p.expedition.memories == (1u << i));
            assert(p.expedition.archive == 15 && p.expedition.legs[0] == 3u + i);
            assert(Hunts::find(p, Species::Scout)->progress == 1 && Hunts::find(p, Species::Custodian));
        }
    }
}

void lifecycle()
{
    Directory dir;
    Store store(dir.name);
    assert(store.openAndRecover());
    PlayerTrading desk;
    PilotAccount accounts[3];
    SentinelPilot pilots[3];
    Ship ships[3];
    for (int i = 0; i < 3; ++i)
    {
        assert(accounts[i].open(path(dir.name, keys[i]), ProfileKind::Server, PilotStart::Automation));
        accounts[i].equip(pilots[i], true);
        ships[i].id = 10 + i;
        desk.bind(i, ships[i], keys[i], accounts[i], pilots[i]);
    }
    std::int64_t now = 1000;
    auto view = [&](int i) {
        const auto v = desk.describe(i, now);
        assert(v.valid(ships[i].id));
        return v;
    };
    auto send = [&](int i, A action, TradeOffer offer = TradeOffer{}) {
        Input input;
        input.request = accounts[i].handled + 1;
        input.action = std::uint32_t(action);
        input.transaction = view(i).version;
        input.life = ships[i].life;
        input.manifest = action == A::Invite ? Cargo{11} : offer.encode(view(i).token);
        assert(input.valid());
        assert(desk.request(i, input, now, store) == Outcome::Saved);
        assert(desk.request(i, input, now, store) == Outcome::Saved); // retransmission
    };
    auto start = [&] {
        send(0, A::Invite);
        assert(view(0).partner == 11 && view(1).partner == 10 && !view(2).partner);
        send(1, A::Join);
        assert(view(0).joined);
    };
    send(0, A::List);
    assert(view(0).candidates[1] == 12);
    send(0, A::Invite);
    desk.tick(now += 120000);
    assert(view(1).result == R::Expired);
    start();
    send(0, A::Confirm);
    assert(view(0).result == R::Empty);
    send(0, A::Offer, {18000});
    send(0, A::Confirm);
    send(1, A::Offer, {1});
    assert(!view(0).confirmed);
    --accounts[0].profile.credits;
    send(1, A::Confirm);
    assert(view(0).result == R::Changed && !view(1).partner);
    ++accounts[0].profile.credits;
    start();
    ships[0].map = 1;
    desk.bind(0, ships[0], keys[0], accounts[0], pilots[0]);
    desk.tick(now);
    assert(view(1).joined);
    // A real local relay starts a new life without changing sectors or
    // inventory revisions. Cancel the offer before a partner can confirm it.
    send(0, A::Offer, {50});
    send(0, A::Confirm);
    Expedition::Network construction;
    construction.update({Campaign::Count, 0, Campaign::Channel::Public}, {});
    accounts[0].shared = &construction;
    SectorRoutes::place(ships[0], Expedition::location(1, Expedition::Hub));
    Input jump;
    jump.action = unsigned(StationAction::Jump);
    jump.request = accounts[0].handled + 1;
    jump.batches = 2;
    assert(jump.valid() && accounts[0].request(jump, ships[0], pilots[0], 0, 600));
    assert(accounts[0].result == StationResult::Ok && ships[0].map == 1 && ships[0].life == 1);
    desk.bind(0, ships[0], keys[0], accounts[0], pilots[0]);
    desk.tick(now);
    assert(view(1).result == R::LostShip && view(0).result == R::LostShip);
    assert(dir.load(0).credits == 18000 && dir.load(1).credits == 18000);
    start();
    pilots[1].respawn = 1;
    desk.tick(now);
    assert(view(0).result == R::LostShip);
    pilots[1].respawn = 0;
    start();
    send(0, A::Offer, {50});
    send(0, A::Confirm);
    desk.leave(1);
    assert(view(0).result == R::Disconnected);
    desk.bind(1, ships[1], keys[1], accounts[1], pilots[1]);
    assert(!view(1).partner && view(1).result == R::Ok);
    start();
    send(0, A::Offer, {50});
    send(0, A::Confirm);
    send(1, A::Confirm);
    assert(view(0).result == R::Completed && view(1).result == R::Completed);
    assert(dir.load(0).credits == 17950 && dir.load(1).credits == 18050);
    assert(pilots[0].credits == 17950 && pilots[1].credits == 18050);
}

void editor()
{
    TradeView list;
    list.candidates = {11, 12};
    assert(list.valid(10) && !list.valid(11));
    list.candidates = {11, 11};
    assert(!list.valid(10));
    list.candidates = {0, 12};
    assert(!list.valid(10));
    TradeDraft draft;
    TradeView view;
    draft.close(view, 8);
    view.partner = 20;
    view.token[0] = 1;
    view.invitation = 8;
    assert(draft.withdraw(view));
    draft.close({}, 8);
    view.invitation = 0;
    view.token[0] = 2;
    assert(!draft.withdraw(view));
    view.joined = 1;
    view.other.credits = 10;
    draft.open = true;
    draft.refresh(view);
    draft.presented(view);
    assert(draft.canConfirm(view));
    ++view.version;
    view.other.credits = 1;
    draft.refresh(view);
    assert(!draft.canConfirm(view));
    draft.presented(view);
    assert(draft.canConfirm(view));
    draft.model = 4;
    draft.adjust(true, 1);
    draft.adjust(true, 1);
    assert(draft.offer.size() == 1 && !draft.canConfirm(view));
    draft.model = 1;
    draft.adjust(true, 2);
    assert(draft.offer.valid() && draft.offer.items[0] == 1);
    draft.adjust(false, 2);
    assert(draft.offer.items[0] == 4);
    view.own = draft.offer;
    assert(draft.canConfirm(view));
    view.confirmed = 1;
    assert(!draft.canConfirm(view));
    // The main menu can cover an already confirmed exchange. A later
    // acknowledgement must still yield exactly one matching cancellation.
    draft.close(view, 0);
    assert(!draft.open && !draft.canConfirm(view));
    draft.refresh(view);
    assert(draft.withdraw(view));
    assert(!draft.withdraw(view));
    draft.open = true;
    view.token[0] = 3;
    view.own = {};
    draft.refresh(view);
    assert(draft.offer.empty());
}
}

int main()
{
    ledger();
    utilities();
    starterSwaps();
    controllerSubsets();
    controllerGift();
    pendingPayout(false);
    pendingPayout(true);
    recovery();
    lifecycle();
    editor();
}
