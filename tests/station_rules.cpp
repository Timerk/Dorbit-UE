// Standalone C++17 smoke test. Run in a writable build directory.
#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#endif

namespace
{
using namespace DorbitFlight;
using Action = StationAction;
using Result = StationResult;
namespace fs = std::filesystem;

void require(bool passed, const char* expression, int line)
{
    if (passed) return;
    std::fprintf(stderr, "station_rules.cpp:%d failed: %s\n", line, expression);
    std::exit(1);
}
#define REQUIRE(expression) require((expression), #expression, __LINE__)

void gates()
{
    StationVisit visit;
    Ship ship;
    REQUIRE(visit.canLaunch() && !visit.canDock(ship));
    visit.alive = false;
    REQUIRE(!visit.canLaunch() && !visit.canService(ship));
    visit.docked = false;
    REQUIRE(!visit.canDock(ship));
    visit.alive = true;
    REQUIRE(!visit.canLaunch() && visit.canDock(ship));
    ship.x = 16500;
    ship.y = -3800;
    ship.z = -800;
    ship.vy = 800;
    REQUIRE(visit.canDock(ship));
    visit.secondsSinceHit = 4.999;
    REQUIRE(!visit.canDock(ship));
    visit.secondsSinceHit = 5;
    ship.vx = 1;
    REQUIRE(!visit.canDock(ship));
    ship.vx = 0;
    ship.z += 1;
    REQUIRE(!visit.canDock(ship));

    StationProfile profile;
    profile.credits = TernPrice;
    REQUIRE(applyStation(profile, visit, ship, Action::BuyTern, 1) == Result::Ok);
    REQUIRE(applyStation(profile, visit, ship, Action::FitTern, 2) == Result::OutOfService);
    ship.x = std::numeric_limits<float>::quiet_NaN();
    REQUIRE(!visit.canDock(ship));
    visit.alive = false;
    for (auto action : {Action::BuyTern, Action::BuyPulse, Action::SellAll, Action::FitTern})
        REQUIRE(applyStation(profile, visit, ship, action, 2) == Result::Dead);
    REQUIRE(profile.revision == 1 && profile.fitted == 1);
}

void economy()
{
    StationProfile profile;
    REQUIRE(profile.valid() && profile.ammo == 10000 && !profile.credits && !profile.revision);
    REQUIRE(profile.fitted == 1 && profile.owned == 1 && cargoUnits(profile.cargo) == 0);
    int rolls = 0;
    const auto mixed = rollSentinel([&](auto low, auto high) { return rolls++ % 2 ? high : low; });
    REQUIRE((rolls == 5 && mixed == Cargo{10, 10, 4, 4, 1}));
    REQUIRE(cargoUnits(SentinelMin) == 23 && cargoValue(SentinelMin) == 700);
    REQUIRE(cargoUnits(SentinelMax) == 38 && cargoValue(SentinelMax) == 1240);
    Cargo hold{397}, box = SentinelMin;
    REQUIRE(collectCargo(hold, box) == 3 && hold[4] == 1 && hold[3] == 2);
    REQUIRE(collectCargo(hold, box) == 0 && cargoUnits(box) == 20);
    REQUIRE(cargoValue(box) == 380);
    auto apply = [&](Action action) { return applyStation(profile, {}, {}, action, profile.revision + 1); };
    REQUIRE(apply(Action::SellAll) == Result::Empty);
    REQUIRE(apply(Action::BuyTern) == Result::InsufficientCredits);
    REQUIRE(apply(Action::FitTern) == Result::NoStoredLaser);
    REQUIRE(apply(Action(999)) == Result::Invalid && profile.revision == 0);
    StationProfile bulk;
    bulk.credits = ProfileLimit;
    auto order = [&](Action action, std::uint32_t batches)
    {
        return applyStation(bulk, {}, {}, action, bulk.revision + 1, batches);
    };
    REQUIRE(order(Action::BuyPulse, 0) == Result::Invalid && order(Action::BuyPulse, 10001) == Result::Invalid);
    REQUIRE(order(Action::BuyRookH, 10000) == Result::InsufficientCredits && !bulk.revision);
    REQUIRE(order(Action::BuyPulse, 10000) == Result::Ok && bulk.ammo == 1010000);
    REQUIRE(order(Action::BuyKiteII, 10000) == Result::Ok && bulk.arms.rockets[1] == 1000000);
    REQUIRE(bulk.credits == ProfileLimit - 500100000);
    bulk.arms.pulse[0] = ProfileLimit - 150;
    REQUIRE(order(Action::BuyPulseII, 2) == Result::AmmoFull && bulk.credits == ProfileLimit - 500100000);
    REQUIRE(apply(Action::BuyRackI) == Result::InsufficientCredits);
    REQUIRE(apply(Action::FitRackI) == Result::MissingRack);
    profile.credits = 2000000;
    REQUIRE(apply(Action::BuyRackI) == Result::Ok && apply(Action::FitRackI) == Result::Ok);
    REQUIRE(apply(Action::FitRackI) == Result::RackFitted && profile.arms.capacity() == 3);
    REQUIRE(apply(Action::BuyRackII) == Result::Ok && apply(Action::FitRackII) == Result::SlotOccupied);
    REQUIRE(apply(Action::StoreRack) == Result::Ok && !profile.arms.capacity());
    REQUIRE(apply(Action::StoreRack) == Result::EmptySlot && apply(Action::FitRackII) == Result::Ok);
    REQUIRE(profile.arms.capacity() == 5 && !profile.credits && profile.valid());
    profile.credits = ProfileLimit;
    profile.cargo = SentinelMin;
    REQUIRE(apply(Action::SellAll) == Result::WalletFull && profile.cargo == SentinelMin);
    profile.ammo = ProfileLimit - 99;
    REQUIRE(apply(Action::BuyPulse) == Result::AmmoFull && profile.credits == ProfileLimit);
    profile.ammo = 0;
    REQUIRE(apply(Action::BuyPulse) == Result::Ok && profile.ammo == 100);
    REQUIRE(profile.credits == ProfileLimit - 10);
    for (int i = 0; i < 3; ++i)
    {
        REQUIRE(apply(Action::BuyTern) == Result::Ok);
        REQUIRE(apply(Action::FitTern) == Result::Ok);
    }
    REQUIRE(apply(Action::FitTern) == Result::SlotsFull && profile.fitted == 4);
    profile.revision = ProfileLimit;
    REQUIRE(apply(Action::BuyTern) == Result::OutOfSequence);
    profile.cargo = {UINT32_MAX, 2};
    REQUIRE(!profile.valid());
}

void rollback(const ProfileFile& file, StationProfile& profile)
{
    const auto old = profile;
    // Let reads and staging succeed, then fail replacement or writing the temp.
#ifdef _WIN32
    HANDLE lock = CreateFileW(fs::u8path(file.path).c_str(), GENERIC_READ, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    REQUIRE(lock != INVALID_HANDLE_VALUE);
#else
    struct rlimit limit{};
    REQUIRE(getrlimit(RLIMIT_FSIZE, &limit) == 0);
    const auto previous = std::signal(SIGXFSZ, SIG_IGN);
    const struct rlimit shortened{1, limit.rlim_max};
    REQUIRE(setrlimit(RLIMIT_FSIZE, &shortened) == 0);
#endif
    const auto result = file.transact(profile, {}, {}, Action::BuyTern, 2);
#ifdef _WIN32
    REQUIRE(CloseHandle(lock) != 0);
#else
    REQUIRE(setrlimit(RLIMIT_FSIZE, &limit) == 0);
    std::signal(SIGXFSZ, previous);
#endif
    REQUIRE(result == Result::IoError && std::memcmp(&profile, &old, sizeof(old)) == 0);
    StationProfile disk;
    REQUIRE(file.load(disk) == Result::Ok && std::memcmp(&disk, &old, sizeof(old)) == 0);
}

void journey(const ProfileFile& file)
{
    StationProfile current;
    current.credits = 7800; // A known test balance, plus 1500 for a solo kill and 700 for its box.
    REQUIRE(file.load(current) == Result::Missing && current.credits == 7800);
    REQUIRE(file.create(current) == Result::Ok);
    REQUIRE(file.create({}) == Result::Stale);
    auto hunt = current;
    hunt.ammo -= 93;
    hunt.credits += 1500;
    Cargo box = SentinelMin;
    REQUIRE(collectCargo(hunt.cargo, box) == 23);
    REQUIRE(file.commit(current, hunt) == Result::Ok);
    StationProfile restarted;
    REQUIRE(file.load(restarted) == Result::Ok && restarted.cargo == SentinelMin);
    REQUIRE(restarted.ammo == 9907 && restarted.credits == 9300);
    REQUIRE(file.transact(current, {}, {}, Action::SellAll, 0) == Result::Invalid);
    REQUIRE(file.transact(current, {}, {}, Action::BuyTern, 1) == Result::InsufficientCredits);
    REQUIRE(file.transact(current, {}, {}, Action::BuyTern, 2) == Result::OutOfSequence);
    REQUIRE(file.transact(current, {}, {}, Action::SellAll, 1) == Result::Ok);
    REQUIRE(current.credits == 10000 && cargoUnits(current.cargo) == 0);
    REQUIRE(file.transact(restarted, {}, {}, Action::SellAll, 1) == Result::Stale);
    rollback(file, current);
    REQUIRE(file.transact(current, {}, {}, Action::BuyTern, 2) == Result::Ok);
    // The client disconnects before receiving the receipt.
    REQUIRE(file.load(restarted) == Result::Ok);
    REQUIRE(restarted.credits == 0 && restarted.owned == 2 && restarted.fitted == 1);
    REQUIRE(file.transact(restarted, {}, {}, Action::BuyTern, 2) == Result::Duplicate);
    REQUIRE(file.transact(restarted, {}, {}, Action::SellAll, 1) == Result::Duplicate);
    REQUIRE(file.transact(restarted, {}, {}, Action::FitTern, 3) == Result::Ok);
    REQUIRE(file.load(current) == Result::Ok && current.revision == 3);
    REQUIRE(current.fitted == 2 && current.fitted * TernDamage == 130);
    REQUIRE(current.ammo == 9907 && current.credits == 0 && current.owned == 2);
    REQUIRE(file.commit(current, hunt) == Result::Invalid);
    const ProfileFile other{file.path, file.kind == ProfileKind::Server ? ProfileKind::Offline : ProfileKind::Server};
    StationProfile foreign;
    REQUIRE(other.load(foreign) == Result::WrongKind && foreign.revision == 0);
    REQUIRE(other.create({}) == Result::WrongKind);
    REQUIRE(other.commit(current, hunt) == Result::WrongKind);
    REQUIRE(file.load(current) == Result::Ok && current.revision == 3);
}

void migrate(const ProfileFile& file)
{
    // Exact 56-byte v1 fixture, kept separate from Record to catch layout changes.
    std::uint32_t fields[] = {0x50524244, 1, std::uint32_t(file.kind),
        8200, 9910, 2, 2, 2, 10, 7, 5, 2, 2, 0};
    fields[13] = StationStorage::digestBytes(reinterpret_cast<const unsigned char*>(fields), 52);
    auto write = [&]()
    {
        std::ofstream out(fs::u8path(file.path), std::ios::binary);
        out.write(reinterpret_cast<const char*>(fields), sizeof(fields));
        out.close();
        REQUIRE(out.good());
    };
    write();
    StationProfile profile;
    REQUIRE(file.load(profile) == Result::Ok && profile.credits == 8200 && profile.ammo == 9910);
    REQUIRE(!profile.points && !profile.hunt.run && profile.fitted == 2 && cargoUnits(profile.cargo) == 26);
    REQUIRE(fs::file_size(file.path) == 56);
    REQUIRE(file.transact(profile, {}, {}, Action::AcceptHunt, 3) == Result::Ok);
    REQUIRE(fs::file_size(file.path) == 436);
    REQUIRE(profile.arms.rockets == StarterRockets);
    REQUIRE(file.load(profile) == Result::Ok && profile.hunt.run == 3 && profile.hunt.required == 2);
    ++fields[5];
    write();
    REQUIRE(file.load(profile) == Result::Corrupt && profile.hunt.run == 3);
    std::uint32_t v2[] = {0x50524244, 2, std::uint32_t(file.kind),
        7600, 9920, 2, 2, 4, 10, 7, 5, 2, 2, 4, 1, 2, 4500, 2, 17, 0};
    v2[19] = StationStorage::digestBytes(reinterpret_cast<const unsigned char*>(v2), 76);
    std::ofstream out(fs::u8path(file.path), std::ios::binary);
    out.write(reinterpret_cast<const char*>(v2), sizeof(v2));
    out.close();
    REQUIRE(out.good() && file.load(profile) == Result::Ok);
    REQUIRE(profile.points == 17 && profile.hunt.progress == 1 && profile.arms.rockets == StarterRockets);
    REQUIRE(file.transact(profile, {}, {}, Action::BuyPulseIII, 5) == Result::Ok);
    REQUIRE(file.load(profile) == Result::Ok && profile.arms.pulse[1] == 100 && profile.credits == 7500);
    REQUIRE(profile.points == 17 && profile.arms.rockets == StarterRockets);

    // Rebuild a v3 record ending at the fitted launcher, including its
    // checksum. Decoding must preserve the older armory and hunt.
    StationStorage::Record earlier{};
    earlier.version = 3;
    earlier.kind = file.kind;
    earlier.profile = profile;
    const auto* bytes = reinterpret_cast<const unsigned char*>(&earlier);
    const auto sum = StationStorage::digestBytes(bytes, 124);
    out.open(fs::u8path(file.path), std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes), 124);
    out.write(reinterpret_cast<const char*>(&sum), sizeof(sum));
    out.close();
    REQUIRE(out.good() && file.load(profile) == Result::Ok);
    REQUIRE(!profile.foundry.started() && profile.arms.pulse[1] == 100 && profile.hunt.progress == 1);
    PilotAccount legacy;
    REQUIRE(legacy.open(file.path, file.kind));
    SentinelPilot pilot;
    legacy.equip(pilot, true);
    Ship ship{1};
    REQUIRE(legacy.request({}, ship, pilot, 0, 800));
    REQUIRE(file.load(profile) == Result::Ok && profile.foundry.lastUtc == 800);
    REQUIRE(profile.revision == 5 && profile.hunt.progress == 1 && profile.arms.pulse[1] == 100);
    REQUIRE(fs::file_size(file.path) == sizeof(StationStorage::Record));
    earlier.version = 4;
    REQUIRE(earlier.profile.foundry.advance(800));
    earlier.profile.foundry.stock[3] = 50;
    earlier.profile.foundry.stock[4] = 50;
    const auto v4Sum = StationStorage::digestBytes(bytes, 284);
    out.open(fs::u8path(file.path), std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes), 284);
    out.write(reinterpret_cast<const char*>(&v4Sum), sizeof(v4Sum));
    out.close();
    REQUIRE(out.good() && file.load(profile) == Result::Ok);
    REQUIRE(profile.points == 17 && !profile.skills.spent() && profile.foundry.lastUtc == 800);
    REQUIRE(file.transact(profile, {}, {}, Action::Learn, 6) == Result::Ok);
    REQUIRE(file.load(profile) == Result::Ok && profile.points == 16 && profile.skills.hull() == 121000.);
    REQUIRE(!profile.foundry.stock[3] && !profile.foundry.stock[4] && profile.hunt.progress == 1);

    earlier.version = 5;
    earlier.profile = profile;
    const auto v5Sum = StationStorage::digestBytes(bytes, 296);
    out.open(fs::u8path(file.path), std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes), 296);
    out.write(reinterpret_cast<const char*>(&v5Sum), sizeof(v5Sum));
    out.close();
    REQUIRE(out.good() && file.load(profile) == Result::Ok);
    REQUIRE(!profile.kit.model && profile.kit.enabled && profile.skills.hull() == 121000.);
    REQUIRE(profile.revision == 6 && profile.points == 16);
    earlier.version = 6;
    earlier.profile = profile;
    earlier.profile.kit.owned[0] = earlier.profile.kit.model = 1;
    const auto v6Sum = StationStorage::digestBytes(bytes, 320);
    out.open(fs::u8path(file.path), std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes), 320);
    out.write(reinterpret_cast<const char*>(&v6Sum), sizeof(v6Sum));
    out.close();
    REQUIRE(out.good() && file.load(profile) == Result::Ok);
    REQUIRE(profile.kit.model == 1 && profile.generators.valid(0) && profile.skills.hull() == 121000.);
    earlier.version = 7;
    earlier.profile = profile;
    earlier.profile.generators.owned[Generators::VectorI] = 1;
    earlier.profile.generators.slots[2] = Generators::VectorI;
    const auto v7Sum = StationStorage::digestBytes(bytes, 400);
    out.open(fs::u8path(file.path), std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes), 400);
    out.write(reinterpret_cast<const char*>(&v7Sum), sizeof(v7Sum));
    out.close();
    REQUIRE(out.good() && file.load(profile) == Result::Ok);
    REQUIRE(profile.generators.stats().speed == 43 && profile.bay.count(1) == 2);
    REQUIRE(profile.bay.slots[0] == 1 && profile.bay.slots[1] == 1 && !profile.bay.slots[2]);
}

void productionOrders()
{
    StationProfile profile;
    profile.credits = 10000;
    auto order = [&](Action action, std::uint32_t module)
    {
        const auto choice = Action(std::uint32_t(action) + module);
        REQUIRE(applyStation(profile, {}, {}, choice, profile.revision + 1, 1, 600) == Result::Ok);
    };
    auto& lab = profile.foundry;
    order(Action::Build, 0);
    REQUIRE(lab.finish[0] == 720 && profile.credits == 9500);
    order(Action::CancelBuild, 0);
    REQUIRE(!lab.finish[0] && lab.level[0] == 1 && profile.credits == 9500);
    order(Action::Instant, 0);
    REQUIRE(lab.level[0] == 2 && profile.credits == 8500);
    order(Action::Build, 11);
    order(Action::Rush, 11);
    REQUIRE(!lab.finish[11] && lab.level[11] == 2 && profile.credits == 7500);
    REQUIRE(lab.stock[0] == 1080);
    order(Action::Disable, 11);
    REQUIRE(!lab.enabled[11]);
    order(Action::Enable, 11);
    REQUIRE(lab.enabled[11] && profile.revision == 7);
}

void contracts()
{
    StationProfile profile;
    auto apply = [&](Action action) { return applyStation(profile, {}, {}, action, profile.revision + 1); };
    REQUIRE(apply(Action::AcceptHunt) == Result::Ok && profile.hunt.run == 1);
    REQUIRE(apply(Action::AcceptHunt) == Result::HuntActive);
    REQUIRE(apply(Action::AbandonHunt) == Result::Ok && !profile.hunt.run && !profile.credits);
    REQUIRE(apply(Action::AbandonHunt) == Result::NoHunt);
    REQUIRE(apply(Action::AcceptHunt) == Result::Ok && profile.hunt.run == 3);
    REQUIRE(applyStation(profile, {}, {}, Action::AbandonHunt, 2) == Result::Duplicate && profile.hunt.run == 3);
    profile.hunt.progress = 2;
    profile.credits = ProfileLimit;
    profile.points = 999999;
    REQUIRE(apply(Action::BuyPulse) == Result::Ok && profile.hunt.run == 3);
    REQUIRE(apply(Action::BuyTern) == Result::Ok && !profile.hunt.run);
    REQUIRE(profile.credits == ProfileLimit - 5510 && profile.points == 1000000);
    REQUIRE(apply(Action::BuyPulse) == Result::Ok && profile.credits == ProfileLimit - 5520);
}

void corruption(const ProfileFile& file)
{
    StationStorage::Record data{};
    data.kind = file.kind;
    data.checksum = data.digest();
    auto reject = [&](size_t bytes, bool extra = false)
    {
        std::ofstream out(fs::u8path(file.path), std::ios::binary);
        out.write(reinterpret_cast<const char*>(&data), std::streamsize(bytes));
        if (extra) out.put('x');
        out.close();
        REQUIRE(out.good());
        StationProfile profile;
        profile.credits = 77;
        REQUIRE(file.load(profile) == Result::Corrupt && profile.credits == 77);
        REQUIRE(file.create({}) == Result::Corrupt);
        REQUIRE(file.commit(profile, {}) == Result::Corrupt);
    };
    reject(0);
    reject(sizeof(data) - 1);
    reject(sizeof(data), true);
    ++data.profile.ammo;
    reject(sizeof(data));
    ++data.version;
    data.checksum = data.digest();
    reject(sizeof(data));
    --data.version;
    data.profile.fitted = 2;
    data.checksum = data.digest();
    reject(sizeof(data));
}
}

int main()
{
    gates();
    economy();
    productionOrders();
    contracts();
    const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = "station-test-" + std::to_string(unique);
    REQUIRE(fs::create_directory(dir));
    const auto offline = dir + "/guest-\xc3\xa9.profile", server = dir + "/server.profile";
    journey({offline.c_str(), ProfileKind::Offline});
    journey({server.c_str(), ProfileKind::Server});
    migrate({server.c_str(), ProfileKind::Server});
    corruption({server.c_str(), ProfileKind::Server});
    StationProfile guest;
    REQUIRE((ProfileFile{offline.c_str(), ProfileKind::Offline}.load(guest) == Result::Ok));
    REQUIRE(guest.fitted == 2 && guest.revision == 3);
    REQUIRE(fs::remove(fs::u8path(offline)) && fs::remove(server));
    REQUIRE(fs::remove(dir)); // Also checks for leaked staging files.
    std::puts("station rules passed");
}
