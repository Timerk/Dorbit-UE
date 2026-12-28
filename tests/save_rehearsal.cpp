// Load Python's synthetic returning pilot through the shipping rules. Use a
// separate disposable copy to cross the build, robot and delivery boundaries.
#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include <cassert>

using namespace DorbitFlight;

void checkPending(const char* path)
{
    const ProfileFile file{path, ProfileKind::Server};
    StationProfile p;
    assert(file.load(p) == StationResult::Ok);
    assert(p.credits == ProfileLimit && !p.points && p.revision == 3 && p.ammo == 500);
    assert(p.campaign.step == 3 && p.campaign.progress == 1 && p.jobs.tracked == -1);
    assert(!p.generators.owned[Generators::Ion] && p.generators.slots[1] == Generators::Empty);
    assert(p.gates.gates[0].parts == 5 && p.gates.gates[0].progress == 2 && !p.gates.gates[1].parts);
    assert(Hunts::count(p) == 2 && !Hunts::settle(p));
    const auto* scout = Hunts::find(p, Species::Scout);
    const auto* boss = Hunts::find(p, Species::Custodian);
    assert(scout && scout->ready() && scout->run == 3 && scout->research == 1);
    assert(boss && boss->ready() && boss->run == 2 && boss->research == 6);

    // Spend just enough to make room for the first reward. Retry the
    // purchase and reopen twice. Neither the order nor the reward repeats.
    Ship ship{1};
    assert(file.transact(p, {}, ship, StationAction::BuyTern, 4) == StationResult::Ok);
    assert(file.transact(p, {}, ship, StationAction::BuyTern, 4) == StationResult::Duplicate);
    for (int i = 0; i < 2; ++i)
    {
        PilotAccount account;
        assert(account.open(path, ProfileKind::Server));
        const auto& saved = account.profile;
        assert(saved.credits == ProfileLimit - TernPrice + 900 && saved.points == 1 && saved.owned == 2);
        assert(saved.revision == 4 && !Hunts::find(saved, Species::Scout));
        assert(Hunts::count(saved) == 1 && Hunts::find(saved, Species::Custodian));
    }
}

int main(int argc, char** argv)
{
    if (argc == 4 && std::string(argv[1]) == "world")
    {
        // Anonymous filenames are deliberately invisible to server startup.
        // Rebuild from both converted checkpoints by path, once per pilot.
        StationProfile builder, helper;
        assert((ProfileFile{argv[2], ProfileKind::Server}.load(builder) == StationResult::Ok));
        assert((ProfileFile{argv[3], ProfileKind::Server}.load(helper) == StationResult::Ok));
        Expedition::Network world;
        world.update(builder.campaign, builder.expedition);
        assert(world.stages()[0] == 3 && world.stages()[Campaign::LastLight] == 2);
        assert(helper.expedition.archive == 0x80000 && helper.expedition.repairs[0] == 1);
        assert(!helper.expedition.memories);
        assert(!helper.expedition.legs[4] && !helper.expedition.repairs[4]);
        world.update(helper.campaign, helper.expedition);
        assert(world.stages()[0] == 2 && world.sorties[0] == 2 && world.repairs[0] == 1);
        assert(world.sorties[4] == 2 && world.repairs[4] == 1);
        for (auto map : {4, 5, 6}) assert(!world.stages()[map]);
        return 0;
    }
    assert(argc == 3);
    if (std::string(argv[1]) == "pending")
    {
        checkPending(argv[2]);
        return 0;
    }
    if (std::string(argv[1]) == "payable")
    {
        StationProfile p;
        assert((ProfileFile{argv[2], ProfileKind::Offline}.load(p) == StationResult::Ok));
        assert(p.credits == 50 && !p.points && p.revision == 1 && p.hunt.ready());
        assert(p.hunts.species[0] == Species::Heavy && p.hunt.run == 1);
        for (int i = 0; i < 2; ++i)
        {
            PilotAccount account;
            assert(account.open(argv[2], ProfileKind::Offline));
            const auto& saved = account.profile;
            assert(saved.credits == 31050 && saved.points == 4 && !Hunts::count(saved));
        }
        return 0;
    }
    if (std::string(argv[1]) == "board")
    {
        StationProfile p;
        assert((ProfileFile{argv[2], ProfileKind::Offline}.load(p) == StationResult::Ok));
        assert(!p.credits && !p.points && p.revision == 3 && Hunts::count(p) == 3);
        assert(!(p.expedition != Expedition::State{}));
        for (int i = 0; i < 3; ++i)
        {
            const auto& run = Hunts::at(p, i);
            assert(run.reward >= 1 && run.reward <= Hunts::Count);
            const auto& offer = Hunts::Offers[run.reward - 1];
            assert(p.hunts.species[i] == offer.species && run.research == offer.research);
            assert(run.run == unsigned(3 - i) && !run.progress && run.required == 10);
        }
        return 0;
    }
    const bool guest = std::string(argv[1]) == "guest";
    const auto kind = guest ? ProfileKind::Offline : ProfileKind::Server;
    const auto wrong = guest ? ProfileKind::Server : ProfileKind::Offline;
    PilotAccount account;
    assert(account.open(argv[2], kind));
    const auto& p = account.profile;
    StationProfile other;
    assert((ProfileFile{argv[2], wrong}.load(other) == StationResult::WrongKind));
    assert(p.credits == 7654321 && p.revision == 82 && p.points == 27);
    assert(p.skills.resets == 2 && p.skills.levels[0] == 5 && p.skills.levels[1] == 3 &&
        p.skills.levels[5] == 2 && p.skills.levels[8] == 1);
    assert(p.campaign.complete() && p.campaign.channel == (guest ? Campaign::Channel::Public : Campaign::Channel::Private));
    assert(p.jobs.tracked == 1 && p.jobs.steps[1] == 3 && p.jobs.endings[0] == 2 && p.jobs.endings[2] == 1);
    assert(p.expedition.memories == 17 && p.expedition.discount() == 10);
    assert(p.expedition.signals == 0xf002f && p.expedition.archive == 0xf000f);
    assert(p.expedition.legs[0] == 6 && p.expedition.legs[4] == 7 && p.expedition.repairs[4] == 1);
    if (guest) assert(account.stages()[0] == 3 && account.stages()[Campaign::LastLight] == 2);
    const auto& gates = p.gates.gates;
    using Signal = GalaxyGates::SignalState;
    assert(gates[0].parts == 13 && gates[0].signal == Signal::Active && gates[0].progress == 7);
    assert(gates[1].parts == 18 && gates[1].signal == Signal::Done && !gates[1].progress);
    assert(gates[2].parts == 999 && gates[2].signal == Signal::Available && !gates[2].progress);
    assert(Hunts::count(p) == 3 && Hunts::find(p, Species::Sentinel) == &p.hunt);
    assert(p.hunt.run == 82 && p.hunt.required == 4 && p.hunt.progress == 3 && p.hunt.reward == 6700 && p.hunt.research == 2);
    const auto* raider = Hunts::find(p, Species::Raider);
    const auto* grafter = Hunts::find(p, Species::Grafter);
    assert(raider && raider->run == 80 && !raider->progress && raider->required == 3 &&
        raider->reward == 11000 && raider->research == 7);
    assert(grafter && grafter->run == 79 && grafter->progress == 1 && grafter->research == 5);
    assert(p.ammo == (guest ? 500u : 492u) && p.arms.pulse[2] == 503 && p.arms.rockets[5] == 509);
    assert(p.yard.active == shipModel("goliath") && p.yard.owned == 259);
    const auto active = shipLoadout(p, p.yard.active);
    const auto parked = shipLoadout(p, Waymark);
    assert(active.lasers[14] == 5 && active.generators[14] == Generators::WardFlux && active.rack == 2);
    assert(active.robot == 2 && active.controller && !active.enabled);
    assert(parked.lasers[0] == 1 && parked.generators[1] == Generators::Ion && parked.cargo[2] == 37);
    assert(parked.robot == 1 && parked.controller && parked.enabled);
    const auto& utilities = p.utilities;
    assert((utilities.owned == std::array<std::uint32_t, 4>{3, 4, 3, 2}));
    for (unsigned i = 0; i < Utilities::Catalog.size(); ++i) assert(storedExtra(p, 3 + i) == 1);
    const auto& supply = utilities.hulls[p.yard.active];
    assert(supply.fitted == (Utilities::Junction | Utilities::Ammo | Utilities::Boost));
    assert(supply.expanded == (Utilities::Ammo | Utilities::Boost) && supply.enabled == supply.expanded && supply.pulse == 2);
    assert(utilities.hulls[Waymark].expanded == (Utilities::Watchdog | Utilities::Hold));
    assert(shipHold(p, Waymark) == 864 && shipHold(p, 0) == 216);
    assert(!utilities.hulls[0].enabled && utilities.hulls[0].pulse == 1);
    assert(p.owned == 4 && !p.fitted && storedLaser(p, 1) == 3 && storedGenerator(p, Generators::WardFlux) == 0);
    const auto& grades = p.engineering;
    assert(grades.fitted[p.yard.active].lasers[14] == 20 && grades.fitted[p.yard.active].generators[14] == 13);
    assert(grades.fitted[Waymark].lasers[0] == 1 && grades.fitted[Waymark].generators[1] == 15);
    assert(!grades.fitted[Waymark].generators[0]);
    assert(grades.count(1, 0, storedLaser(p, 1)) == 1 && grades.count(1, 12, storedLaser(p, 1)) == 2);
    assert(grades.stored[Engineering::modelId(false, Generators::WardIV) - 1][3] == 1);
    assert(grades.stored[Engineering::modelId(false, Generators::VectorVI) - 1][1] == 1);
    assert(storedRack(p, 2) == 0 && storedExtra(p, 2) == 0);
    assert(storedGenerator(p, Generators::WardIV) == 1 && storedGenerator(p, Generators::Ion) == (guest ? 0u : 1u));
    for (unsigned i = 0; i < p.cargo.size(); ++i)
        assert(p.cargo[i] == 10 + i && p.foundry.stock[i] == 15 + i);
    assert(parked.boosts.groups[RocketBoost].remaining == 7);
    const auto shield = p.boosts.groups[ShieldBoost];
    assert(shield.resource == FoundryBalance::Jadesteel && shield.remaining == (guest ? 21u : 13u) && shield.elapsed == 45);
    assert(p.boosts.groups[LaserBoost].remaining == (guest ? 50u : 42u));
    const auto& lab = p.foundry;
    assert(lab.lastUtc == 200000 && lab.fairTurn == 1 && lab.carry[4] == 18000 && !lab.enabled[1]);
    assert(lab.level[0] == 1 && lab.finish[0] == 200060);
    assert(lab.robots[0].count == 12 && lab.robots[0].advancedMask == 2 &&
        lab.robots[0].credit == 3 && lab.robots[0].advanced == 1 && lab.robots[0].expires(0) == 200030);
    assert(p.shipment.sequence == 81 && p.shipment.departure == 199790 && p.shipment.arrival == 200070);
    assert(p.yard.recipient == 0 && p.yard.parked[0].cargo[0] == 5 && p.shipment.manifest[0] == 140);

    Ship ship{1};
    SentinelPilot pilot;
    account.equip(pilot, true);
    assert(account.request({}, ship, pilot, 0, 200069) && p.shipment.sequence == 81);
    assert(account.request({}, ship, pilot, 0, 200070) && !p.shipment.sequence);
    assert(lab.level[0] == 2 && !lab.finish[0] && !lab.robots[0].advanced && lab.robots[0].credit == 3);
    assert(p.yard.parked[0].cargo[0] == 145 && p.cargo[0] == 10);
    PilotAccount reopened;
    assert(reopened.open(argv[2], kind));
    reopened.equip(pilot, true);
    assert(reopened.request({}, ship, pilot, 0, 200070));
    assert(!reopened.profile.shipment.sequence && reopened.profile.yard.parked[0].cargo[0] == 145);
    assert(reopened.profile.credits == 7654321 && reopened.profile.ammo == p.ammo);
    assert(!(reopened.profile.gates != p.gates) && reopened.profile.campaign == p.campaign &&
        !(reopened.profile.jobs != p.jobs) && Hunts::count(reopened.profile) == 3);
    assert(reopened.profile.boosts.groups == p.boosts.groups && reopened.profile.points == 27);
    assert(!(reopened.profile.expedition != p.expedition));
    assert(std::memcmp(&reopened.profile.engineering, &grades, sizeof(grades)) == 0);
    assert(std::memcmp(&reopened.profile.utilities, &utilities, sizeof(utilities)) == 0);
    // Removing Junction after import releases its exact two occupants.
    auto& changed = reopened.profile;
    assert(applyStation(changed, {}, {}, StationAction(589), changed.revision + 1) == StationResult::Ok);
    assert(changed.kit.model == 2 && changed.kit.controller && !changed.kit.enabled);
    assert(storedExtra(changed, 5) == 2 && storedExtra(changed, 6) == 2 && changed.valid());
}
