#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include "../Unreal/Source/Dorbit/SectorGeometry.h"
#include "../Unreal/Source/Dorbit/FlightAutopilot.h"
#include <cassert>
#include <fstream>
#include <vector>

namespace
{
using namespace DorbitFlight;
namespace E = Expedition;
using Result = StationResult;
using SectorRoutes::place;

struct Session
{
    PilotAccount account{};
    SentinelPilot pilot{};
    Ship ship{1};

    void open(const char* path, ProfileKind kind, E::Network* shared = nullptr)
    {
        account = {};
        pilot = {};
        ship = Ship{1};
        assert(account.open(path, kind, PilotStart::Automation));
        account.shared = shared;
        pilot.id = ship.id;
        account.equip(pilot, true);
        assert(account.request({}, ship, pilot, 0, 600));
    }

    E::View view() const
    {
        EncounterView owner;
        account.describe(owner);
        assert(owner.expedition.valid(owner.campaign.state));
        return owner.expedition;
    }

    void hold(int ticks = E::SampleTicks)
    {
        for (int n = 0; n < ticks; ++n)
        {
            account.progress(ship, pilot);
            assert(account.settle(pilot));
        }
    }

    void at(int slot)
    {
        place(ship, E::location(ship.map, slot));
        ship.yaw = ship.pitch = 0; // Look at the prop 108 m down the local X axis.
    }
};

void campaignAndRepair(ProfileKind kind)
{
    const char* file = "builder.profile";
    const bool connected = kind == ProfileKind::Server;
    E::Network network;
    auto* world = connected ? &network : nullptr;
    Session builder;
    builder.open(file, kind, world);
    auto& p = builder.pilot;
    auto& ship = builder.ship;
    p.campaign = {Campaign::BeaconStep};
    place(ship, Campaign::site(p.campaign, 0).position);
    builder.hold(359);
    assert(!p.campaign.beaconLit());
    builder.hold(1);
    assert(p.campaign.beaconLit() && !builder.view().stages[0]);
    builder.at(E::Beacon);
    assert(transfer(ship, p, 0, 0, builder.view().stages) == Result::RelayOffline);

    p.campaign = {std::uint8_t(Campaign::index("first_light"))};
    place(ship, Campaign::site(p.campaign, 0).position);
    ship.yaw = 180;
    ship.pitch = 0;
    builder.hold(239);
    assert(!builder.view().stages[0]);
    builder.hold(1);
    assert(builder.view().stages[0] == 1);
    p.campaign = {std::uint8_t(Campaign::index("long_distance"))};
    builder.at(E::Hub);
    builder.hold(419);
    assert(builder.view().stages[0] == 1);
    builder.hold(1);
    assert(builder.view().stages[0] == 2 && p.campaign.step == 22);

    const auto start = p.credits, points = p.points;
    builder.at(0);
    ship.vx = 1501;
    builder.hold();
    assert(!builder.view().ticks);
    ship.vx = 1500;
    builder.hold(179);
    assert(builder.view().ticks == 179);
    ship.x += 4201;
    builder.hold(1);
    assert(!builder.view().ticks);
    builder.at(0);
    builder.hold(179);
    builder.open(file, kind, world);
    assert(!builder.view().ticks && builder.view().stages[0] == 2);
    builder.at(0);
    builder.hold();
    assert(p.credits == start + 1000 && p.expedition.located(0, 1));
    builder.at(1);
    ship.yaw = 21;
    builder.hold();
    assert(p.expedition.archive == 1);
    ship.yaw = 0;
    builder.hold();
    builder.at(2);
    p.reload = 1;
    builder.hold();
    p.reload = 0;
    ship.vx = 301;
    builder.hold();
    assert(p.expedition.archive == 3);
    ship.vx = 300;
    builder.hold();
    builder.at(3);
    builder.hold();
    assert(p.credits == start + 4000 && p.points == points + 5);
    for (int slot : {0, 2, E::Hub, 1, 3, E::Hub})
    {
        assert(p.expedition.route(0, builder.view().stages[0]) == slot);
        builder.at(slot);
        builder.hold();
    }
    assert(builder.view().stages[0] == 3 && p.credits == start + 28000 && p.points == points + 7);
    assert(transfer(ship, p, 0, 0, builder.view().stages) == Result::RelayJammed);

    Session late;
    if (connected)
    {
        late.open("helper.profile", kind, world);
        assert(!late.pilot.campaign.beaconLit() && !late.view().state.archive && late.view().stages[0] == 3);
        builder.at(E::Beacon);
        builder.hold(179);
    }
    auto& helper = connected ? late : builder;
    const auto before = helper.pilot.credits;
    helper.at(E::Beacon);
    helper.hold();
    helper.hold();
    assert(helper.view().state.repairs[0] == 1 && helper.pilot.credits == before + 5000);
    builder.hold(1);
    assert(builder.view().stages[0] == 2);
    if (connected)
    {
        assert(p.credits == start + 28000 && !p.expedition.repairs[0]);
        E::Network restored;
        for (const auto* path : {file, "helper.profile"})
        {
            const ProfileFile store{path, kind};
            StationProfile saved;
            assert(store.load(saved) == Result::Ok);
            restored.update(saved.campaign, saved.expedition);
        }
        assert(restored.stages() == network.stages() && restored.sorties[0] == 2 && restored.repairs[0] == 1);
        assert(!std::remove("helper.profile"));
    }
    builder.open(file, kind, world);
    assert(builder.view().state.legs[0] == 6 && builder.view().stages[0] == 2);
    auto rollback = builder.account.profile;
    rollback.expedition = {};
    assert(!builder.account.save(rollback));
    assert(!std::remove(file));
}

void transit(Field home)
{
    const E::Stages online{2,2,2,2,0,0,0,2};
    for (const auto sector : SectorRoutes::Sectors)
    {
        const auto map = sector.id;
        const auto field = sectorField(map, home);
        for (int slot = 0; slot < Capacity; ++slot)
        {
            Ship ship{1};
            ship.map = map;
            SentinelPilot pilot;
            place(ship, E::location(map, E::Beacon));
            ship.x += 6501;
            auto jump = [&]() { return transfer(ship, pilot, slot, map, online); };
            assert(jump() == Result::RelayRange);
            --ship.x;
            ship.docked = 1;
            assert(jump() == Result::Docked);
            ship.docked = 0;
            pilot.respawn = 1;
            assert(jump() == Result::Dead);
            pilot.respawn = 0;
            pilot.arenaContributed = map == 0 ? 6 : 0;
            ship.locked = 1;
            assert(jump() == Result::CombatLock);
            assert(map || pilot.arenaContributed == 6);
            ship.locked = 0;
            pilot.shieldDelay = 61;
            assert(jump() == Result::CombatLock);
            pilot.shieldDelay = 60;
            ship.energy = 51;
            ship.vx = 3000;
            pilot.contributed = 7;
            pilot.rockets.pendingCount = pilot.rockets.loaded = 1;
            const Vector offset{0., (slot % 5 - 2) * 700., (slot / 5) * 700.};
            for (int destination : {E::Hub, E::Beacon})
            {
                assert(jump() == Result::Ok);
                assert(ship.map == map && ship.life == pilot.life && ship.life == unsigned(destination - 3));
                assert(!(ship.position() - E::location(map, destination) - offset).squared());
                assert(!ship.velocity().squared() && ship.energy == 51 && !pilot.contributed);
                assert(!pilot.arenaContributed);
                assert(!pilot.rockets.pendingCount && !pilot.rockets.loaded);
                assert(FlightPath::clear(field, ship.position(), ship.position()));
                assert(ship.jumpCooldown == 120 && jump() == Result::Stabilizing);
                Input stale;
                stale.forward = 1;
                stale.life = ship.life - 1;
                for (int t = 0; t < 120; ++t) simulate(ship, stale, field);
                assert(!ship.velocity().squared() && !ship.jumpCooldown);
            }
        }
        Session run;
        run.open("", ProfileKind::Offline);
        run.ship.map = map;
        run.pilot.campaign = {Campaign::Count, 0, Campaign::Channel::Public};
        const int i = E::index(map);
        for (int s = 0; s < 4; ++s) { run.at(s); run.hold(); }
        assert(run.view().state.surveyed(i));
        const auto before = run.account.production.stock;
        for (int leg = 0; leg < 3; ++leg)
        {
            const auto target = run.view().state.route(map, 2);
            assert(target == (leg == 2 ? E::Hub : int((map + leg * 2) % 4)));
            run.at(target);
            run.hold();
        }
        assert(run.pilot.credits == 18000u + 16000u * (i + 1));
        for (std::size_t j = 0; j < before.size(); ++j)
            assert(run.account.production.stock[j] == before[j] + E::Sites[i].supplies[j]);
    }
}

void memories(Field home, ProfileKind kind)
{
    Session run, observer;
    constexpr auto file = "memory.profile";
    run.open(file, kind);
    observer.open("", kind);
    auto& p = run.pilot;
    auto& ship = run.ship;
    unsigned balance = p.credits;
    for (const auto sector : SectorRoutes::Sectors)
    {
        const auto map = sector.id;
        const int i = E::index(map);
        const auto point = E::memory(map);
        const auto search = E::location(map, E::Search);
        const auto field = sectorField(map, home);
        assert(FlightPath::clear(field, point, point) && FlightPath::clear(field, search, search));
        auto leads = p.expedition;
        assert(!leads.search(i));
        leads.signals = leads.archive = E::State::bit(i, 1);
        assert(!leads.search(i));
        leads.archive |= E::State::bit(i, 3);
        leads.signals = leads.archive;
        assert(leads.search(i) && *E::Memories[i].hint && *E::Memories[i].log);
        ship.map = map;
        place(ship, search);
        run.hold(1);
        assert(p.expedition.receiving(ship) && !p.expedition.recovered(i));
        place(ship, point);
        ship.docked = 1;
        run.hold(1);
        ship.docked = 0;
        ship.rescue = 1;
        run.hold(1);
        ship.rescue = 0;
        ship.x += 2001;
        run.hold(1);
        assert(!p.expedition.recovered(i) && p.credits == balance);
        --ship.x;
        ship.vx = 22000;
        run.hold(1);
        balance += 2000 * (i + 1);
        assert(p.expedition.recovered(i) && !p.expedition.receiving(ship));
        assert(p.credits == balance && p.points == 2u * (i + 1) && !p.expedition.archive);
        assert(!run.view().ticks && run.view().state.discount() == 5 * (i + 1));
        assert(!observer.view().state.memories);
        run.open(file, kind);
        ship.map = map;
        place(ship, point);
        run.hold();
        assert(p.credits == balance && p.expedition.recovered(i) && !p.expedition.search(i));
    }
    assert(run.view().state.memories == 31 && p.credits == 48000 && p.points == 10);
    auto rollback = run.account.checkpoint();
    rollback.expedition.memories = 15;
    assert(!run.account.save(rollback));
    auto bad = run.view();
    bad.state.memories = 32;
    assert(!bad.valid({}));
    observer.ship.map = 4;
    place(observer.ship, E::memory(0));
    observer.hold();
    assert(!observer.view().state.memories && !observer.view().state.receiving(observer.ship));
    observer.ship.map = 0;
    observer.pilot.credits = ProfileLimit - 1;
    observer.pilot.points = 999999;
    observer.hold(1);
    assert(observer.pilot.credits == ProfileLimit && observer.pilot.points == 1000000);
    assert(observer.view().state.memories == 1);
    assert(!std::remove(file));
}

void migrateCommerce(ProfileKind kind, unsigned version)
{
    constexpr auto file = "commerce.profile";
    StationStorage::Record old{};
    old.version = version;
    old.kind = kind;
    auto& p = old.profile;
    p.credits = 82513;
    p.owned = 3;
    p.revision = 2;
    p.campaign = {22};
    p.jobs.tracked = 1;
    p.jobs.steps[1] = 3;
    p.gates.gates[1] = {23, GalaxyGates::SignalState::Active, 4};
    for (unsigned action : {540u, 541u, 551u})
        assert(applyStation(p, {}, {}, StationAction(action), p.revision + 1) == Result::Ok);
    p.hunt.progress = 2;
    p.hunts.more[0].progress = 1;
    assert(p.valid());

    if (version >= 17)
    {
        p.expedition.signals = p.expedition.archive = 15;
        p.expedition.legs[0] = 4;
    }
    if (version == 18) p.expedition.memories = 3;
    // Never consume an old checksum as survey or memory data.
    const std::size_t payload = version == 16 ? 3500 : version == 17 ? 3548 : 3552;
    const auto* bytes = reinterpret_cast<const unsigned char*>(&old);
    const auto digest = StationStorage::digestBytes(bytes, payload);
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes), payload);
    out.write(reinterpret_cast<const char*>(&digest), sizeof(digest));
    out.close();

    PilotAccount account;
    assert(account.open(file, kind));
    assert(!std::memcmp(&account.profile, &p, sizeof(p)));
    assert(account.stages()[0] == 2);
    auto next = account.checkpoint();
    assert(next.expedition.memories == p.expedition.memories);
    next.expedition.memories |= 16;
    assert(account.save(next));
    StationStorage::Record saved{};
    assert(StationStorage::readRecord(file, saved) == Result::Ok);
    assert(saved.version == 22 && saved.digest() == saved.checksum);
    assert(!std::memcmp(&saved.profile, &next, sizeof(next)));
    assert(!std::remove(file));
}

void validation()
{
    E::View log;
    log.stages[7] = 2;
    assert(!log.valid({}));
    log.stages = {2,1};
    assert(log.valid({}) && !log.valid({28}));
    log.stages[4] = 1;
    assert(!log.valid({}));
    log.stages[4] = 0;
    log.ticks = 180;
    assert(!log.valid({}));
    E::State bad;
    bad.legs[4] = 1;
    assert(!bad.valid());
    bad.archive = 15u << 16;
    assert(!bad.valid());
    bad.signals = bad.archive;
    assert(bad.valid());
    bad.repairs[1] = ProfileLimit + 1;
    assert(!bad.valid());
    E::Network shared;
    E::State partial;
    partial.archive = partial.signals = 15;
    partial.legs[0] = 2;
    for (int i = 0; i < 4; ++i) shared.update({22}, partial);
    assert(!shared.sorties[0] && shared.stages()[0] == 2);

    Session run;
    run.open("", ProfileKind::Server, &shared);
    run.at(2);
    run.ship.z += 80000;
    run.hold(1);
    assert(run.view().state.signals == 4 && !run.view().state.archive);
    run.at(E::Hub);
    Input cmd;
    cmd.action = unsigned(StationAction::Jump);
    cmd.request = 1;
    assert(cmd.valid() && run.account.request(cmd, run.ship, run.pilot, 1, 600));
    assert(run.account.result == Result::Ok && run.ship.life == 1 && !run.account.profile.revision);
    cmd.request = 2;
    assert(run.account.request(cmd, run.ship, run.pilot, 1, 600));
    assert(run.account.handled == 1 && run.ship.life == 1);
    cmd.manifest[0] = 1;
    assert(!cmd.valid());
    run.ship.map = 4;
    assert(transfer(run.ship, run.pilot, 0, 4, shared.stages()) == Result::Invalid);

    StationStorage::Record old{};
    old.version = 14;
    old.kind = ProfileKind::Server;
    old.profile.campaign = {22};
    old.profile.jobs.tracked = 1;
    const auto* bytes = reinterpret_cast<const unsigned char*>(&old);
    const auto digest = StationStorage::digestBytes(bytes, 3412);
    std::ofstream out("legacy.profile", std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes), 3412);
    out.write(reinterpret_cast<const char*>(&digest), sizeof(digest));
    out.close();
    run.open("legacy.profile", ProfileKind::Server);
    assert(run.view().stages[0] == 2 && run.pilot.jobs.tracked == 1 && !run.view().state.signals);
    assert(!std::remove("legacy.profile"));
}
}

int main(int argc, char** argv)
{
    E::State journal;
    for (int i = 0; i < E::Count; ++i)
    {
        for (int s = 0; s < E::Hub; ++s)
        {
            const auto& entry = E::Sites[i].signals[s];
            assert(*entry.contact && std::string_view(entry.report).size() > 100);
            journal.signals |= E::State::bit(i, s);
            assert(journal.recording(i, s) == -1);
            journal.archive |= E::State::bit(i, s);
            assert(journal.recording(i, s) == s);
        }
        assert(journal.recording(i, E::Search) == -1);
        journal.memories |= 1u << i;
        assert(journal.recording(i, E::Search) == 4);
        assert(journal.recording(i, E::Hub) == -1);
        assert(journal.recording(i, E::Beacon) == -1);
    }
    assert(journal.recording(-1, 0) == -1 && journal.recording(E::Count, 0) == -1);
    assert(argc == 2);
    std::ifstream in(argv[1]);
    std::string tag;
    int count = 0;
    assert(in >> tag >> count && count == 166);
    std::vector<Collider> shapes(count);
    for (auto& c : shapes)
        assert(in >> c.position.x >> c.position.y >> c.position.z >> c.extent.x >> c.extent.y >> c.extent.z >> c.radius);
    transit({shapes.data(), count});
    validation();
    for (auto kind : {ProfileKind::Offline, ProfileKind::Server})
    {
        migrateCommerce(kind, 16);
        migrateCommerce(kind, 17);
        migrateCommerce(kind, 18);
        memories({shapes.data(), count}, kind);
    }
    campaignAndRepair(ProfileKind::Offline);
    campaignAndRepair(ProfileKind::Server);
}
