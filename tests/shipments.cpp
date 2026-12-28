#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include <chrono>
#include <cstdlib>
#include <filesystem>

namespace
{
using namespace DorbitFlight;
using Action = StationAction;
using Result = StationResult;
#define REQUIRE(x) do { if (!(x)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #x); std::exit(1); } } while (false)

void orders()
{
    StationProfile p;
    REQUIRE(p.foundry.advance(100));
    auto apply = [&](Action action, const Cargo& order = {})
    {
        auto before = p;
        const auto result = applyStation(p, {}, {}, action, p.revision + 1, 1, 100, order);
        if (result != Result::Ok) REQUIRE(!std::memcmp(&before, &p, sizeof(p)));
        REQUIRE(p.valid());
        return result;
    };
    REQUIRE(apply(Action::Dispatch) == Result::NoManifest);
    REQUIRE(apply(Action::Dispatch, {UINT32_MAX, 5}) == Result::NeedStock);
    REQUIRE(apply(Action::Dispatch, {1, 400}) == Result::NoSpace);
    REQUIRE(apply(Action::FinishShipment) == Result::NoShipment);
    REQUIRE(apply(Action::Express, {1}) == Result::InsufficientCredits);
    p.foundry.enabled[FoundryBalance::Solar] = 0;
    REQUIRE(apply(Action::Dispatch, {1}) == Result::NoTransport);
    p.foundry.enabled[FoundryBalance::Solar] = 1;
    p.credits = 350000;
    Cargo mixed{1,1,1,1,1,1,1,1};
    p.foundry.stock = mixed;
    REQUIRE(apply(Action::Express, mixed) == Result::Ok);
    REQUIRE(p.credits == 225000 && p.cargo == mixed && !p.shipment.sequence && p.foundry.stock == Cargo{});
    REQUIRE(apply(Action::SellAll) == Result::Ok && p.credits == 226470 && !cargoUnits(p.cargo));
    p.foundry.stock[1] = 1200;
    p.skills.levels[std::size_t(Skill::Compression)] = 5;
    REQUIRE(apply(Action::Dispatch, {0, 500}) == Result::Ok);
    REQUIRE(p.shipment.arrival == 1100 && p.foundry.stock[1] == 700);
    const auto pending = p.shipment;
    REQUIRE(!Shipment{}.deliveredUnits(pending) && !pending.deliveredUnits(p.shipment));
    REQUIRE(apply(Action::Dispatch, {1}) == Result::InTransit);
    REQUIRE(apply(Action::ResetSkills) == Result::InTransit);
    REQUIRE(apply(Action::FinishShipment) == Result::Ok && p.credits == 101470 && p.cargo[1] == 500);
    REQUIRE(pending.deliveredUnits(p.shipment) == 500);
    REQUIRE(apply(Action::ResetSkills) == Result::HoldFull);
    REQUIRE(apply(Action::SellAll) == Result::Ok && apply(Action::ResetSkills) == Result::Ok);
    REQUIRE(p.credits == 11470 && p.skills.hold() == 400);
    REQUIRE(apply(Action::Dispatch, {0, 1}) == Result::Ok && p.shipment.arrival == 160);
    REQUIRE(pending.deliveredUnits(p.shipment) == 500); // New order in the next snapshot.
    REQUIRE(apply(Action::FinishShipment) == Result::InsufficientCredits);
}

void timedDelivery(const std::string& path, ProfileKind kind)
{
    PilotAccount account;
    REQUIRE(account.open(path, kind, PilotStart::Automation));
    Ship ship{1};
    SentinelPilot pilot;
    account.equip(pilot, true);
    Input cmd;
    cmd.request = cmd.transaction = 1;
    cmd.manifest = {200, 200};
    REQUIRE(!cmd.valid());
    cmd.action = std::uint32_t(Action::Dispatch);
    REQUIRE(cmd.valid() && account.request(cmd, ship, pilot, 0, 500));
    REQUIRE(account.result == Result::Ok && !cargoUnits(pilot.cargo));
    const auto& job = account.profile.shipment;
    REQUIRE(job.manifest == cmd.manifest && job.departure == 500 && job.arrival == 1300);
    ProfileFile file{path.c_str(), kind};
    auto changed = account.profile;
    changed.shipment = {};
    REQUIRE(file.commit(account.profile, changed) == Result::Invalid);
    changed = account.profile;
    changed.shipment.manifest = {400};
    REQUIRE(file.commit(account.profile, changed) == Result::Invalid);
    REQUIRE(account.request({}, ship, pilot, 0, 1299) && job.sequence == 1);

    // Reconnect, fill the hold with loot and spend ammo just before delivery.
    PilotAccount rejoined;
    REQUIRE(rejoined.open(path, kind));
    rejoined.equip(pilot, true);
    Cargo box{400};
    REQUIRE(collectCargo(pilot.cargo, box) == 400 && rejoined.settle(pilot));
    pilot.rounds -= 2;
    REQUIRE(rejoined.settle(pilot));
    REQUIRE(rejoined.request({}, ship, pilot, 0, 1300));
    REQUIRE(!rejoined.profile.shipment.sequence && cargoUnits(pilot.cargo) == 800);
    REQUIRE(job.deliveredUnits(rejoined.profile.shipment) == 400);
    REQUIRE(pilot.cargo[0] == 600 && pilot.cargo[1] == 200);
    REQUIRE(rejoined.request(cmd, ship, pilot, 0, 1301) && rejoined.result == Result::Duplicate);
    StationProfile disk;
    REQUIRE(file.load(disk) == Result::Ok && disk.ammo == 9998 && disk.revision == 1);
    REQUIRE(!disk.shipment.sequence && disk.cargo == pilot.cargo);
    REQUIRE(file.transact(disk, {}, {}, Action::SellAll, 2) == Result::Ok && disk.credits == 28000);
    REQUIRE(std::filesystem::remove(path));
}
}

int main()
{
    orders();
    auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    for (auto kind : {ProfileKind::Offline, ProfileKind::Server})
        timedDelivery("shipment-" + std::to_string(id), kind);
    std::puts("shipment rules passed");
}
