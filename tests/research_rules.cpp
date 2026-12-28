// Headless gameplay checks for the research.gd and station_actions.gd rules.
#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include <cstdio>
#include <cstdlib>

namespace
{
using namespace DorbitFlight;
using R = ResearchResult;

void require(bool passed, const char* text, int line)
{
    if (passed) return;
    std::fprintf(stderr, "research_rules.cpp:%d failed: %s\n", line, text);
    std::exit(1);
}
#define REQUIRE(expr) require((expr), #expr, __LINE__)

void learning()
{
    Research skills;
    FoundryStock ore{};
    std::uint32_t points = 0;
    REQUIRE(skills.valid() && !skills.spent() && skills.price() == 100000);
    REQUIRE(skills.learn(11, points, ore) == R::Unknown);
    REQUIRE(skills.learn(0, points, ore) == R::NeedPoint);
    REQUIRE(skills.learn(1, points, ore) == R::Locked);
    points = 44;
    ore[3] = 50;
    ore[4] = 49;
    REQUIRE(skills.learn(5, points, ore) == R::NeedStock);
    REQUIRE(points == 44 && !skills.spent() && ore[4] == 49);
    ore.fill(10000);
    for (auto i : {0, 1, 2, 3, 4, 5})
    {
        for (int n = 0; n < 5; ++n) REQUIRE(skills.learn(i, points, ore) == R::Ok);
        REQUIRE(skills.learn(i, points, ore) == R::MaxLevel && skills.valid());
    }
    REQUIRE(skills.learn(8, points, ore) == R::Full && skills.spent() == 30 && points == 14);
    REQUIRE(ore[3] == 9100 && ore[4] == 9100 && ore[6] == 9010 && ore[7] == 9958);
    REQUIRE(skills.hull() == 216000 && Generators{}.stats(skills.bonus(Skill::Capacitors)).shield == 1250 && skills.hold() == 500);
    REQUIRE(skills.bonus(Skill::Harmonics) == 12 && skills.bonus(Skill::Repairs) == 30);
    std::uint32_t wallet = 99999;
    REQUIRE(skills.reset(points, wallet, {}) == R::Expensive);
    wallet = 100000;
    REQUIRE(skills.reset(points, wallet, {401}) == R::HoldFull);
    REQUIRE(skills.spent() == 30 && wallet == 100000 && points == 14);
    REQUIRE(skills.reset(points, wallet, {400}) == R::Ok);
    REQUIRE(!wallet && points == 44 && ore[3] == 9100 && skills.price() == 200000 && !skills.spent());
    REQUIRE(skills.reset(points, wallet, {}) == R::Empty);
    skills.resets = 14;
    REQUIRE(skills.price() == 1638400000u);
    skills.resets = 64;
    skills.levels[8] = 5;
    wallet = ProfileLimit;
    points = 999999;
    REQUIRE(skills.price() == ProfileLimit && skills.reset(points, wallet, {}) == R::Ok);
    REQUIRE(!wallet && skills.resets == 64 && points == 1000000);
    skills.levels[1] = 1;
    REQUIRE(!skills.valid());
    skills.levels[0] = 6;
    REQUIRE(!skills.valid());
}

void combat()
{
    PilotAccount account;
    SentinelRules fight;
    fight.bind(0, 1);
    auto& pilot = fight.pilots[0];
    auto& skills = account.profile.skills;
    skills.levels = {0,0,0,0,0,5,5,5,5,5,5};
    REQUIRE(skills.valid());
    account.equip(pilot, true);
    REQUIRE(pilot.rockets.accuracyBonus == .10 && pilot.rockets.damageBonus == .15);
    SentinelInput sample[Capacity]{};
    sample[0] = {1, fight.enemies[0].position - Vector{18000,0,0}, {1,0,0}, true, fight.enemies[0].life, 0};
    sample[0].target = 1;
    auto step = [&]() { fight.step(sample, [](Vector, Vector) { return true; }); };
    step();
    REQUIRE(std::abs(fight.enemies[0].hull - (4000. - 65. * 1.12 * .2)) < .0001);
    fight.enemies[0].hull = 1;
    pilot.reload = 0;
    step();
    REQUIRE(pilot.kills == 1 && pilot.share == 1875 && pilot.credits == 1875);
    fight.boxes[0].cargo = {10,10,10,10,10};
    sample[0].position = fight.boxes[0].position;
    for (int i = 0; i < 12; ++i) step();
    REQUIRE((pilot.cargo == Cargo{12,12,12,12,12}));
    pilot.cargo = {499};
    fight.boxes[0] = {sample[0].position, {10}, 60};
    for (int i = 0; i < 12; ++i) step();
    REQUIRE(cargoUnits(pilot.cargo) == 500 && cargoUnits(fight.boxes[0].cargo) == 9);
}

void defense()
{
    PilotAccount account;
    SentinelRules fight;
    fight.bind(0, 1);
    auto& pilot = fight.pilots[0];
    account.profile.skills.levels = {5, 5, 5, 5, 5};
    account.equip(pilot, true);
    SentinelInput sample[Capacity]{};
    sample[0].id = 1;
    sample[0].position = {410000, 0, 0};
    auto step = [&]() { fight.step(sample, [](Vector, Vector) { return true; }); };
    step();
    const double damage = 216000. * (.01 + .005 / 120.) / 60.;
    REQUIRE(std::abs(pilot.hull - (216000. - .48 * damage)) < .0001);
    REQUIRE(std::abs(pilot.shield - (1250. - .52 * damage)) < .0001);
    sample[0].position = {};
    for (int i = 0; i < 380; ++i) step();
    REQUIRE(pilot.shield == 1250.);
    sample[0].position = {410000, 0, 0};
    pilot.hull = 1;
    step();
    REQUIRE(pilot.respawn == 180 && !pilot.hull);
    for (int i = 0; i < 180; ++i) step();
    REQUIRE(!pilot.respawn && pilot.hull == 216000. && pilot.shield == 1250.);
}

void durableReset()
{
    const char* path = "temporary-research.profile";
    StationProfile initial;
    initial.skills.levels[5] = 1;
    initial.credits = 200000;
    initial.points = 3;
    initial.cargo[0] = 401;
    ProfileFile file{path, ProfileKind::Server};
    REQUIRE(file.create(initial) == StationResult::Ok);
    PilotAccount account;
    SentinelPilot pilot;
    Ship ship{1};
    REQUIRE(account.open(path, ProfileKind::Server));
    account.equip(pilot, true);
    Input action;
    action.action = std::uint32_t(StationAction::ResetSkills);
    action.request = action.transaction = 1;
    REQUIRE(account.request(action, ship, pilot, 0, 600));
    REQUIRE(account.result == StationResult::HoldFull && pilot.credits == 200000);
    StationProfile disk;
    REQUIRE(file.load(disk) == StationResult::Ok && !disk.revision && disk.skills.spent() == 1);
    account.wait = 0;
    action.action = std::uint32_t(StationAction::SellAll);
    ++action.request;
    REQUIRE(account.request(action, ship, pilot, 0, 600) && account.result == StationResult::Ok);
    account.wait = 0;
    action.action = std::uint32_t(StationAction::ResetSkills);
    ++action.request;
    ++action.transaction;
    REQUIRE(account.request(action, ship, pilot, 0, 600) && account.result == StationResult::Ok);
    PilotAccount reopened;
    REQUIRE(reopened.open(path, ProfileKind::Server));
    reopened.equip(pilot, true);
    REQUIRE(reopened.request(action, ship, pilot, 0, 600) && reopened.result == StationResult::Duplicate);
    REQUIRE(file.load(disk) == StationResult::Ok && disk.revision == 2 && disk.credits == 104010);
    REQUIRE(disk.points == 4 && !disk.skills.spent() && disk.skills.resets == 1);
    REQUIRE(std::remove(path) == 0);
}

void training()
{
    PilotAccount authority;
    SentinelPilot pilot;
    Ship ship{1};
    REQUIRE(authority.open("", ProfileKind::Server, PilotStart::Automation));
    authority.profile.points = 2;
    authority.equip(pilot, true);
    REQUIRE(authority.request({}, ship, pilot, 0, 600));
    authority.production.stock[3] = authority.production.stock[4] = 50;
    Input study;
    study.action = std::uint32_t(StationAction::Learn);
    study.request = study.transaction = 1;
    REQUIRE(authority.request(study, ship, pilot, 0, 600));
    REQUIRE(authority.result == StationResult::Ok && pilot.points == 1 && pilot.skills.spent() == 1);
    REQUIRE(pilot.hull == 116000 && pilot.skills.hull() == 121000);
    REQUIRE(!authority.profile.foundry.stock[3] && !authority.profile.foundry.stock[4]);
    authority.wait = 0;
    ++study.request;
    REQUIRE(authority.request(study, ship, pilot, 0, 600));
    REQUIRE(authority.result == StationResult::Duplicate && pilot.points == 1);
    SentinelPilot joined;
    authority.equip(joined, true);
    REQUIRE(joined.hull == 121000 && joined.skills.spent() == 1);
    authority.wait = 0;
    Input repair;
    repair.action = Repair;
    repair.request = 3;
    repair.transaction = 2;
    REQUIRE(authority.request(repair, ship, pilot, 0, 600));
    REQUIRE(authority.result == StationResult::Ok && pilot.hull == 121000 && pilot.credits == 17999);
}
}

int main()
{
    learning();
    combat();
    defense();
    durableReset();
    training();
}
