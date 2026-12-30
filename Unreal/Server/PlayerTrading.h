#pragma once

#include "../Source/Dorbit/PilotAccount.h"
#include "TradeStore.h"
#include <sys/random.h>

namespace DorbitFlight
{
inline TradeResult checkOffer(const StationProfile& profile, const TradeOffer& offer)
{
    if (!offer.valid()) return TradeResult::Invalid;
    if (offer.credits > profile.credits) return TradeResult::Unaffordable;
    ShipStock stock;
    if (!stock.load(profile)) return TradeResult::Invalid;
    for (auto model : offer.items)
    {
        if (!model) break;
        if (offer.count(model) > tradeAvailable(stock, profile.engineering, model)) return TradeResult::NotStored;
    }
    return TradeResult::Ok;
}

inline std::uint32_t& tradeUnits(StationProfile& profile, unsigned model)
{
    if (model == 1) return profile.owned;
    if (model <= TradeGenerators) return profile.bay.owned[model - 2];
    if (model <= TradeRacks) return profile.generators.owned[model - TradeGenerators - 1];
    if (model <= TradeExtras) return profile.arms.owned[model - TradeRacks - 1];
    if (model > TradeUtilities) return profile.utilities.owned[model - TradeUtilities - 1];
    return profile.kit.owned[model - TradeExtras - 1];
}

// Recheck the entire pair at the ledger boundary. Incoming credits and
// items cannot fund an outgoing offer. Only staged copies are modified.
inline TradeResult stageTrade(TradeStore::Journal& journal, const TradeOffer (&offers)[2],
    const std::uint32_t (&revisions)[2])
{
    using R = TradeResult;
    if (journal.pilots[0].key == journal.pilots[1].key) return R::Invalid;
    for (int i = 0; i < 2; ++i)
    {
        const auto& entry = journal.pilots[i];
        if (entry.key == TradeStore::Key{} || !entry.after.valid() ||
            entry.before.revision != revisions[i] || entry.after.revision != revisions[i]) return R::Changed;
        const auto result = checkOffer(entry.after, offers[i]);
        if (result != R::Ok) return result;
    }
    if (offers[0].empty() && offers[1].empty()) return R::Empty;
    for (int i = 0; i < 2; ++i)
    {
        auto& next = journal.pilots[i].after;
        const auto& incoming = offers[1-i];
        next.credits -= offers[i].credits;
        if (incoming.credits > ProfileLimit - next.credits) return R::Limit;
        next.credits += incoming.credits;
        // Shipyard save validation budgets one revision per acquisition.
        // Count outgoing units as well, including gifts of unique starters.
        auto steps = (std::max)(1u, incoming.size() + offers[i].size());
        // Incoming grades carry their own revision budget. A fresh pilot
        // may receive a +10 copy without having engineered it personally.
        for (auto code : incoming.items) steps += Engineering::level(tradeGrade(code));
        if (steps > ProfileLimit - next.revision) return R::Limit;
        next.revision += steps;
        for (auto code : offers[i].items) if (code)
        {
            const auto model = tradeModel(code);
            --tradeUnits(next, model);
            if (code >= EndUpgrade) --next.controllers[code - EndUpgrade];
            if (auto grade = tradeGrade(code)) --next.engineering.stored[model - 1][grade - 1];
        }
        for (auto code : incoming.items) if (code)
        {
            const auto model = tradeModel(code);
            ++tradeUnits(next, model);
            if (code >= EndUpgrade) ++next.controllers[code - EndUpgrade];
            if (auto grade = tradeGrade(code)) ++next.engineering.stored[model - 1][grade - 1];
        }
        // Net credits are final. Include newly affordable payouts in the
        // same durable exchange, even when installation requires recovery.
        Hunts::settle(next);
        if (!next.valid()) return R::Limit;
    }
    return R::Ok;
}

class PlayerTrading
{
    using R = TradeResult;
    using A = TradeAction;
    using Outcome = TradeStore::Outcome;

    struct Peer
    {
        TradeStore::Key key{};
        std::uint32_t id = 0, life = 0;
        PilotAccount* account = nullptr;
        SentinelPilot* combat = nullptr;
        bool available() const { return id && combat && !combat->respawn && combat->hull > 0; }
    };
    struct Session
    {
        TradeToken token{};
        int slots[2]{};
        std::uint32_t lives[2]{}, revisions[2]{};
        std::uint32_t invitation = 0, version = 0;
        TradeOffer offers[2]{};
        bool confirmed[2]{};
        std::int64_t expires = 0;
    };
    // Indexed by inviter. Both slots point to one session, including while
    // waiting for an answer. Disconnect detaches them before slot reuse.
    Session sessions[Capacity]{};
    Session* current[Capacity]{};
    Peer peers[Capacity]{};
    R results[Capacity]{};
    bool browsing[Capacity]{};

    void finish(Session& trade, R result)
    {
        for (int slot : trade.slots)
        {
            current[slot] = nullptr;
            results[slot] = result;
        }
        trade = {};
    }

    R check(const Session& trade, std::int64_t now) const
    {
        if (now >= trade.expires) return R::Expired;
        for (int i = 0; i < 2; ++i)
        {
            const auto& peer = peers[trade.slots[i]];
            if (!peer.available() || peer.life != trade.lives[i]) return R::LostShip;
            const auto& profile = peer.account->profile;
            if (profile.revision != trade.revisions[i] || checkOffer(profile, trade.offers[i]) != R::Ok)
                return R::Changed;
        }
        return R::Ok;
    }

    Outcome complete(Session& trade, TradeStore::Store& store)
    {
        TradeStore::Journal journal{};
        for (int i = 0; i < 2; ++i)
        {
            const auto& peer = peers[trade.slots[i]];
            auto& entry = journal.pilots[i];
            entry = {peer.key, peer.account->profile, peer.account->checkpoint()};
            entry.after.boosts = peer.combat->boosts; // include unflushed timer ticks
        }
        const auto result = stageTrade(journal, trade.offers, trade.revisions);
        if (result != R::Ok)
        {
            finish(trade, result);
            return Outcome::Saved;
        }
        const auto outcome = store.commit(journal);
        if (outcome == Outcome::Failed) return outcome;
        for (int i = 0; i < 2; ++i)
        {
            const auto& peer = peers[trade.slots[i]];
            const auto& next = journal.pilots[i].after;
            peer.account->profile = next;
            peer.account->pendingTicks = 0;
            // Trading never changes a fitting, cooldown or launcher reservation.
            peer.combat->credits = next.credits;
            peer.combat->points = next.points;
            peer.combat->hunt = next.hunt;
            peer.combat->hunts = next.hunts;
            peer.combat->kit.owned = next.kit.owned;
        }
        finish(trade, R::Completed);
        return outcome;
    }

    R invite(int slot, std::uint32_t id, std::uint32_t request, std::int64_t now)
    {
        int partner = 0;
        while (partner < Capacity && peers[partner].id != id) ++partner;
        if (!id || partner == slot || partner == Capacity || !peers[partner].available()) return R::Invalid;
        if (current[slot] || current[partner]) return R::Busy;
        auto& trade = sessions[slot];
        if (getrandom(trade.token.data(), sizeof(trade.token), 0) != ssize_t(sizeof(trade.token)) ||
            trade.token == TradeToken{}) return R::Invalid;
        trade.slots[0] = slot;
        trade.slots[1] = partner;
        trade.invitation = request;
        trade.expires = now + TradeSeconds * 1000;
        for (int i = 0; i < 2; ++i)
        {
            const auto s = trade.slots[i];
            trade.revisions[i] = peers[s].account->profile.revision;
            trade.lives[i] = peers[s].life;
            current[s] = &trade;
            results[s] = R::Ok;
        }
        return R::Ok;
    }

public:
    void bind(int slot, const Ship& ship, const TradeStore::Key& key, PilotAccount& account, SentinelPilot& combat)
    {
        if (peers[slot].id != ship.id) leave(slot);
        peers[slot] = {key, ship.id, ship.life, &account, &combat};
    }

    void leave(int slot)
    {
        if (current[slot]) finish(*current[slot], R::Disconnected);
        peers[slot] = {};
        results[slot] = R::Ok;
        browsing[slot] = false;
    }

    void tick(std::int64_t now)
    {
        for (auto& trade : sessions)
        {
            if (!trade.invitation) continue;
            const auto result = check(trade, now);
            if (result != R::Ok) finish(trade, result);
        }
    }

    Outcome request(int slot, const Input& input, std::int64_t now, TradeStore::Store& store)
    {
        auto& peer = peers[slot];
        if (!peer.id || !tradeAction(input.action) || input.request <= peer.account->handled) return Outcome::Saved;
        peer.account->handled = input.request;
        auto& result = results[slot];
        const auto refuse = [&](R reason) { result = reason; return Outcome::Saved; };
        const auto action = A(input.action);
        const auto& data = input.manifest;
        if (action == A::List)
        {
            if (input.transaction || data != Cargo{}) return refuse(R::Invalid);
            browsing[slot] = true;
            return Outcome::Saved;
        }
        // Escape and the partner's final confirmation can cross in flight.
        // Acknowledge the late request without replacing the saved receipt.
        if (!current[slot] && result == R::Completed && action != A::Invite) return Outcome::Saved;
        if (!peer.available() || input.life != peer.life) return refuse(R::LostShip);
        if (action == A::Invite)
        {
            if (input.transaction || data != Cargo{data[0]}) return refuse(R::Invalid);
            result = invite(slot, data[0], input.request, now);
            return Outcome::Saved;
        }
        auto* trade = current[slot];
        if (!trade || trade->token != TradeToken{data[0], data[1], data[2], data[3]}) return refuse(R::Inactive);
        if (action != A::Offer && data != TradeOffer{}.encode(trade->token)) return refuse(R::Invalid);
        if (action == A::Cancel)
        {
            finish(*trade, R::Cancelled);
            return Outcome::Saved;
        }
        const auto state = check(*trade, now);
        if (state != R::Ok)
        {
            finish(*trade, state);
            return Outcome::Saved;
        }
        if (trade->version != input.transaction) return refuse(R::Stale);
        const int side = slot == trade->slots[0] ? 0 : 1;
        if (action == A::Join && side && !trade->version) ++trade->version;
        else if (!trade->version) return refuse(R::Waiting);
        else if (action == A::Offer)
        {
            if (!input.batches || input.batches > 4096) return refuse(R::Invalid);
            const auto offer = TradeOffer::decode(data, input.batches);
            const auto blocker = checkOffer(peer.account->profile, offer);
            if (blocker != R::Ok) return refuse(blocker);
            if (!(trade->offers[side] == offer))
            {
                trade->offers[side] = offer;
                ++trade->version;
                trade->confirmed[0] = trade->confirmed[1] = false;
            }
        }
        else if (action == A::Confirm)
        {
            if (trade->offers[0].empty() && trade->offers[1].empty()) return refuse(R::Empty);
            trade->confirmed[side] = true;
            if (trade->confirmed[1-side]) return complete(*trade, store);
        }
        else return refuse(R::Invalid);
        trade->expires = now + TradeSeconds * 1000;
        result = R::Ok;
        return Outcome::Saved;
    }

    TradeView describe(int slot, std::int64_t now) const
    {
        TradeView view{};
        view.result = results[slot];
        const auto* trade = current[slot];
        if (!trade)
        {
            unsigned count = 0;
            if (browsing[slot])
                for (int s = 0; s < Capacity; ++s)
                    if (s != slot && peers[s].available() && !current[s]) view.candidates[count++] = peers[s].id;
            return view;
        }
        const int side = slot == trade->slots[0] ? 0 : 1;
        view.token = trade->token;
        view.version = trade->version;
        view.partner = peers[trade->slots[1-side]].id;
        view.invitation = side ? 0 : trade->invitation;
        view.joined = trade->version != 0;
        view.confirmed = trade->confirmed[side];
        view.otherConfirmed = trade->confirmed[1-side];
        view.seconds = std::uint32_t((trade->expires - now + 999) / 1000);
        view.own = trade->offers[side];
        view.other = trade->offers[1-side];
        return view;
    }
};
}
