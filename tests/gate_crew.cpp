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
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "gate_crew:%d %s\n", __LINE__, #__VA_ARGS__); std::exit(1); } } while (false)

std::string file(const G::Definition& gate, int i)
{
#ifdef _WIN32
    return std::string(gate.key) + (i ? "-wing.profile" : "-builder.profile");
#else
    return TradeStore::path(".", {unsigned(i + 1), gate.map});
#endif
}

void veteran(const G::Definition& gate, int i)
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
    // Invest all 30 ranks in survival and targeting. Let a Watchdog
    // trigger a fitted Mender II between skirmishes.
    p.skills.levels = {5,5,5,5,5,0,0,0,5};
    p.kit = {{0,1,1},2,1,1};
    REQUIRE(p.valid());
    REQUIRE(ProfileFile{file(gate, i).c_str(), ProfileKind::Server}.create(p) == R::Ok);
}

struct Helm
{
    FlightAutopilot route;
    int waypoint = -1;

    Input command(const Ship& ship, const EncounterView& v, Field mapOne, const G::Definition& gate, bool builder)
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

        const auto index = gate.map - G::Vashar;
        const auto stock = v.gate.progress.gates[index];
        if (!ship.map)
        {
            if (v.gate.map) return jump(gate.map, gate.portal);
            if (!builder) return cmd;
            if (stock.signal == G::SignalState::Available) return order(A(unsigned(A::GateSignal) + index));
            if (stock.parts >= gate.cost) return ship.jumpCooldown ? cmd : order(A(unsigned(A::GateAssemble) + index));
        }
        if (SectorRoutes::find(ship.map))
        {
            const auto destination = stock.parts >= gate.cost ? 0u : gate.signal.map;
            if (ship.map != destination)
            {
                const auto* hop = SectorRoutes::firstHop(ship.map, destination);
                REQUIRE(hop);
                return jump(hop->destination, hop->position);
            }
            for (const auto& unit : v.contacts)
                if (unit.id && (v.drops.parts[unit.id - 1] & (1u << index)))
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
        if (distance > 34000. || SectorRoutes::protectedArea(ship.map, ship.position()) ||
            !clearSegment(field, ship.position(), ship.position() + delta))
            return fly(200 + int(target->id), ship.position() + delta, 29000.);
        route.cancel();
        cmd.yaw = float(std::atan2(delta.y, delta.x) / Radians);
        cmd.pitch = float(clamp(std::atan2(delta.z, std::hypot(delta.x, delta.y)) / Radians, PitchLimit));
        cmd.target = target->id;
        cmd.encounter = target->life;
        cmd.fire = 1;
        cmd.pulse = 2;
        // Orbit near the edge of Pulse range, using the cockpit warnings
        // to climb out of the attack plane and evade a locked shot.
        const auto separation = distance - .35 * ship.velocity().dot(FlightPath::unit(delta));
        cmd.forward = separation < 29000. ? -1 : separation > 30300. ? 1 : 0;
        cmd.boost = distance < 28300.;
        cmd.right = 1;
        if (target->incoming || target->phase == LancePhase::Locked)
        {
            cmd.up = 1;
            cmd.evade = target->warning == 1;
        }
        return cmd;
    }
};

struct Trial
{
    const G::Definition& gate;
    SectorWorld world;
    Ship ships[Capacity]{};
    Helm pilot[2];
    PilotAccount account[2];
    int paid = 0;
#ifndef _WIN32
    TradeStore::Store store{"."};
#endif

    Trial(Field mapOne, const G::Definition& definition) : gate(definition)
    {
#ifndef _WIN32
        REQUIRE(store.openAndRecover());
#endif
        world.seed(701);
        world.startPatrols(mapOne);
        for (int i = 0; i < 2; ++i)
        {
            REQUIRE(account[i].open(file(gate, i), ProfileKind::Server));
            auto& ship = ships[i];
            ship.id = unsigned(i + 1);
            ship.y = i * 480.f;
            world.bind(i, ship.id, {ship.id, gate.map});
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
            cmd = pilot[i].command(ships[i], view(i), mapOne, gate, !i);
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
            if (p.victory) winners.pilots[winners.count++] = {{ships[i].id, gate.map}, &account[i], &p};
            else REQUIRE(account[i].settle(p));
            REQUIRE(!ships[i].rescue);
        }
        if (winners.count)
        {
            REQUIRE(!paid && winners.count == 2);
            const auto commit = [&](TradeStore::GateJournal& journal)
            {
                REQUIRE(journal.winners == 2 && journal.map == gate.map);
                for (int i = 0; i < 2; ++i)
                {
                    const auto& combat = journal.combat[i];
                    const auto& after = journal.pilots[i].after;
                    REQUIRE(after.credits == combat.credits + gate.reward.credits);
                    REQUIRE(after.points == combat.points + gate.reward.research);
                    REQUIRE(!combat.arms.pulse[2] && after.arms.pulse[2] == gate.reward.pulseIV);
                    REQUIRE(after.bay.owned.back() == unsigned(world.pilot(i).wonItem && gate.reward.item == G::Item::TernV));
                    REQUIRE(after.generators.owned[Generators::WardIV] ==
                        unsigned(world.pilot(i).wonItem && gate.reward.item == G::Item::WardIV));
                }
#ifdef _WIN32
                // The Linux journal requires POSIX file locking. On Windows,
                // check the same batch and publish both ordinary profiles.
                journal.checksum = journal.digest();
                REQUIRE(journal.valid());
                for (int i = 0; i < 2; ++i)
                {
                    auto entry = journal.pilots[i];
                    REQUIRE(ProfileFile{file(gate, i).c_str(), ProfileKind::Server}.commit(entry.before, entry.after) == R::Ok);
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

void play(Field mapOne, const G::Definition& gate, std::ofstream& packets)
{
    const auto index = gate.map - G::Vashar;
    veteran(gate, 0);
    veteran(gate, 1);
    auto t = std::make_unique<Trial>(mapOne, gate);
    bool drop = false, assembled = false;
    unsigned parts = 0, wave = 0, shots[2]{}, kills[2]{};
    for (unsigned tick = 0; tick < 180000 && !t->paid; ++tick)
    {
        t->tick(mapOne);
        const auto v = t->view(0);
        const auto stock = v.gate.progress.gates[index];
        if (!drop && std::any_of(v.drops.parts.begin(), v.drops.parts.end(), [index](unsigned mask) { return mask & (1u << index); }))
        {
            REQUIRE(t->ships[0].map == gate.signal.map && stock.signal == G::SignalState::Active);
            t->capture(packets, 0);
            drop = true;
        }
        if (!assembled && !v.gate.map)
        {
            if (stock.parts > parts)
            {
                REQUIRE(drop && t->ships[0].map == gate.signal.map && t->account[0].profile.gates.gates[index].parts == stock.parts);
                if (stock.parts >= gate.cost) t->capture(packets, 0);
            }
            parts = stock.parts;
        }
        if (!assembled && v.gate.map)
        {
            REQUIRE(parts >= gate.cost && stock.parts == parts - gate.cost);
            REQUIRE(stock.signal == G::SignalState::Available && v.points == gate.signal.research);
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
                REQUIRE(t->ships[i].map == gate.map && pilot.gate.pilots == 2);
                REQUIRE(wave == 1 || (pilot.shots > shots[i] && pilot.kills > kills[i]));
                shots[i] = pilot.shots;
                kills[i] = pilot.kills;
                t->capture(packets, i);
            }
        }
    }
    REQUIRE(t->paid == 1 && wave == gate.waves);
    StationProfile awards[2];
    for (int i = 0; i < 2; ++i)
    {
        const auto v = t->view(i);
        REQUIRE(v.gate.phase == G::Phase::Victory && v.gate.pilots == 2);
        REQUIRE(v.shots > shots[i] && v.kills > kills[i]);
        REQUIRE(std::none_of(v.contacts.begin(), v.contacts.end(), [](const auto& unit) { return unit.available(); }));
        awards[i] = t->account[i].profile;
        t->capture(packets, i);
        std::printf("Pilot %d at tick %u: %u kills, %u CR, %u RP, %u Pulse IV, %u Tern V, %u Ward IV\n",
            i + 1, t->world.campaignTick(), v.kills, v.credits, v.points, v.pulse[2], v.bay.owned.back(), v.generators.owned[Generators::WardIV]);
    }
    // Tear down the run immediately while the victory clock is still active.
    t.reset();
    auto restart = std::make_unique<Trial>(mapOne, gate);
    for (int i = 0; i < 2; ++i)
    {
        REQUIRE(!std::memcmp(&restart->account[i].profile, &awards[i], sizeof(StationProfile)));
        REQUIRE(!restart->ships[i].map && !restart->view(i).gate.map);
        restart->capture(packets, i);
    }
    std::printf("Shared %s victory restored from %u parts and %u waves\n", gate.name, parts, wave);
}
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
    std::ofstream packets(argv[2], std::ios::binary);
    for (const auto& gate : G::Catalog) play(mapOne, gate, packets);
    packets.close();
    REQUIRE(packets);
}
