// Two synthetic veterans, ordinary flight commands and real gate drops.
#include "../Unreal/Source/Dorbit/FlightAutopilot.h"
#include "../Unreal/Source/Dorbit/SectorWorld.h"
#include "../Unreal/Server/GateRewards.h"
#ifndef _WIN32
#include "../Unreal/Server/TradeStore.h"
#endif
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>

namespace
{
using namespace DorbitFlight;
namespace G = GalaxyGates;
using A = StationAction;
using R = StationResult;
constexpr auto& vashar = G::Catalog[0];
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "gate_crew:%d %s\n", __LINE__, #__VA_ARGS__); std::exit(1); } } while (false)

std::string file(int i)
{
#ifdef _WIN32
    return i ? "wing.profile" : "builder.profile";
#else
    return TradeStore::path(".", {unsigned(i + 1)});
#endif
}

void veteran(int i)
{
    // A fitted Longspan with purchased Tern IVs and Pulse III. No gate
    // stock, operations, rare items or victory ammunition at the start.
    StationProfile p;
    p.yard.parked[Waymark] = shipLoadout(p, Waymark);
    p.yard.active = shipModel("goliath");
    p.yard.owned |= 1u << p.yard.active;
    p.revision = 100;
    p.fitted = 0;
    p.bay.owned[2] = 15;
    p.bay.slots.fill(4);
    p.yard.lasers.fill(4);
    p.generators.owned[Generators::VectorVI] = 6;
    p.generators.owned[Generators::WardVI] = 9;
    p.generators.slots.fill(Generators::VectorVI);
    p.yard.generators.fill(Generators::WardVI);
    p.arms.pulse[1] = 50000;
    REQUIRE(p.valid());
    REQUIRE(ProfileFile{file(i).c_str(), ProfileKind::Server}.create(p) == R::Ok);
}

struct Helm
{
    FlightAutopilot route;
    int waypoint = -1;

    Input command(const Ship& ship, const EncounterView& v, Field mapOne, bool builder)
    {
        Input cmd;
        cmd.life = ship.life;
        const auto order = [&](A action, unsigned batches = 1)
        {
            cmd.action = unsigned(action);
            cmd.batches = batches;
            cmd.request = v.handled + 1;
            cmd.transaction = v.revision + 1;
            return cmd;
        };
        const auto field = sectorField(ship.map, mapOne);
        const auto fly = [&](int id, Vector point, double range)
        {
            if (waypoint != id || !route.enabled())
            {
                waypoint = id;
                route.start(ship, id, false, range);
            }
            return route.command(ship, field, id, point);
        };
        const auto jump = [&](unsigned map, Vector point)
        {
            if ((point - ship.position()).squared() > G::JumpRadius * G::JumpRadius)
                return fly(int(map), point, 2000.);
            return ship.jumpCooldown ? cmd : order(A::Jump, map + 1);
        };

        const auto stock = v.gate.progress.gates[0];
        if (!ship.map)
        {
            if (v.gate.map) return jump(vashar.map, vashar.portal);
            if (!builder) return cmd;
            if (stock.signal == G::SignalState::Available) return order(A::GateSignal);
            if (stock.parts >= vashar.cost) return ship.jumpCooldown ? cmd : order(A::GateAssemble);
            return jump(1, OuterPatrolGate);
        }
        if (ship.map == 1)
        {
            if (stock.parts >= vashar.cost) return jump(0, SectorRoutes::link(1, 0)->position);
            for (const auto& unit : v.contacts)
                if (unit.id && (v.drops.parts[unit.id - 1] & 1))
                    return fly(100 + int(unit.id), {unit.drop.x, unit.drop.y, unit.drop.z}, 400.);
        }
        else if (v.gate.phase != G::Phase::Fighting) return cmd;

        const ContactView* target = nullptr;
        Vector delta{};
        for (const auto& unit : v.contacts)
        {
            if (!unit.available()) continue;
            const auto offset = Vector{unit.position.x, unit.position.y, unit.position.z} - ship.position();
            if (!target || offset.squared() < delta.squared())
            {
                target = &unit;
                delta = offset;
            }
        }
        if (!target) return cmd;
        const auto distance = FlightPath::length(delta);
        if (distance > 30500. || SectorRoutes::protectedArea(ship.map, ship.position()) ||
            !clearSegment(field, ship.position(), ship.position() + delta))
            return fly(200 + int(target->id), ship.position() + delta, 16000.);
        route.cancel();
        cmd.yaw = float(std::atan2(delta.y, delta.x) / Radians);
        cmd.pitch = float(clamp(std::atan2(delta.z, std::hypot(delta.x, delta.y)) / Radians, PitchLimit));
        cmd.target = target->id;
        cmd.encounter = target->life;
        cmd.fire = 1;
        cmd.pulse = 2;
        cmd.forward = distance < 28800. ? -1 : 0;
        return cmd;
    }
};

struct Trial
{
    SectorWorld world;
    Ship ships[Capacity]{};
    Helm pilot[2];
    PilotAccount account[2];
    int paid = 0;
#ifndef _WIN32
    TradeStore::Store store{"."};
#endif

    Trial(Field mapOne)
    {
#ifndef _WIN32
        REQUIRE(store.openAndRecover());
#endif
        world.seed(701);
        world.startPatrols(mapOne);
        for (int i = 0; i < 2; ++i)
        {
            REQUIRE(account[i].open(file(i), ProfileKind::Server));
            auto& ship = ships[i];
            ship.id = unsigned(i + 1);
            ship.y = i * 480.f;
            world.bind(i, ship.id, {ship.id});
            auto& p = world.pilot(i);
            account[i].equip(p, true);
            ship.life = p.life;
            ship.model = p.model;
            ship.speed = p.generators.speedCm();
        }
    }

    EncounterView view(int i)
    {
        auto v = world.view(i);
        account[i].describe(v);
        return v;
    }

    void capture(std::ofstream& packets, int i)
    {
        Snapshot packet{};
        packet.owner = ships[i].id;
        packet.ack = world.campaignTick();
        std::copy_n(ships, Capacity, packet.ships);
        restrictToSector(packet, ships[i].map);
        packet.encounter = view(i);
        REQUIRE(validOwner(packet.encounter, ships[i]) && validRoster(packet.encounter, ships[i].map));
        REQUIRE(packets.write(reinterpret_cast<const char*>(&packet), sizeof(packet)));
    }

    void tick(Field mapOne)
    {
        Input commands[Capacity]{};
        for (int i = 0; i < 2; ++i)
        {
            auto& cmd = commands[i];
            cmd = pilot[i].command(ships[i], view(i), mapOne, !i);
            cmd.sequence = world.campaignTick() + 1;
            REQUIRE(cmd.valid(rosterSize(ships[i].map)));
            REQUIRE(account[i].request(cmd, ships[i], world.pilot(i), i, 600, &world.gates));
            REQUIRE(!cmd.action || account[i].result == R::Ok);
        }
        world.advance(ships, commands, mapOne);
        TradeStore::GateWinners winners;
        for (int i = 0; i < 2; ++i)
        {
            auto& p = world.pilot(i);
            account[i].progress(ships[i], p, world.campaignTick());
            if (p.victory) winners.pilots[winners.count++] = {{ships[i].id}, &account[i], &p};
            else REQUIRE(account[i].settle(p));
            REQUIRE(!ships[i].rescue);
        }
        if (winners.count)
        {
            REQUIRE(!paid && winners.count == 2);
            const auto commit = [&](TradeStore::GateJournal& journal)
            {
                REQUIRE(journal.winners == 2 && journal.map == vashar.map);
                for (int i = 0; i < 2; ++i)
                {
                    const auto& combat = journal.combat[i];
                    const auto& after = journal.pilots[i].after;
                    REQUIRE(after.credits == combat.credits + 150000 && after.points == combat.points + 6);
                    REQUIRE(!combat.arms.pulse[2] && after.arms.pulse[2] == 15000);
                    REQUIRE(after.bay.owned.back() == unsigned(world.pilot(i).wonItem));
                }
#ifdef _WIN32
                // The Linux journal requires POSIX file locking. On Windows,
                // check the same batch and publish both ordinary profiles.
                journal.checksum = journal.digest();
                REQUIRE(journal.valid());
                for (int i = 0; i < 2; ++i)
                {
                    auto entry = journal.pilots[i];
                    REQUIRE(ProfileFile{file(i).c_str(), ProfileKind::Server}.commit(entry.before, entry.after) == R::Ok);
                }
                return true;
#else
                return store.commit(journal) == TradeStore::Outcome::Saved;
#endif
            };
            REQUIRE(winners.settle(commit));
            ++paid;
        }
    }
};

}
int main(int argc, char** argv)
{
    REQUIRE(argc == 3);
    std::ifstream in(argv[1]);
    std::string tag;
    int count = 0;
    REQUIRE(in >> tag >> count && tag == "MapOne1" && count == 166);
    std::vector<Collider> shapes(count);
    for (auto& c : shapes)
        REQUIRE(in >> c.position.x >> c.position.y >> c.position.z >> c.extent.x >> c.extent.y >> c.extent.z >> c.radius);
    const Field mapOne{shapes.data(), count};
    veteran(0);
    veteran(1);
    auto t = std::make_unique<Trial>(mapOne);
    std::ofstream packets(argv[2], std::ios::binary);
    bool drop = false, assembled = false;
    unsigned parts = 0, wave = 0, shots[2]{}, kills[2]{};
    for (unsigned tick = 0; tick < 180000 && !t->paid; ++tick)
    {
        t->tick(mapOne);
        const auto v = t->view(0);
        const auto stock = v.gate.progress.gates[0];
        if (!drop && std::any_of(v.drops.parts.begin(), v.drops.parts.end(), [](unsigned mask) { return mask & 1; }))
        {
            REQUIRE(t->ships[0].map == 1 && stock.signal == G::SignalState::Active);
            t->capture(packets, 0);
            drop = true;
        }
        if (!assembled && !v.gate.map)
        {
            if (stock.parts > parts)
            {
                REQUIRE(drop && t->ships[0].map == 1 && t->account[0].profile.gates.gates[0].parts == stock.parts);
                if (stock.parts >= vashar.cost) t->capture(packets, 0);
            }
            parts = stock.parts;
        }
        if (!assembled && v.gate.map)
        {
            REQUIRE(parts >= vashar.cost && stock.parts == parts - vashar.cost);
            REQUIRE(stock.signal == G::SignalState::Available && v.points == vashar.signal.research);
            REQUIRE(!t->ships[0].map && v.gate.phase == G::Phase::Waiting);
            t->capture(packets, 0);
            assembled = true;
        }
        if (v.gate.phase == G::Phase::Fighting && v.gate.wave != wave)
        {
            REQUIRE(assembled && v.gate.wave == wave + 1);
            ++wave;
            for (int i = 0; i < 2; ++i)
            {
                const auto pilot = t->view(i);
                REQUIRE(t->ships[i].map == vashar.map && pilot.gate.pilots == 2);
                REQUIRE(wave == 1 || (pilot.shots > shots[i] && pilot.kills > kills[i]));
                shots[i] = pilot.shots;
                kills[i] = pilot.kills;
                t->capture(packets, i);
            }
        }
    }
    REQUIRE(t->paid == 1 && wave == vashar.waves);
    StationProfile awards[2];
    for (int i = 0; i < 2; ++i)
    {
        const auto v = t->view(i);
        REQUIRE(v.gate.phase == G::Phase::Victory && v.gate.pilots == 2);
        REQUIRE(v.shots > shots[i] && v.kills > kills[i]);
        REQUIRE(std::none_of(v.contacts.begin(), v.contacts.end(), [](const auto& unit) { return unit.available(); }));
        awards[i] = t->account[i].profile;
        t->capture(packets, i);
        std::printf("Pilot %d at tick %u: %u kills, %u CR, %u RP, %u Pulse IV, %u Tern V\n",
            i + 1, t->world.campaignTick(), v.kills, v.credits, v.points, v.pulse[2], v.bay.owned.back());
    }
    // Tear down the run immediately while the victory clock is still active.
    t.reset();
    auto restart = std::make_unique<Trial>(mapOne);
    for (int i = 0; i < 2; ++i)
    {
        REQUIRE(!std::memcmp(&restart->account[i].profile, &awards[i], sizeof(StationProfile)));
        REQUIRE(!restart->ships[i].map && !restart->view(i).gate.map);
        restart->capture(packets, i);
    }
    packets.close();
    REQUIRE(packets);
    std::printf("Shared Vashar victory restored from %u parts and %u waves\n", parts, wave);
}
