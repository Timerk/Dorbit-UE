// Portable C++17 rules, independent of station action numbers and disk format.
#include "../Unreal/Source/Dorbit/Armory.h"
#include "../Unreal/Source/Dorbit/RepairKit.h"
#include "../Unreal/Source/Dorbit/Shipyard.h"
#include <cassert>
#include <cmath>
#include <cstring>

namespace
{
using namespace DorbitFlight;
using R = ShipyardResult;

// Only the station inventory fields consumed by these rules.
struct Inventory
{
    std::uint32_t credits = 0, owned = 1, fitted = 1, revision = 0;
    Cargo cargo{};
    Armory arms{};
    Research skills{};
    Foundry foundry{};
    RepairKit kit{};
    Generators generators{};
    LaserBay bay{};
    Shipment shipment{};
    ResourceBoosts boosts{};
    Shipyard yard{};
    Engineering::State engineering{};
    Utilities::State utilities{};
    Utilities::StoredControllers controllers{};
};

void accept(Inventory& p, R result)
{
    assert(result == R::Ok);
    ++p.revision;
    assert(validShipyard(p));
}

void roster()
{
    static_assert(ShipCatalog.size() == 12);
    static_assert(shipModel("pathfinder") == shipModel("liberator") && shipModel("liberator") == Waymark);
    static_assert(shipModel("unknown") == ShipCatalog.size());
    Inventory p;
    assert(validShipyard(p) && p.yard.active == Waymark && p.yard.owns(Waymark));
    assert(shipStats(p).hull == 116000 && shipHold(p) == 400 && shipStats(p).damage == 65.);
    assert(shipStats(p).generators.speed == 41 && shipStats(p).generators.shield == 1000);
    const auto initial = p;
    assert(buyShip(p, 8) == R::InsufficientCredits && buyShip(p, Waymark) == R::AlreadyOwned);
    assert(buyShip(p, 12) == R::Invalid && switchShip(p, UINT32_MAX) == R::Invalid);
    assert(switchShip(p, 8) == R::NotOwned && switchShip(p, Waymark) == R::AlreadyActive);
    assert(std::memcmp(&initial, &p, sizeof(p)) == 0);

    // ships_test.gd: buying a ship leaves the current fitting alone. Move
    // both starter items through every final slot and reject the next one.
    constexpr std::uint32_t prices[] = {0, 40000, 100000, 195000, 285000, 1500000,
        3000000, 4500000, 8000000, 8000000, 150000, 150000};
    accept(p, buyShip(p, 0));
    assert(p.credits == 0 && buyShip(p, 0) == R::AlreadyOwned);
    p.credits = 100000000;
    for (std::uint32_t i = 0; i < ShipCatalog.size(); ++i)
    {
        const auto& spec = ShipCatalog[i];
        assert(shipModel(spec.id) == i && spec.price == prices[i]);
        if (i == Waymark) continue;
        const auto before = p.credits;
        if (i) accept(p, buyShip(p, i));
        assert(p.credits == before - prices[i] && p.yard.active == Waymark && p.yard.owns(i));
        assert(buyShip(p, i) == R::AlreadyOwned && shipLoadout(p, i).empty());
        const auto preview = shipStats(p, i);
        assert(!preview.damage && !preview.lasers && !preview.generators.shield);
        assert(preview.hull == spec.hull && preview.hold == spec.cargo && preview.generators.speed == spec.speed);
        assert(preview.generators.boost == spec.speed + 42 && p.fitted == 1);
        accept(p, storeLaser(p, 0));
        accept(p, storeGenerator(p, 1));
        accept(p, switchShip(p, i));
        assert(p.credits == before - prices[i] && !p.fitted && shipHold(p) == spec.cargo);
        assert(fitLaser(p, 1, spec.lasers) == R::Invalid && fitGenerator(p, Generators::Ion, spec.generators) == R::Invalid);
        accept(p, fitLaser(p, 1, spec.lasers - 1));
        accept(p, fitGenerator(p, Generators::Ion, spec.generators - 1));
        assert(shipStats(p).damage == 65 && shipStats(p).generators.speed == spec.speed + 8);
        assert(fitLaser(p, 1, spec.lasers - 1) == R::SlotOccupied);
        assert(fitGenerator(p, Generators::Ion, spec.generators - 1) == R::SlotOccupied);
        accept(p, storeLaser(p, spec.lasers - 1));
        accept(p, storeGenerator(p, spec.generators - 1));
        accept(p, switchShip(p, Waymark));
        accept(p, fitLaser(p, 1, 0));
        accept(p, fitGenerator(p, Generators::Ion, 1));
    }
    assert(p.yard.owned == 4095 && p.credits == 100000000 - 25880000);
}

void parkedGear()
{
    Inventory p;
    p.credits = 8000000;
    p.revision = 100;
    p.owned = 2;
    p.bay.owned[2] = 14;
    p.generators.owned[Generators::VectorVI] = 14;
    p.generators.owned[Generators::WardFlux] = 1;
    p.kit.owned = {1, 1, 1};
    p.kit.model = p.kit.controller = 1;
    p.kit.enabled = 0;
    p.arms.owned = {1, 1};
    p.arms.fitted = 2;
    p.cargo[7] = 2;
    p.skills.levels = {5, 5, 5, 5, 0, 5, 0, 0, 5};
    accept(p, buyShip(p, 8));
    accept(p, switchShip(p, 8));
    assert(shipHold(p) == 1875 && shipStats(p).hull == 406000);
    assert(!p.arms.fitted && !p.kit.controller && !p.kit.model && p.kit.enabled && p.cargo == Cargo{});
    assert(!storedRack(p, 2) && storedRack(p, 1) == 1 && storedExtra(p, 1) == 1 && !storedExtra(p, 2));
    assert(!storedGenerator(p, Generators::Ion) && fitGenerator(p, Generators::Ion, 0) == R::NoStored);
    assert(storedLaser(p, 1) == 1 && storeLaser(p, 14) == R::EmptySlot);
    assert(storeGenerator(p, 14) == R::EmptySlot && fitLaser(p, 0, 0) == R::Invalid);
    assert(fitGenerator(p, Generators::Empty, 0) == R::Invalid && fitLaser(p, UINT32_MAX, 0) == R::Invalid);
    accept(p, fitLaser(p, 1, 14));
    assert(fitLaser(p, 1, 0) == R::NoStored);
    accept(p, fitGenerator(p, Generators::WardFlux, 14));
    for (std::uint32_t slot = 0; slot < 14; ++slot)
    {
        accept(p, fitLaser(p, 4, slot));
        accept(p, fitGenerator(p, Generators::VectorVI, slot));
    }
    p.cargo[0] = 1700;
    p.arms.fitted = 1;
    p.kit.model = 2;
    p.arms.rockets[0] = 12;
    const auto stats = shipStats(p);
    assert(stats.lasers == 15 && std::abs(stats.damage - (65 * 1.12 + 14 * 175 * 1.27)) < .00001);
    assert(stats.generators.speed == 170 && stats.generators.boost == 212);
    assert(stats.generators.shield == 4000 && std::abs(stats.generators.absorption - .82) < .00001);
    assert(stats.generators.regenBonus == .0625 && !canResetCargo(p));
    const auto before = p;
    accept(p, switchShip(p, Waymark));
    assert(p.arms.fitted == 2 && p.arms.rockets[0] == 12 && p.kit.model == 1 && p.kit.controller && !p.kit.enabled);
    assert(p.cargo[7] == 2 && !p.cargo[0] && !canResetCargo(p));
    assert(shipStats(p, 8).damage == stats.damage && !storedLaser(p, 4));
    assert(!storedGenerator(p, Generators::VectorVI) && !storedRack(p, 1) && !storedExtra(p, 1));
    accept(p, switchShip(p, 8));
    assert(p.cargo[0] == 1700 && p.fitted == 1 && p.arms.fitted == 1 && p.kit.model == 2);
    assert(std::memcmp(&p.yard, &before.yard, sizeof(p.yard)) == 0);
    assert(shipStats(p).damage == stats.damage && shipStats(p).generators.speed == stats.generators.speed);
}

void dispatch()
{
    Inventory p;
    p.revision = 10;
    p.foundry.lastUtc = 500;
    p.cargo = {400};
    p.shipment = {{400}, 10, 500, 1300};
    // A v10 Waymark's pending shipment and full hold migrate in place.
    p.yard = {};
    assert(validShipyard(p));
    accept(p, buyShip(p, 0));
    accept(p, switchShip(p, 0));
    assert(deliverShipment(p) && !deliverShipment(p) && validShipyard(p));
    assert(!p.cargo[0] && p.yard.parked[Waymark].cargo[0] == 800);
    p.shipment = {{100}, ++p.revision, 500, 700};
    p.yard.recipient = p.yard.active;
    p.cargo[1] = 100;
    accept(p, switchShip(p, Waymark));
    assert(deliverShipment(p) && validShipyard(p) && p.cargo[0] == 800);
    assert(p.yard.recipient == Waymark && cargoUnits(p.yard.parked[0].cargo) == 200);
    accept(p, switchShip(p, 0));
    assert(p.cargo[0] == 100 && p.cargo[1] == 100 && !canResetCargo(p));
    assert(!deliverShipment(p));
}

void malformed()
{
    Inventory p;
    accept(p, buyShip(p, 0));
    accept(p, switchShip(p, 0));
    auto reject = [&](auto corrupt)
    {
        auto bad = p;
        corrupt(bad);
        assert(!validShipyard(bad));
        assert(switchShip(bad, Waymark) == R::Invalid);
    };
    reject([](auto& b) { b.yard.owned |= 1u << 12; });
    reject([](auto& b) { b.yard.owned = 1; });
    reject([](auto& b) { b.yard.active = UINT32_MAX; });
    reject([](auto& b) { b.yard.recipient = 0; });
    reject([](auto& b) { b.revision = 1; });
    reject([](auto& b) { b.yard.parked[0].cargo[0] = 1; });
    reject([](auto& b) { b.yard.parked[2].lasers[0] = 1; });
    reject([](auto& b) { b.yard.parked[Waymark].cargo[0] = 801; });
    reject([](auto& b) { b.cargo = {UINT32_MAX, 5}; });
    reject([](auto& b) { b.fitted = 1; });
    p.revision = 50;
    reject([](auto& b) { b.bay.slots[0] = 1; b.fitted = 1; });
    reject([](auto& b) { b.generators.slots[0] = Generators::Ion; });
    reject([](auto& b) { b.yard.parked[Waymark].generators[0] = UINT32_MAX; });
    reject([](auto& b) { b.yard.parked[Waymark].lasers[4] = 1; ++b.owned; });
    reject([](auto& b) { b.yard.lasers[0] = 1; ++b.owned; b.fitted = 1; });
    reject([](auto& b) { b.yard.generators[0] = Generators::WardI; ++b.generators.owned[0]; });
    reject([](auto& b) { b.kit.owned = {1, 0, 1}; b.kit.model = b.kit.controller = 1; });
    reject([](auto& b) { b.arms.owned[0] = b.arms.fitted = b.yard.parked[Waymark].rack = 1; });
    reject([](auto& b) { b.kit.owned[0] = b.kit.model = b.yard.parked[Waymark].robot = 1; });
    reject([](auto& b) { b.yard.parked[Waymark].enabled = 2; });
    reject([](auto& b) { b.yard.parked[Waymark].controller = 2; });
    p.revision = ProfileLimit;
    assert(buyShip(p, 8) == R::Invalid && switchShip(p, Waymark) == R::Invalid);
}
}

int main()
{
    roster();
    parkedGear();
    dispatch();
    malformed();
}
