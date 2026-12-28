#include "../Unreal/Source/Dorbit/FlightPrediction.h"
#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include <cstdlib>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>

namespace
{
using namespace DorbitFlight;
using namespace FoundryBalance;
using Result = StationResult;
using Action = StationAction;
#define REQUIRE(x) do { if (!(x)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #x); std::exit(1); } } while (false)

void orders()
{
    constexpr unsigned bonuses[][8] = {
        {0,0,0,15,0,0,30,60}, {0,0,0,15,0,0,30,60},
        {0,0,0,0,10,0,20,40}, {0,0,0,0,10,0,20,0}
    };
    for (unsigned g = 0; g < 4; ++g)
    {
        for (unsigned r = 0; r < 8; ++r)
        {
            StationProfile p;
            p.cargo[r] = 3;
            auto before = p;
            Cargo order{};
            order[r] = 2;
            Ship away{1};
            away.x = 80000;
            const auto code = Action(262 + g);
            const auto result = applyStation(p, {false, true, 0}, away, code, 1, 1, 0, order);
            REQUIRE(boostPercent(g, r) == bonuses[g][r]);
            if (bonuses[g][r])
            {
                REQUIRE(result == Result::Ok && p.cargo[r] == 1 && p.revision == 1);
                REQUIRE((p.boosts.groups[g] == BoostReserve{r, g < 2 ? 20u : 1200u}));
                REQUIRE(applyStation(p, {}, {}, code, 1, 1, 0, order) == Result::Duplicate);
                REQUIRE(applyStation(p, {}, {}, code, 2, 1, 0, order) == Result::NeedCargo);
            }
            else REQUIRE(result == Result::IncompatibleBoost && !std::memcmp(&before, &p, sizeof(p)));
            REQUIRE(p.valid());
        }
    }

    StationProfile p;
    p.cargo = {0,0,0,3,3,0,2,1};
    auto apply = [&](unsigned code, Cargo order, bool alive = true)
    {
        auto before = p;
        auto result = applyStation(p, {false, alive}, {}, Action(code), p.revision + 1, 1, 0, order);
        if (result != Result::Ok) REQUIRE(!std::memcmp(&before, &p, sizeof(p)));
        REQUIRE(p.valid());
        return result;
    };
    const Cargo jade{0,0,0,0,1}, sun{0,0,0,0,0,0,1};
    REQUIRE(apply(265, {}) == Result::Invalid);
    REQUIRE(apply(265, {1,1}) == Result::Invalid);
    REQUIRE(apply(265, {0,0,0,0,UINT32_MAX}) == Result::Invalid);
    REQUIRE(apply(265, jade, false) == Result::Dead);
    REQUIRE(apply(265, jade) == Result::Ok);
    auto& engine = p.boosts.groups[EngineBoost];
    for (int i = 0; i < 65; ++i) REQUIRE(!engine.tick());
    REQUIRE(apply(265, jade) == Result::Ok && engine.remaining == 1199 && engine.elapsed == 5);
    REQUIRE(apply(265, sun) == Result::ConfirmBoost);
    REQUIRE(apply(269, sun) == Result::Ok && (engine == BoostReserve{Sunsteel, 600}));
    engine.remaining = ProfileLimit - 600;
    REQUIRE(apply(269, sun) == Result::Ok && engine.remaining == ProfileLimit);
    p.cargo[Sunsteel] = 1;
    REQUIRE(apply(265, sun) == Result::ReserveFull);
    REQUIRE(apply(269, jade) == Result::Ok && engine.remaining == 600);
    for (int i = 0; i < 35999; ++i) REQUIRE(!engine.tick());
    REQUIRE(engine.tick() && engine == BoostReserve{});

    for (auto bad : {BoostReserve{Violetite, 1}, BoostReserve{Jadesteel, 0}, BoostReserve{0, 1},
        BoostReserve{Sunsteel, 1, 60}, BoostReserve{UINT32_MAX, 1}, BoostReserve{Sunsteel, ProfileLimit + 1}})
    {
        engine = bad;
        REQUIRE(!p.valid());
    }
    engine = {};
    p.boosts.groups[LaserBoost] = {Sunsteel, 1, 1};
    REQUIRE(!p.valid());
    Input input;
    input.action = 269;
    input.request = input.transaction = 1;
    input.manifest = jade;
    REQUIRE(input.valid());
    input.batches = 2;
    REQUIRE(!input.valid());
    input.batches = 1;
    input.manifest[Sunsteel] = 1;
    REQUIRE(!input.valid());
    input.action = std::uint32_t(StationAction::BuyShip);
    REQUIRE(!input.valid());
    input.manifest = {};
    REQUIRE(input.valid());
    input.action = std::uint32_t(StationAction::LastShipyard) + 1;
    REQUIRE(!input.valid());
}

void combat()
{
    PilotAccount account;
    auto& p = account.profile;
    p.revision = 15;
    p.bay.slots = {0,4,0,1};
    p.bay.owned[2] = 1;
    p.boosts.groups[LaserBoost] = {Violetite, 1};
    p.boosts.groups[RocketBoost] = {Sunsteel, 3};
    p.skills.levels[8] = 5;
    p.arms.rockets[4] = 3;
    p.arms.owned[0] = p.arms.fitted = 1;
    REQUIRE(p.valid());

    SentinelRules fight;
    fight.bind(0, 1);
    auto& pilot = fight.pilots[0];
    account.equip(pilot, true);
    auto& rack = pilot.rockets;
    const auto& groups = pilot.boosts.groups;
    SentinelInput sample[Capacity]{};
    auto& cmd = sample[0];
    cmd = {1, fight.enemies[0].position - Vector{18000,0,0}, {1,0,0}, true, fight.enemies[0].life, 0};
    cmd.target = cmd.rocketTarget = 1;
    cmd.rocketLife = cmd.encounter;
    cmd.pulse = cmd.weapon = cmd.press = 1;
    auto step = [&]() { fight.step(sample, [](Vector, Vector) { return true; }); };
    cmd.protectedZone = true;
    step();
    REQUIRE(groups[LaserBoost].remaining == 1 && groups[RocketBoost].remaining == 3);
    cmd.protectedZone = false;
    pilot.pulse[0] = 1;
    step();
    REQUIRE(pilot.volley == Volley::Ammo && groups[LaserBoost].remaining == 1 && !rack.pendingCount);
    pilot.pulse[0] = 2;
    ++cmd.press;
    step();
    const double damage = (175. * 1.27 * 1.6 + 65. * 1.12) * 2.;
    REQUIRE(std::abs(fight.enemies[0].hull - (4000. - damage * .2)) < .001);
    REQUIRE(!pilot.pulse[0] && groups[LaserBoost] == BoostReserve{});
    REQUIRE(rack.ammo[0] == 99 && rack.pendingCount == 1 && groups[RocketBoost].remaining == 2);
    REQUIRE(rack.pending[0].damage >= 1040. && rack.pending[0].damage <= 1300.);
    cmd.fire = false;
    cmd.weapon = 5;
    ++cmd.press;
    step();
    REQUIRE(rack.loading && groups[RocketBoost].remaining == 2);
    rack.loaded = 3;
    rack.loading = false;
    ++cmd.rocketLife;
    ++cmd.press;
    step();
    REQUIRE(rack.loaded == 3 && groups[RocketBoost].remaining == 2);
    --cmd.rocketLife;
    ++cmd.press;
    step();
    REQUIRE(!rack.ammo[4] && !rack.loaded && rack.pendingCount == 4 && groups[RocketBoost] == BoostReserve{});
    REQUIRE(rack.pending[1].damage == 2600. && rack.pending[2].damage == 2600. && rack.pending[3].damage == 2000.);
    step();
    REQUIRE(!pilot.launched && rack.pendingCount == 4);
}

void rocketViews()
{
    Encounter scene;
    REQUIRE(scene.setSector(0));
    auto& fight = scene.fight;
    fight.bind(0, 1);
    auto& rack = fight.pilots[0].rockets;
    const auto& first = fight.enemies[0];
    const auto& second = fight.enemies[1];
    RocketFrame frame;
    frame.position = (first.position + second.position) * .5;
    frame.targetPosition = first.position;
    frame.target = first.id;
    frame.encounter = first.life;
    frame.life = fight.pilots[0].life;
    std::mt19937 random(73);
    REQUIRE(rack.fireSingle(frame, random) == RocketResult::Fired);
    rack.tick(frame, [&](unsigned, unsigned, Vector& end) { end = first.position; return true; },
        [](const RocketResolution&) { REQUIRE(false); });
    REQUIRE(rack.equip(3));
    rack.ammo[4] = rack.loaded = 3;
    frame.targetPosition = second.position;
    frame.target = second.id;
    frame.encounter = second.life;
    REQUIRE(rack.activate(frame, random) == RocketResult::Fired);
    const auto view = observe(fight, 0);
    REQUIRE(validRoster(view, 0) && view.inFlight == 4 && view.projectileTarget == second.id);
    REQUIRE(view.projectiles[0].age == 1 && view.projectiles[3].age == 0);
    for (unsigned i = 0; i < view.inFlight; ++i)
    {
        const auto& row = view.projectiles[i];
        const auto& shot = rack.pending[i];
        REQUIRE(row.tracks(view.contacts) && row.target == shot.target && row.encounter == shot.encounter);
        REQUIRE(row.index == shot.index && row.count == shot.count && row.age == shot.age);
        REQUIRE(row.position.x == float(shot.position.x) && row.position.y == float(shot.position.y) &&
            row.position.z == float(shot.position.z));
    }
    // A laser can destroy the target after this tick's rocket pass.
    auto stale = view;
    stale.contacts[0].respawn = 1;
    stale.contacts[0].hull = stale.contacts[0].shield = 0;
    REQUIRE(validRoster(stale, 0) && !stale.projectiles[0].tracks(stale.contacts));
    stale = view;
    ++stale.contacts[1].life;
    REQUIRE(validRoster(stale, 0) && stale.projectiles[0].tracks(stale.contacts));
    REQUIRE(!stale.projectiles[1].tracks(stale.contacts));

    const auto reject = [&](auto change)
    {
        auto bad = view;
        change(bad);
        REQUIRE(!validRoster(bad, 0));
    };
    reject([](auto& v) { v.inFlight = UINT32_MAX; });
    reject([](auto& v) { v.projectiles[0].target = 0; });
    reject([](auto& v) { v.projectiles[0].target = WorldContacts + 1; });
    reject([](auto& v) { v.projectiles[0].encounter = 0; });
    reject([](auto& v) { v.projectiles[0].position.z = std::numeric_limits<float>::quiet_NaN(); });
    reject([](auto& v) { v.projectiles[0].age = 481; });
    reject([](auto& v) { v.projectiles[0].count = 0; });
    reject([](auto& v) { v.projectiles[1].count = 6; });
    reject([](auto& v) { v.projectiles[1].index = 3; });
    reject([](auto& v) { v.projectiles[4] = v.projectiles[0]; });
    reject([](auto& v) { ++v.projectile.x; });
    reject([](auto& v) { ++v.projectileLife; });
    reject([](auto& v) { v.projectileTarget = 1; });
    // Resolve only the middle round. Remaining fan indices must not
    // collapse or fan out again when a packet skips the launch tick.
    rack.pending[2].position = second.position;
    rack.tick(frame, [&](unsigned target, unsigned, Vector& end)
    {
        end = target == first.id ? first.position : second.position;
        return true;
    }, [](const RocketResolution&) {});
    const auto partial = observe(fight, 0);
    REQUIRE(validRoster(partial, 0) && partial.inFlight == 3 && partial.projectiles[0].age == 2);
    REQUIRE(partial.projectiles[1].index == 0 && partial.projectiles[2].index == 2 && partial.projectiles[2].count == 3);
    rack.pendingCount = 0;
    const auto empty = observe(fight, 0);
    REQUIRE(validRoster(empty, 0) && !empty.inFlight && !empty.projectileTarget);
}

void movement()
{
    PilotAccount account;
    account.profile.revision = 2;
    auto& groups = account.profile.boosts.groups;
    groups[ShieldBoost] = {Violetite, 1, 59};
    groups[EngineBoost] = {Sunsteel, 1, 57};
    Encounter scene;
    scene.fight.bind(0, 1);
    auto& pilot = scene.fight.pilots[0];
    account.equip(pilot);
    REQUIRE(pilot.shield == 1000 && pilot.generators.shield == 1400);
    pilot.shield = 1350;
    pilot.shieldDelay = 100;
    Ship ships[Capacity]{{1}};
    auto& ship = ships[0];
    ship.speed = 4920;
    ship.vx = 9960;
    Input commands[Capacity]{};
    commands[0].forward = commands[0].boost = 1;
    Prediction client;
    const auto initial = ship;
    REQUIRE(client.reconcile(initial, 0, {}, groups[EngineBoost]));
    for (int t = 0; t < 10; ++t)
    {
        scene.advance(ships, commands, {});
        REQUIRE(pilot.shield == 1000 && pilot.shieldDelay == 99 - t);
        REQUIRE(ship.speed == (t < 2 ? 4920u : 4100u));
        if (t < 3) REQUIRE(ship.vx == 9960);
        client.predict(commands[0], {});
        REQUIRE(client.ship.speed == ship.speed && client.ship.x == ship.x && client.ship.vx == ship.vx);
    }
    REQUIRE(client.reconcile(initial, 0, {}, groups[EngineBoost]));
    REQUIRE(!client.engine.remaining && client.ship.x == ship.x && client.ship.vx == ship.vx);
    REQUIRE(account.profile.boosts.groups[EngineBoost].elapsed == 57);
    groups[EngineBoost] = {Sunsteel, 600};
    account.equip(pilot, true);
    commands[0].boost = 0;
    commands[0].cruise = 1;
    ship.vx = 28920;
    scene.advance(ships, commands, {});
    REQUIRE(ship.cruising && ship.vx == 28920);
    ship = Ship{1};
    commands[0] = {};
    commands[0].evade = 1;
    scene.advance(ships, commands, {});
    REQUIRE(ship.vy == 10420);
    groups[EngineBoost] = {Sunsteel, 1, 57};
    account.equip(pilot, true);
    ship.docked = 1;
    scene.advance(ships, commands, {});
    REQUIRE(pilot.shield == 1000 && pilot.boosts.groups[EngineBoost].elapsed == 58);
    pilot.respawn = 2;
    scene.advance(ships, commands, {});
    scene.advance(ships, commands, {});
    REQUIRE(!pilot.respawn && ship.speed == 4100 && !pilot.boosts.groups[EngineBoost].remaining);
}

void persistence(ProfileKind kind)
{
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = "boost-" + std::to_string(id) + ".profile";
    StationStorage::Record old{};
    old.version = 10;
    old.kind = kind;
    auto& p = old.profile;
    p.credits = 12345;
    p.revision = 8;
    p.cargo = {0,0,0,2,2,0,2,1};
    p.hunt = {2,1,2,4500,2};
    REQUIRE(p.foundry.advance(800));
    p.foundry.robots[0].credit = 13;
    p.foundry.robots[0].refill(800);
    p.shipment = {{0,0,0,0,0,2}, 8, 800, 860};
    REQUIRE(p.valid());
    const auto bytes = reinterpret_cast<const unsigned char*>(&old);
    const auto checksum = StationStorage::digestBytes(bytes, 668);
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes), 668);
    out.write(reinterpret_cast<const char*>(&checksum), sizeof(checksum));
    out.close();

    PilotAccount account;
    REQUIRE(account.open(path, kind) && !std::memcmp(&account.profile, &p, sizeof(p)));
    Encounter scene;
    scene.fight.bind(0, 1);
    auto& pilot = scene.fight.pilots[0];
    account.equip(pilot, true);
    Ship ships[Capacity]{{1}};
    auto& ship = ships[0];
    Input input;
    auto order = [&](unsigned code, unsigned resource, Result expected = Result::Ok)
    {
        input.action = code;
        input.transaction = account.profile.revision + 1;
        ++input.request;
        input.manifest = {};
        input.manifest[resource] = 1;
        account.wait = 0;
        REQUIRE(input.valid() && account.request(input, ship, pilot, 0, 800) && account.result == expected);
    };
    order(262, Emberglass);
    order(263, Emberglass);
    order(264, Violetite);
    REQUIRE(pilot.shield == 1000 && pilot.generators.shield == 1400);
    pilot.shield = 1350;
    pilot.shieldDelay = 230;
    order(264, Jadesteel, Result::ConfirmBoost);
    REQUIRE(pilot.shield == 1350 && pilot.cargo[Jadesteel] == 2);
    order(268, Jadesteel);
    REQUIRE(pilot.shield == 1100 && pilot.shieldDelay == 230);
    order(265, Sunsteel);
    REQUIRE(std::filesystem::file_size(path) == sizeof(StationStorage::Record));
    const auto applied = account.profile;
    REQUIRE(account.request(input, ship, pilot, 0, 800) && pilot.cargo == applied.cargo);

    Input commands[Capacity]{};
    auto& cmd = commands[0];
    cmd.fire = cmd.encounter = cmd.weapon = cmd.press = 1;
    cmd.target = 2;
    cmd.rocketTarget = 3;
    cmd.rocketLife = 1;
    ship.x = 52900;
    ship.y = -2600;
    ship.z = 6500;
    scene.advance(ships, commands, {});
    REQUIRE(pilot.volley == Volley::Fired && pilot.launched && account.settle(pilot));
    const auto shot = observe(scene.fight, 0);
    REQUIRE(shot.shotTarget == 2 && shot.projectileTarget == 3 && shot.projectileLife == 1);
    REQUIRE(shot.contacts[0].shield == 2000 && shot.contacts[2].shield == 500);
    REQUIRE(std::abs(shot.contacts[1].shield - (500. - 65. * 1.15 * .8)) < .001);
    REQUIRE(account.profile.ammo == (kind == ProfileKind::Server ? 9999u : 10000u));
    REQUIRE(account.profile.boosts.groups[LaserBoost].remaining == account.profile.ammo - 9990);
    // Delivery must carry the live fractional clock and both ammunition debits.
    REQUIRE(account.request({}, ship, pilot, 0, 860));
    REQUIRE(account.profile.cargo[Chalksalt] == 2 && account.profile.ammo == 9999);
    REQUIRE(account.profile.arms.rockets[0] == 99 && account.profile.boosts.groups == pilot.boosts.groups);
    REQUIRE(pilot.boosts.groups[LaserBoost].remaining == 9 && pilot.boosts.groups[RocketBoost].remaining == 9);
    cmd = {};
    const int interval = kind == ProfileKind::Server ? 300 : 60;
    ship.docked = 1;
    for (int tick = 1; tick <= interval + 7; ++tick)
    {
        scene.advance(ships, commands, {});
        REQUIRE(account.settle(pilot));
        REQUIRE((account.profile.boosts.groups == pilot.boosts.groups) == (tick == interval));
    }
    auto view = observe(scene.fight, 0);
    account.describe(view);
    REQUIRE(view.boosts.groups == pilot.boosts.groups && view.boosts.groups[EngineBoost].elapsed == 8);
    REQUIRE(account.settle(pilot, true));
    auto forged = account.profile;
    ++forged.boosts.groups[LaserBoost].remaining;
    REQUIRE(!account.save(forged));
    forged = account.profile;
    --forged.boosts.groups[EngineBoost].elapsed;
    REQUIRE(!account.save(forged));

    PilotAccount resumed;
    REQUIRE(resumed.open(path, kind));
    resumed.equip(pilot, true);
    REQUIRE(pilot.boosts.groups == view.boosts.groups && pilot.shield == 1100 && pilot.generators.speedCm() == 4920);
    REQUIRE(resumed.request(input, ship, pilot, 0, 86400) && resumed.result == Result::Duplicate);
    REQUIRE(pilot.boosts.groups == view.boosts.groups && pilot.cargo == view.hold);
    REQUIRE(pilot.credits == 12345 && pilot.hunt.progress == 1 && resumed.profile.foundry.robots[0].credit == 1);
    REQUIRE(std::filesystem::remove(path));
}
}

int main()
{
    orders();
    combat();
    rocketViews();
    movement();
    persistence(ProfileKind::Offline);
    persistence(ProfileKind::Server);
    std::puts("Waymark resource boosts passed");
}
