#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include <cassert>
#include <cmath>

using namespace DorbitFlight;
using S = StationResult;

int main()
{
    StationProfile profile;
    profile.credits = 1540000;
    auto buy = [&](unsigned code, S expected)
    {
        const auto revision = profile.revision;
        assert(applyStation(profile, {}, {}, StationAction(code), revision + 1) == expected);
        assert(profile.revision == revision + (expected == S::Ok) && profile.valid());
    };
    buy(224, S::RewardLaser);
    buy(221, S::Ok);
    buy(222, S::Ok);
    buy(223, S::Ok);
    assert(profile.credits == 0 && profile.bay.installed() == 1);
    buy(226, S::SlotOccupied);
    buy(231, S::Ok);
    buy(236, S::NoStoredLaser);
    buy(237, S::Ok);
    buy(243, S::Ok);
    buy(3, S::SlotsFull);
    const auto& bay = profile.bay;
    assert(bay.installed() == 4 && bay.count(1) == 1);
    assert(std::abs(bay.damage(0) - 476.25) < .001);
    assert(std::abs(bay.damage(12) - (476.25 + .12 * 450.)) < .001);
    Ship away{1};
    away.x = 30000;
    assert(applyStation(profile, {}, away, StationAction::StoreLaser, 7) == S::OutOfService);
    PilotAccount account;
    account.profile = profile;
    account.profile.skills.levels[8] = 5;
    SentinelRules fight;
    fight.bind(0, 1);
    auto& pilot = fight.pilots[0];
    account.equip(pilot, true);
    SentinelInput sample[Capacity]{};
    sample[0] = {1, fight.enemies[0].position - Vector{18000,0,0}, {1,0,0}, true, fight.enemies[0].life, 0};
    sample[0].target = 1;
    sample[0].pulse = 1;
    auto step = [&]() { fight.step(sample, [](Vector, Vector) { return true; }); };
    pilot.pulse[0] = 3;
    step();
    assert(pilot.volley == Volley::Ammo && pilot.pulse[0] == 3 && !pilot.shots);
    pilot.pulse[0] = 4;
    step();
    assert(pilot.volley == Volley::Fired && !pilot.pulse[0] && pilot.shots == 1);
    assert(std::abs(fight.enemies[0].hull - (4000. - 530.25 * 2. * .2)) < .001);
    for (unsigned i = 0; i < 4; ++i) buy(245 + i, S::Ok);
    assert(!profile.bay.installed() && !profile.fitted && profile.owned == 1);
    account.profile = profile;
    account.equip(pilot);
    pilot.reload = 0;
    pilot.pulse[0] = 4;
    step();
    assert(pilot.volley == Volley::Unfitted && pilot.pulse[0] == 4 && pilot.shots == 1);
    buy(245, S::EmptySlot);
    buy(3, S::Ok);
    assert(profile.bay.slots[0] == 1 && profile.fitted == 1);
    account.profile = profile;
    account.equip(pilot);
    pilot.pulse[0] = 0;
    step();
    assert(pilot.volley == Volley::Ammo && !pilot.pulse[0] && pilot.shots == 1);
    buy(244, S::NoStoredLaser);
    ++profile.bay.owned[3];
    ++profile.revision;
    buy(244, S::Ok);
    assert(profile.bay.damage(0) == 265.);
    profile.bay.slots[2] = 6;
    assert(!profile.valid());
    profile.bay.slots[2] = 5;
    assert(!profile.valid());
}
