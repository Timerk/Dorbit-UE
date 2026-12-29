// C++17 portable staging checks and Linux interrupted directory recovery.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../Unreal/Server/GateRewards.h"
#include <cassert>
#ifndef _WIN32
#include "../Unreal/Server/TradeStore.h"
#include <filesystem>
#include <fstream>
#endif

namespace
{
using namespace DorbitFlight;
using namespace TradeStore;

struct Crew
{
    PilotAccount account[Capacity];
    SentinelPilot state[Capacity];
    GateWinners team;

    Crew(unsigned count, GalaxyGates::Id map)
    {
        for (unsigned i = 0; i < count; ++i)
        {
            auto& pilot = account[i];
            pilot.kind = ProfileKind::Server;
            pilot.profile.credits = 100 + i;
            pilot.profile.premium = i == 1;
            pilot.equip(state[i], true);
            state[i].victory = map;
            state[i].wonItem = i % 2 == 0;
            state[i].credits += 8;
            --state[i].rounds;
            team.pilots[team.count++] = {{10 + i}, &pilot, &state[i]};
        }
    }
};

void staging()
{
    for (const auto& gate : GalaxyGates::Catalog)
    {
        Crew crew(Capacity, gate.map);
        const auto check = [&](GateJournal& journal)
        {
            journal.checksum = journal.digest();
            assert(journal.valid());
            auto& a = journal.pilots[0];
            auto& b = journal.pilots[1];
            assert(a.after.credits == 108 + gate.reward.credits && a.after.revision == 1);
            assert(a.after.ammo + 1 == a.before.ammo && a.after.points == gate.reward.research);
            assert(a.after.arms.pulse[2] == a.before.arms.pulse[2] + gate.reward.pulseIV);
            assert(!b.after.revision && b.after.premium);
            if (gate.reward.item == GalaxyGates::Item::TernV) assert(a.after.bay.owned.back() == 1);
            else assert(a.after.generators.owned[Generators::WardIV] == 1);
            return true;
        };
        assert(!crew.team.settle([&](GateJournal& journal)
        {
            check(journal);
            ++journal.pilots[0].after.credits;
            journal.checksum = journal.digest();
            assert(!journal.valid()); // Even with a fresh checksum, refuse a changed payout.
            return false;
        }));
        assert(crew.account[0].profile.credits == 100 && crew.state[0].victory == gate.map);
        assert(crew.team.settle(check));
        for (unsigned i = 0; i < Capacity; ++i)
        {
            assert(!crew.state[i].victory && !crew.state[i].wonItem);
            assert(crew.state[i].credits == crew.account[i].profile.credits);
            assert(crew.state[i].credits == 108 + i + gate.reward.credits);
            assert(crew.state[i].points == gate.reward.research);
        }
        assert(!crew.team.settle(check)); // Consumed event.
    }
    Crew duplicate(2, GalaxyGates::Vashar);
    duplicate.team.pilots[1].key = duplicate.team.pilots[0].key;
    assert(!duplicate.team.settle([](GateJournal& journal)
    {
        journal.checksum = journal.digest();
        return journal.valid();
    }));
    assert(duplicate.state[0].victory && duplicate.state[1].victory);
}

#ifndef _WIN32
namespace fs = std::filesystem;
int remaining;
StationResult interrupt(const char* file, const StationStorage::Record& record, bool replace)
{
    if (!remaining) return StationResult::IoError;
    --remaining;
    return StationStorage::publish(file, record, replace);
}

void recovery(int installed)
{
    char root[] = "gate-test-XXXXXX";
    assert(mkdtemp(root));
    const auto pending = fs::path(root) / "trade.pending";
    Crew crew(3, GalaxyGates::Korrath);
    const auto name = [&](unsigned i) { return path(root, crew.team.pilots[i].key); };
    const auto load = [&](unsigned i)
    {
        StationProfile profile;
        assert((ProfileFile{name(i).c_str(), ProfileKind::Server}.load(profile) == StationResult::Ok));
        return profile;
    };
    for (unsigned i = 0; i < 3; ++i)
        assert((ProfileFile{name(i).c_str(), ProfileKind::Server}.create(crew.account[i].profile) == StationResult::Ok));
    GateJournal expected;
    {
        Store writer(root, interrupt);
        assert(writer.openAndRecover());
        // Before the common commit point nothing is payable.
        fs::create_directory(pending);
        assert(!crew.team.settle([&](GateJournal& journal) { return writer.commit(journal) == Outcome::Saved; }));
        fs::remove(pending);
        for (unsigned i = 0; i < 3; ++i) assert(same(load(i), crew.account[i].profile));
        remaining = installed;
        assert(!crew.team.settle([&](GateJournal& journal)
        {
            const auto outcome = writer.commit(journal);
            assert(outcome == Outcome::NeedsRecovery);
            expected = journal;
            return false;
        }));
        assert(crew.state[0].victory && fs::exists(pending));
        for (int i = 0; i < 3; ++i)
            assert(same(load(i), i < installed ? expected.pilots[i].after : expected.pilots[i].before));
    }
    {
        Store maintenance(root);
        assert(!maintenance.lockForMaintenance());
    }
    if (installed == 1)
    {
        // A conflict on the last pilot must block even the second installation.
        fs::rename(name(2), name(2) + ".original");
        StationProfile other;
        assert((ProfileFile{name(2).c_str(), ProfileKind::Server}.create(other) == StationResult::Ok));
        Store conflict(root);
        assert(!conflict.openAndRecover() && fs::exists(pending));
        assert(same(load(1), expected.pilots[1].before));
        fs::rename(name(2) + ".original", name(2));
    }
    {
        remaining = 1;
        Store retry(root, interrupt);
        assert(!retry.openAndRecover() && fs::exists(pending));
    }
    for (int repeat = 0; repeat < 2; ++repeat)
    {
        Store fresh(root);
        assert(fresh.openAndRecover() && !fs::exists(pending));
        for (unsigned i = 0; i < 3; ++i)
        {
            const auto& entry = expected.pilots[i];
            assert(same(load(i), entry.after));
            assert(load(i).generators.owned[Generators::WardIV] == (i == 1 ? 0u : 1u));
        }
        assert(fresh.commit(expected) == Outcome::Failed);
    }
    fs::remove_all(root);
}
#endif
}

int main()
{
    staging();
#ifndef _WIN32
    for (int installed : {0, 1, 2}) recovery(installed);
#endif
}
