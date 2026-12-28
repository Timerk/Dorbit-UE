#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include <cassert>
#include <chrono>
#include <filesystem>

namespace
{
using namespace DorbitFlight;
using namespace FoundryBalance;
using Action = StationAction;
using Result = StationResult;

void plans()
{
    const Cargo raw{200, 200, 200};
    assert(maximumRefinable(raw, Emberglass) == 10 && maximumRefinable(raw, Jadesteel) == 10);
    assert(maximumRefinable(raw, Sunsteel) == 1);
    assert(RefiningPlan(raw, Sunsteel, 1).consumed == raw);
    assert(!RefiningPlan(raw, Sunsteel, UINT32_MAX).possible);
    assert(!RefiningPlan(raw, Sunsteel, 0).possible);
    assert(!maximumRefinable(raw, raw.size()));

    // Both branches can afford their Frostspar in isolation, but the
    // combined plan needs 50. Only the missing alloys should be made.
    Cargo mixed{40, 49, 60, 8, 7};
    const RefiningPlan shortPlan(mixed, Sunsteel, 1);
    assert(!shortPlan.possible && maximumRefinable(mixed, Sunsteel) == 0);
    assert((shortPlan.consumed == Cargo{40, 50, 60, 8, 7}));
    assert((shortPlan.intermediates == Cargo{0, 0, 0, 2, 3}));
    ++mixed[Frostspar];
    assert(maximumRefinable(mixed, Sunsteel) == 1);
    mixed[Emberglass] += 10;
    mixed[Jadesteel] += 10;
    assert(maximumRefinable(mixed, Sunsteel) == 2);
    assert((RefiningPlan(mixed, Sunsteel, 1).consumed == Cargo{0, 0, 0, 10, 10}));
    assert(RefiningPlan(mixed, Sunsteel, 2).consumed == mixed);
}

void transactions()
{
    StationProfile p;
    p.cargo = {200, 199, 200, 0, 0, 1, 2, 3};
    Ship away{1};
    away.x = 80000;
    StationVisit visit{false, true, 0.};
    auto apply = [&](Action action, const Cargo& order, std::uint32_t batches = 1)
    {
        const auto before = p;
        const auto result = applyStation(p, visit, away, action, p.revision + 1, batches, 0, order);
        if (result != Result::Ok) assert(!std::memcmp(&before, &p, sizeof(p)));
        assert(p.valid());
        return result;
    };
    const Cargo sun{0, 0, 0, 0, 0, 0, 1};
    visit.alive = false;
    assert(apply(Action::Refine, sun) == Result::Dead);
    assert(apply(Action::SellAmount, {1}) == Result::Dead);
    visit.alive = true;
    assert(apply(Action::Refine, {}) == Result::Invalid);
    assert(apply(Action::Refine, {0, 0, 0, 1, 1}) == Result::Invalid);
    assert(apply(Action::Refine, {0, 0, 0, UINT32_MAX}) == Result::Invalid);
    assert(apply(Action::Refine, {0, 0, 0, 10000}) == Result::Invalid);
    assert(apply(Action::Refine, {0, 0, 0, 9999}) == Result::NeedIngredients);
    assert(apply(Action::Refine, {0, 0, 0, 0, 0, 0, 0, 1}) == Result::NoRecipe);
    assert(apply(Action::Refine, sun) == Result::NeedIngredients);
    ++p.cargo[Frostspar];
    assert(apply(Action::Refine, sun) == Result::Ok && p.revision == 1);
    assert((p.cargo == Cargo{0, 0, 0, 0, 0, 1, 3, 3}));
    assert(apply(Action::SellAmount, {}) == Result::Invalid);
    assert(apply(Action::SellAmount, sun, 2) == Result::Invalid);
    assert(apply(Action::SellResource, {2}) == Result::Invalid);
    assert(apply(Action::SellResource, {1}) == Result::NeedCargo);
    assert(apply(Action::SellResource, {1, 1}) == Result::Invalid);
    assert(apply(Action::SellAll, {1}) == Result::Invalid);
    assert(apply(Action::SellAmount, {0, 0, 0, 0, 0, 0, UINT32_MAX}) == Result::NeedCargo);
    p.credits = ProfileLimit - 320;
    assert(apply(Action::SellResource, sun) == Result::WalletFull);
    assert(apply(Action::SellAmount, sun) == Result::Ok && p.credits == ProfileLimit);
    assert(p.cargo[Sunsteel] == 2 && apply(Action::SellAmount, sun) == Result::WalletFull);
    p.credits = 0;
    assert(apply(Action::SellResource, sun) == Result::Ok && p.credits == 640);
    assert(apply(Action::SellAll, {}) == Result::Ok && p.credits == 2760 && p.cargo == Cargo{});
    p.cargo = {40, 40, 40};
    assert(apply(Action::Refine, {0, 0, 0, 2}) == Result::Ok);
    assert(apply(Action::Refine, {0, 0, 0, 0, 2}) == Result::Ok);
    assert((p.cargo == Cargo{0, 0, 0, 2, 2}));
}

void persistence(ProfileKind kind)
{
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = "refine-" + std::to_string(id) + ".profile";
    Ship ship{1};
    SentinelPilot pilot;
    PilotAccount account;
    assert(account.open(path, kind, PilotStart::Automation));
    account.equip(pilot, true);
    pilot.cargo = {40, 50, 60, 8, 7, 0, 4};
    assert(account.settle(pilot));
    pilot.rounds -= 2;
    assert(account.settle(pilot));
    Input cmd;
    cmd.request = cmd.transaction = 1;
    cmd.action = std::uint32_t(Action::Refine);
    assert(!cmd.valid());
    cmd.manifest = {0, 0, 0, 1, 1};
    assert(!cmd.valid());
    cmd.manifest = {0, 0, 0, 0, 0, 0, 1};
    assert(cmd.valid() && account.request(cmd, ship, pilot, 0, 600));
    assert(account.result == Result::Ok && pilot.cargo[Sunsteel] == 5 && cargoUnits(pilot.cargo) == 5);
    PilotAccount resumed;
    assert(resumed.open(path, kind));
    resumed.equip(pilot, true);
    assert(resumed.profile.ammo == 9998 && pilot.cargo[Sunsteel] == 5);
    assert(resumed.request(cmd, ship, pilot, 0, 600) && resumed.result == Result::Duplicate);
    for (int i = 0; i < 6; ++i) assert(resumed.request({}, ship, pilot, 0, 600));
    cmd.request = cmd.transaction = 2;
    cmd.action = std::uint32_t(Action::SellAmount);
    cmd.manifest[Sunsteel] = 2;
    assert(cmd.valid() && resumed.request(cmd, ship, pilot, 0, 600));
    assert(resumed.result == Result::Ok && pilot.credits == 18640 && pilot.cargo[Sunsteel] == 3);
    PilotAccount retry;
    assert(retry.open(path, kind));
    retry.equip(pilot, true);
    assert(retry.request(cmd, ship, pilot, 0, 600) && retry.result == Result::Duplicate);
    assert(retry.profile.revision == 2 && pilot.credits == 18640 && pilot.cargo[Sunsteel] == 3);
    cmd.action = std::uint32_t(Action::SellResource);
    assert(!cmd.valid());
    cmd.manifest[Sunsteel] = 1;
    assert(cmd.valid());
    assert(std::filesystem::remove(path));
}
}

int main()
{
    plans();
    transactions();
    persistence(ProfileKind::Offline);
    persistence(ProfileKind::Server);
    std::puts("ship refining and cargo sales passed");
}
