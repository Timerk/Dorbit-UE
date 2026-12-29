#pragma once

#include "../Source/Dorbit/PilotAccount.h"

namespace DorbitFlight::TradeStore
{
using Key = std::array<std::uint32_t, 4>;
struct Entry
{
    Key key{};
    StationProfile before{}, after{};
};

// One transient arena, one victory per tick. The last combat changes, item
// rolls and final profiles are fixed before publication. No RNG on recovery.
struct GateJournal
{
    static constexpr std::uint32_t Magic = 0x31564744; // DGV1
    std::uint32_t magic = Magic, version = StationStorage::Record{}.version;
    std::uint32_t winners = 0, map = 0, items = 0;
    Entry pilots[Capacity]{};
    StationProfile combat[Capacity]{};
    std::uint32_t checksum = 0;

    unsigned size() const { return winners; }
    std::uint32_t digest() const
    {
        return StationStorage::digestBytes(reinterpret_cast<const unsigned char*>(this), offsetof(GateJournal, checksum));
    }

    bool valid() const
    {
        if (magic != Magic || version != StationStorage::Record{}.version ||
            !winners || winners > Capacity || items >> winners || !GalaxyGates::find(map) ||
            checksum != digest()) return false;
        for (unsigned i = 0; i < winners; ++i)
        {
            const auto& entry = pilots[i];
            if (entry.key == Key{} || !entry.before.valid() || !combat[i].valid() ||
                combat[i].revision != entry.before.revision ||
                ProfileFile::checkChange(entry.before, combat[i]) != StationResult::Ok) return false;
            for (unsigned j = 0; j < i; ++j)
                if (entry.key == pilots[j].key) return false;
            auto expected = combat[i];
            if (!GalaxyGates::award(expected, map, (items >> i) & 1u) ||
                std::memcmp(&entry.after, &expected, sizeof(expected))) return false;
        }
        return true;
    }

    bool add(const Key& key, const PilotAccount& account, const SentinelPilot& state)
    {
        if (winners >= Capacity || account.kind != ProfileKind::Server ||
            !state.victory || (map && map != state.victory)) return false;
        auto& entry = pilots[winners];
        entry.key = key;
        entry.before = account.profile;
        combat[winners] = account.combatCheckpoint(state);
        entry.after = combat[winners];
        if (!GalaxyGates::award(entry.after, state.victory, state.wonItem)) return false;
        map = state.victory;
        if (state.wonItem) items |= 1u << winners;
        ++winners;
        return true;
    }
};

// Only the server tick constructs this list. Publish no victory to pilots
// or the shared relay network while the directory needs recovery.
struct GateWinners
{
    struct Pilot { Key key; PilotAccount* account; SentinelPilot* state; };
    Pilot pilots[Capacity]{};
    unsigned count = 0;

    template<class Commit>
    bool settle(Commit commit) const
    {
        if (!count || count > Capacity) return false;
        GateJournal journal{};
        for (unsigned i = 0; i < count; ++i)
        {
            const auto& p = pilots[i];
            if (!journal.add(p.key, *p.account, *p.state)) return false;
        }
        if (!commit(journal)) return false;
        for (unsigned i = 0; i < count; ++i)
        {
            auto& account = *pilots[i].account;
            const auto& entry = journal.pilots[i];
            account.profile = entry.after;
            account.production = entry.after.foundry;
            account.pendingTicks = 0;
            if (account.shared)
                account.shared->update(entry.after.campaign, entry.after.expedition, entry.before.expedition);
            account.finishVictory(*pilots[i].state);
        }
        return true;
    }
};
}
