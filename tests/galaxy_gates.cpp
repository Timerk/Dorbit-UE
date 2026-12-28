#include "../Unreal/Source/Dorbit/StationRules.h"
#include "../Unreal/Source/Dorbit/GateRun.h"
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <limits>

namespace
{
using namespace DorbitFlight;
using namespace DorbitFlight::GalaxyGates;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #__VA_ARGS__); std::exit(1); } } while (false)

constexpr Key Alice{1}, Bob{2}, Builder{3}, Left{4};
constexpr Jump home(Id map) { return {map, 0, Exit, true, false, 0}; }
Jump enter(Id map)
{
    const auto* gate = find(map);
    REQUIRE(gate);
    return {0, map, gate->portal, true, false, 0};
}
constexpr bool catalogValid()
{
    unsigned id = Vashar;
    for (const auto& gate : Catalog)
    {
        if (gate.map != id++ || gate.size() > MaxEnemies || gate.signal.map != gate.map - 3 ||
            gate.waves != gate.map + 3 || gate.cost != gate.map * 4 + 4) return false;
        if (enemy(gate.map, gate.size()) || !enemy(gate.map, gate.size() - 1)) return false;
        for (unsigned wave = 1; wave <= gate.waves; ++wave)
        {
            for (unsigned pilots = 1; pilots <= 10; ++pilots)
            {
                const auto n = gate.counts(wave, pilots);
                if (n.boss != unsigned(wave == gate.waves) || n.runners + n.guards == 0 ||
                    n.runners + 2 * n.boss > gate.pool.runners || n.guards > gate.pool.guards) return false;
            }
        }
    }
    return true;
}
static_assert(catalogValid());
static_assert(!find(0) && !find(3) && !find(7) && !find(UINT32_MAX));
static_assert(Catalog[0].counts(1,2).runners == 4 && Catalog[0].counts(2,3).runners == 8);
static_assert(Catalog[2].counts(9,10).runners == 12 && Catalog[2].counts(9,10).guards == 5);
static_assert(Stock{999,SignalState::Active,9}.valid(Catalog[1]));
static_assert(!Stock{999,SignalState::Active,9}.valid(Catalog[0]));
static_assert(!Stock{0,SignalState::Available,1}.valid(Catalog[0]));
static_assert(!Stock{1000,SignalState::Done,0}.valid(Catalog[0]));
static_assert(!Stock{0,SignalState(3),0}.valid(Catalog[0]));

constexpr bool operationPayouts()
{
    constexpr unsigned required[] = {8,10,12}, cache[] = {4,5,6};
    constexpr unsigned credits[] = {10000,25000,50000}, points[] = {2,3,4};
    constexpr unsigned wins[] = {150000,300000,500000}, research[] = {6,10,15}, ammo[] = {15000,25000,40000};
    for (unsigned i = 0; i < 3; ++i)
    {
        const auto& reward = Catalog[i].reward;
        if (reward.credits != wins[i] || reward.research != research[i] || reward.pulseIV != ammo[i] ||
            reward.percent != (i == 2 ? 35u : 20u)) return false;
        Collector pilot{7,i+1,{}};
        auto& stock = pilot.saved.gates[i];
        stock = {required[i]-1, SignalState::Active, required[i]-1};
        pilot.pending = rollParts(pilot.map,"Overlord",pilot.saved.guarantees(pilot.map),[] { return UINT32_MAX; });
        std::uint32_t balance = 0, earned = 0;
        if (!settle(pilot,balance,earned) || !settle(pilot,balance,earned)) return false;
        if (balance != credits[i] || earned != points[i] || stock.signal != SignalState::Done ||
            stock.parts != required[i] + cache[i] || stock.progress || pilot.saved.guarantees(pilot.map)) return false;
    }
    return true;
}
static_assert(operationPayouts());

void progressAndBoxes()
{
    Progress saved;
    saved.gates[0] = {23,SignalState::Done,0};
    saved.gates[1] = {19,SignalState::Active,9};
    std::array<unsigned char, sizeof(Progress)> bytes{};
    std::memcpy(bytes.data(), &saved, bytes.size());
    Progress loaded;
    REQUIRE(loaded.decode(bytes.data(), bytes.size()));
    REQUIRE(loaded.gates[0].parts == 23 && loaded.guarantees(2) && !loaded.guarantees(1));
    REQUIRE(!loaded.decode(nullptr, bytes.size()) && !loaded.decode(bytes.data(), bytes.size() - 1));
    saved.gates[1].progress = 10;
    REQUIRE(!loaded.decode(&saved, sizeof(saved)) && loaded.gates[1].progress == 9);
    saved.gates[1] = {0,SignalState::Done,1};
    REQUIRE(!loaded.decode(&saved, sizeof(saved)));

    auto low = [] { return 0u; };
    auto high = [] { return UINT32_MAX; };
    REQUIRE(chances("Skirmisher") == Parts{8,0,0} && chances("Raider") == Parts{12,0,0});
    REQUIRE(chances("Marauder") == Parts{12,8,0} && chances("Warden") == Parts{16,12,0});
    REQUIRE(chances("Ravager") == Parts{16,12,10} && chances("Overlord") == Parts{20,16,14});
    REQUIRE(rollParts(3,"Overlord",true,low) == Parts{1,1,2});
    REQUIRE(rollParts(2,"Warden",loaded.guarantees(2),high) == Parts{0,1,0});
    REQUIRE(rollParts(1,"Raider",false,high) == Parts{});
    for (auto map : {0u,4u,5u,6u,7u,UINT32_MAX})
        REQUIRE(rollParts(map,"Overlord",true,low) == Parts{});

    Collectors ships{};
    ships[0] = {4,2,{0,0,0}};
    ships[1] = {2,2,{1200,0,0},loaded};
    ships[2] = {1,1,{}};
    ships[3] = {3,2,{1201,0,0},loaded};
    ships[4] = {5,2,{},loaded,{},false,false};
    ships[5] = {6,2,{},loaded,{},true,true};
    ships[0].saved.gates[0] = {998,SignalState::Active,6};
    Parts mixed{3,2,0};
    assign(mixed, 2, {}, ships);
    REQUIRE(mixed == Parts{} && ships[0].pending == Parts{1,0,0} && ships[1].pending == Parts{2,2,0});
    for (unsigned i = 2; i < 6; ++i) REQUIRE(ships[i].pending == Parts{});
    Parts more{999,0,0};
    assign(more, 2, {}, ships);
    REQUIRE(more == Parts{25,0,0});
    std::uint32_t credits = 0, points = 0;
    REQUIRE(settle(ships[0], credits, points) && ships[0].saved.gates[0].progress == 6);
    REQUIRE(settle(ships[1], credits, points));
    const auto& done = ships[1].saved.gates[1];
    REQUIRE(done.signal == SignalState::Done && !done.progress && done.parts == 26);
    REQUIRE(credits == 25000 && points == 3 && settle(ships[1], credits, points));
    REQUIRE(credits == 25000 && points == 3);
    ships[1].pending = {1,1,1};
    REQUIRE(!settle(ships[1], credits, points) && done.parts == 26);
    ships[1].pending = {};
    ships[1].position = {};
    Parts tied{0,0,1};
    assign(tied, 2, {}, ships);
    REQUIRE(ships[1].pending[2] == 1 && !ships[0].pending[2]);
}

void signals()
{
    for (unsigned i = 0; i < std::size(Catalog); ++i)
    {
        const auto& gate = Catalog[i];
        Run run;
        Collector pilot{7,gate.signal.map,{}};
        auto& stock = pilot.saved.gates[i];
        std::uint32_t revision = 0, credits = ProfileLimit - 1, points = 999999;
        auto ask = [&](Action action, unsigned seq) {
            return run.request(action,gate.map,7,true,seq,revision,pilot.saved);
        };
        REQUIRE(ask(Action::Assemble,1) == Result::NeedParts);
        REQUIRE(ask(Action::Accept,1) == Result::Ok);
        REQUIRE(ask(Action::Accept,1) == Result::Stale && ask(Action::Accept,2) == Result::AlreadyActive);
        REQUIRE(pilot.saved.guarantees(pilot.map) && revision == 1);
        pilot.pending[i] = gate.signal.required - 1;
        REQUIRE(settle(pilot,credits,points) && stock.progress == gate.signal.required - 1);
        pilot.pending[i] = 2;
        REQUIRE(settle(pilot,credits,points) && stock.signal == SignalState::Done);
        REQUIRE(stock.parts == gate.signal.required + 1 + gate.signal.cache && !stock.progress);
        REQUIRE(credits == ProfileLimit && points == 1000000 && ask(Action::Accept,2) == Result::AlreadyDone);
        pilot.pending[i] = gate.cost + 2 - stock.parts;
        REQUIRE(settle(pilot,credits,points) && ask(Action::Assemble,2) == Result::Ok);
        REQUIRE(stock.parts == 2 && stock.signal == SignalState::Available);
        REQUIRE(ask(Action::Accept,3) == Result::Ok && stock.signal == SignalState::Active);
        REQUIRE(ask(Action::Assemble,4) == Result::Busy && revision == 3);
    }
}

struct World
{
    Run run;
    Arena arena;
    Connections peers{{{Alice,{}},{Bob,{}},{Builder,{}}}};
    Progress progress;
    std::uint32_t revision = 0;
    unsigned draws = 0;

    void build(Id map)
    {
        const auto* gate = find(map);
        REQUIRE(gate);
        const auto index = map - Vashar;
        REQUIRE(index < progress.gates.size());
        auto& stock = progress.gates[index];
        stock = {gate->cost + 1,SignalState::Active,3};
        REQUIRE(run.request(Action::Assemble,map,8,true,revision+1,revision,progress) == Result::Ok);
        REQUIRE(stock.parts == 1 && stock.progress == 3 && stock.signal == SignalState::Active);
        REQUIRE(run.openMap() == map && run.status(Builder).builder == 8 && !run.status(Builder).entered);
    }

    Step advance(unsigned ticks = 1)
    {
        Step step;
        for (unsigned i = 0; i < ticks; ++i)
        {
            step = run.tick(peers, arena, [&] { return draws++ % 2 ? UINT32_MAX : 0u; });
            if (i + 1 < ticks) REQUIRE(step.event == Event::Quiet);
            for (unsigned j = 0; j < step.spawned; ++j)
            {
                const auto& s = step.spawns[j];
                REQUIRE(s.life && s.life == run.life(s.slot) && enemy(step.map,s.slot));
                arena.positions[s.slot] = s.point;
            }
        }
        return step;
    }

    void clearWave()
    {
        for (unsigned i = 0; i < MaxEnemies; ++i)
        {
            const auto life = run.life(i);
            if (!life) continue;
            REQUIRE(run.defeated(i,life) && !run.defeated(i,life));
        }
    }
};

void failureAndReentry()
{
    World world;
    auto& run = world.run;
    REQUIRE(run.jump(Alice,enter(Vashar)) == Result::Closed);
    REQUIRE(run.request(Action::Accept,7,1,true,1,world.revision,world.progress) == Result::Invalid);
    REQUIRE(run.request(Action::Accept,4,1,false,1,world.revision,world.progress) == Result::Dead);
    world.build(Vashar);
    REQUIRE(run.protects(0,Catalog[0].portal) && !run.protects(Vashar,Exit));
    REQUIRE(run.jump(Alice,enter(Korrath)) == Result::Closed);
    REQUIRE(run.jump({},enter(Vashar)) == Result::Invalid);
    auto in = enter(Vashar);
    in.source = 1;
    REQUIRE(run.jump(Alice,in) == Result::Closed);
    in.source = 0;
    in.cooldown = 1;
    REQUIRE(run.jump(Alice,in) == Result::Stabilizing);
    in.cooldown = 0;
    in.docked = true;
    REQUIRE(run.jump(Alice,in) == Result::Docked);
    in.docked = false;
    in.position.x += JumpRadius + 1;
    REQUIRE(run.jump(Alice,in) == Result::OutOfRange);
    in.position.x = std::numeric_limits<double>::quiet_NaN();
    REQUIRE(run.jump(Alice,in) == Result::OutOfRange && !run.status(Alice).entered);
    world.advance(AbandonTime - 1);
    REQUIRE(run.status(Alice).paused() && run.status(Alice).ticks == FirstDelay);
    REQUIRE(run.jump(Alice,enter(Vashar)) == Result::Ok && run.jump(Alice,enter(Vashar)) == Result::Invalid);
    world.advance(20);
    REQUIRE(run.jump(Alice,home(Vashar)) == Result::Ok && run.status(Alice).lives == Lives);
    world.advance(60);
    REQUIRE(run.status(Alice).ticks == FirstDelay - 20);
    REQUIRE(run.jump(Alice,enter(Vashar)) == Result::Ok);
    const auto first = world.advance(FirstDelay - 20);
    REQUIRE(first.event == Event::WaveStarted && first.spawned == 3);
    REQUIRE(run.jump(Alice,home(Vashar)) == Result::Sealed);
    REQUIRE(run.depart(Alice,true) && !run.depart(Alice,false) && run.status(Alice).lives == 2);
    REQUIRE(run.jump(Alice,enter(Vashar)) == Result::Ok && run.depart(Alice,false));
    REQUIRE(run.status(Alice).lives == 1 && run.jump(Alice,enter(Vashar)) == Result::Ok);
    REQUIRE(run.depart(Alice,true) && run.jump(Alice,enter(Vashar)) == Result::NoLives);
    const auto exhausted = world.advance();
    REQUIRE(exhausted.closing() && exhausted.event == Event::Exhausted && exhausted.map == Vashar);
    REQUIRE(!run.openMap() && !run.life(0) && !run.status(Alice).entered);
    REQUIRE(world.progress.gates[0].parts == 1);
    world.build(Vashar);
    REQUIRE(run.jump(Alice,enter(Vashar)) == Result::Ok && run.status(Alice).lives == Lives);
    world.advance(FirstDelay);
    REQUIRE(!run.defeated(0,first.spawns[0].life) && !run.defeated(UINT32_MAX,1));
    REQUIRE(run.depart(Alice,false));
    REQUIRE(world.advance(AbandonTime).event == Event::Abandoned && !run.life(0));
    world.build(Sylith);
    REQUIRE(world.advance(AbandonTime).event == Event::Abandoned);
}

void complete(const Definition& gate)
{
    World world;
    auto& run = world.run;
    const auto id = gate.map;
    world.build(id);
    REQUIRE(run.jump(Alice,enter(id)) == Result::Ok && run.jump(Bob,enter(id)) == Result::Ok);
    for (unsigned wave = 1; wave <= gate.waves; ++wave)
    {
        const auto start = world.advance(wave == 1 ? FirstDelay : WaveDelay);
        const auto n = gate.counts(wave,wave == 1 ? 2 : 1);
        REQUIRE(start.event == Event::WaveStarted && start.spawned == n.runners + n.guards + n.boss);
        REQUIRE(run.status(Alice).wave == wave && run.status(Alice).phase == Phase::Fighting);
        if (wave == 1)
        {
            REQUIRE(run.jump(Left,enter(id)) == Result::Ok && run.status(Left).pilots == 3);
            REQUIRE(!run.life(n.runners) && run.depart(Left,false)); // disconnected
        }
        if (wave < gate.waves)
        {
            world.clearWave();
            REQUIRE(world.advance().event == Event::WaveCleared && run.status(Bob).phase == Phase::Interval);
            if (wave == 1) REQUIRE(run.jump(Bob,home(id)) == Result::Ok);
            continue;
        }
        const auto boss = gate.size() - 1;
        REQUIRE(run.life(boss) && start.spawns[0].slot == boss);
        const auto origin = world.arena.positions[boss];
        REQUIRE((origin - Vector{49500,0,6000}).squared() == 0.);
        world.peers[0].position = origin - world.arena.right * 6800.;
        const Collider rock{origin + world.arena.right * 6800.,{},1000.};
        world.arena.rocks = {&rock,1};
        const auto escorts = world.advance(EscortDelay);
        REQUIRE(escorts.event == Event::Reinforced && escorts.spawned == EscortCount);
        for (unsigned i = 0; i < escorts.spawned; ++i)
        {
            const auto& s = escorts.spawns[i];
            REQUIRE(s.grace == 60 && s.slot < gate.pool.runners && clear(world.arena.rocks,s.point,1200.));
            REQUIRE((s.point - world.peers[0].position).squared() >= 3500. * 3500.);
            REQUIRE((s.point - origin).y * (i ? 1 : -1) > 0);
        }
        const auto old = escorts.spawns[0];
        REQUIRE(run.defeated(old.slot,old.life));
        REQUIRE(world.advance(EscortDelay).spawned > 0 && !run.defeated(old.slot,old.life));
        REQUIRE(run.defeated(boss,run.life(boss)));
        REQUIRE(world.advance(EscortDelay).event == Event::Quiet); // escorts still alive
        world.clearWave();
        world.arena.rocks = {};
    }
    world.peers[3].key = Bob; // no double payout even with duplicate peer records
    world.draws = 0;
    const auto win = world.advance();
    REQUIRE(win.event == Event::Won && win.winners == 2 && world.draws == 2);
    REQUIRE(win.awards[0].key == Alice && win.awards[0].item && win.awards[1].key == Bob && !win.awards[1].item);
    REQUIRE(!run.openMap() && run.status(Alice).phase == Phase::Victory);
    REQUIRE(run.jump(Bob,enter(id)) == Result::Closed && !run.protects(0,gate.portal));
    REQUIRE(run.request(Action::Assemble,Vashar,8,true,2,world.revision,world.progress) == Result::Busy);
    StationProfile winner, partner;
    REQUIRE(award(winner,id,win.awards[0].item) && award(partner,id,win.awards[1].item));
    REQUIRE(winner.credits == gate.reward.credits && winner.points == gate.reward.research);
    REQUIRE(winner.arms.pulse[2] == gate.reward.pulseIV && partner.arms.pulse == winner.arms.pulse);
    REQUIRE(winner.revision == 1 && partner.revision == 0 && winner.bay.slots == partner.bay.slots);
    REQUIRE(winner.bay.owned[3] == unsigned(id != Korrath) && !partner.bay.owned[3]);
    REQUIRE(winner.generators.stored(Generators::WardIV) == unsigned(id == Korrath));
    REQUIRE(winner.valid() && partner.valid());
    winner.credits = winner.arms.pulse[2] = ProfileLimit - 1;
    winner.points = 999999;
    REQUIRE(award(winner,id,false) && winner.credits == ProfileLimit &&
        winner.arms.pulse[2] == ProfileLimit && winner.points == 1000000);
    winner.revision = ProfileLimit;
    REQUIRE(!award(winner,id,true) && !award(winner,7,false));
    REQUIRE(world.advance(VictoryTime - 1).winners == 0);
    const auto end = world.advance();
    REQUIRE(end.closing() && end.event == Event::Closed && end.map == id);
    REQUIRE(run.status(Alice).phase == Phase::Closed && !run.status(Bob).entered);
    world.build(id);
    REQUIRE(run.jump(Alice,enter(id)) == Result::Ok && run.status(Alice).wave == 0);
}

void bosses()
{
    for (const auto& gate : Catalog)
    {
        const auto id = gate.map;
        const auto& spec = *enemy(id,gate.size() - 1);
        Boss boss;
        const Vector nearPoint{15000,0,0};
        const auto tick = [&](double hp, double shield) { boss.steer(id,hp,shield,nearPoint,{}); };
        tick(spec.hull,spec.shield);
        REQUIRE(boss.phase == 1 && !boss.canFire && boss.warning(id)[0]);
        const unsigned windUp = id == Korrath ? 96 : 69;
        for (unsigned i = 0; i < windUp; ++i) tick(spec.hull,spec.shield);
        REQUIRE(boss.canFire);
        boss.steer(id,spec.hull,spec.shield,{0,15000,0},{});
        REQUIRE(!boss.canFire && boss.bearing.x == 1.);
        tick(spec.hull,0.);
        REQUIRE(boss.phase == 2 && boss.clock == 0 && !boss.canFire);
        tick(spec.hull,spec.shield);
        REQUIRE(boss.phase == 2 && boss.clock == 1);
        tick(.4 * spec.hull,spec.shield);
        REQUIRE(boss.phase == 3 && boss.clock == 0 && boss.volley == 3);
        REQUIRE(id == Korrath ? boss.axis.y == 1. : boss.axis.z == 1.);
        boss.steer(id,spec.hull,0.,{30000,0,0},{});
        REQUIRE(!boss.canFire && !boss.bearing.squared());
        boss.steer(id,spec.hull,0.,nearPoint,{0,10000,0});
        REQUIRE(boss.phase == 3 && boss.volley == 4);
        REQUIRE(id == Vashar ? boss.bearing.y == 0. : boss.bearing.y > 0.);
    }
}
}

int main()
{
    progressAndBoxes();
    signals();
    failureAndReentry();
    for (const auto& gate : Catalog) complete(gate);
    bosses();
}
