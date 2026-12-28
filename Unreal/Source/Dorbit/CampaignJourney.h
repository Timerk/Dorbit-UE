#pragma once

#include "CampaignGuide.h"
#include "FlightAutopilot.h"
#include "OfflineWingman.h"
#include "PilotAccount.h"
#include <memory>

namespace DorbitFlight
{
// A fixed-step guest pilot. All decisions use the same local ship and owner
// snapshot as the cockpit. Only the normal authority may mutate the world.
class CampaignJourney
{
    using Action = StationAction;
    FlightAutopilot route;
    int waypoint = -1;
    unsigned nextOrder = 0;
    bool abovePatrol = false;

    static Input aim(const Ship& ship, Vector delta)
    {
        Input cmd;
        cmd.life = ship.life;
        cmd.yaw = float(std::atan2(delta.y, delta.x) / Radians);
        cmd.pitch = float(clamp(std::atan2(delta.z, std::hypot(delta.x, delta.y)) / Radians, PitchLimit));
        return cmd;
    }

    Input fly(const Ship& ship, Field field, int key, Vector point, double range)
    {
        if (key != waypoint || !route.enabled())
        {
            waypoint = key;
            route.start(ship, key, false, range);
        }
        return route.command(ship, field, key, point);
    }

    Input fight(const Ship& ship, const EncounterView& view, Field field, std::string_view kind)
    {
        const ContactView* target = nullptr;
        Vector delta{};
        for (const auto& unit : view.contacts)
        {
            if (!unit.available() || ContactCatalog[unsigned(unit.species)].model != kind) continue;
            // Fight the survey patrol away from the two Overlords.
            if (unit.species == Species::Ravager && unit.id != 3) continue;
            const auto offset = Vector{unit.position.x, unit.position.y, unit.position.z} - ship.position();
            if (!target || offset.squared() < delta.squared())
            {
                target = &unit;
                delta = offset;
            }
        }
        if (!target) return aim(ship, {});
        const auto distance = FlightPath::length(delta);
        if (distance > 34000. || SectorRoutes::protectedArea(ship.map, ship.position()) ||
            !clearSegment(field, ship.position(), ship.position() + delta))
            return fly(ship, field, 100 + int(target->id), ship.position() + delta, 29000.);

        route.cancel();
        auto cmd = aim(ship, delta);
        cmd.fire = 1;
        cmd.target = target->id;
        cmd.encounter = target->life;
        cmd.pulse = view.pulse[1] >= unsigned(view.lasers) ? 2 : 0;
        const unsigned rocket = view.rockets[2] ? 2 : 0;
        if (!view.singleCooldown && view.rockets[rocket] && distance < 30900. && !ship.braking && !ship.cruising)
        {
            cmd.press = view.handledPress + 1;
            cmd.weapon = rocket + 1;
            cmd.rocketTarget = target->id;
            cmd.rocketLife = target->life;
        }
        // Stay just inside Pulse range. Back away before a pursuing ship
        // reaches its guns and step out of a telegraphed attack.
        const auto separation = distance - .35 * ship.velocity().dot(FlightPath::unit(delta));
        cmd.forward = separation < 29000. ? -1 : separation > 30300. ? 1 : 0;
        cmd.boost = distance < 28300.;
        if (target->phase == LancePhase::Locked || target->incoming || target->phase == LancePhase::Charging)
        {
            if (target->species == Species::Overlord) cmd.up = 1;
            else cmd.right = 1;
            cmd.evade = target->warning == 1;
        }
        return cmd;
    }

public:
    Input command(const Ship& ship, const EncounterView& view, Field mapOne, Campaign::Channel ending)
    {
        using Type = Campaign::Type;
        const auto& story = view.campaign;
        const auto* mission = story.state.current();
        auto idle = aim(ship, rotate(ship, {1, 0, 0}));
        if (ship.rescue || !mission) return idle;
        const auto order = [&](Action action, unsigned batches = 1)
        {
            auto cmd = idle;
            if (story.tick < nextOrder) return cmd;
            nextOrder = story.tick + 8;
            cmd.action = unsigned(action);
            cmd.request = view.handled + 1;
            cmd.transaction = view.revision + 1;
            cmd.batches = batches;
            if (action == Action::Dispatch) cmd.manifest[0] = 1;
            return cmd;
        };
        const auto field = sectorField(ship.map, mapOne);
        const auto step = story.state.step;
        if (ship.docked) return order(Action(Launch));
        if (step >= Campaign::index("first_contact") && view.pulse[1] < 100 && view.credits >= 1000)
            return order(Action::BuyPulseIII, 10);
        if (step >= Campaign::index("dry_dock") && view.rockets[2] < 5 && view.credits >= 50000)
            return order(Action::BuyKiteIII);

        // Before leaving M1, fill the starter slots and repeat the Heavy
        // hunt to pay for Watchpost, twelve Terns and eight Vector engines.
        constexpr auto watchpost = shipModel("defcom");
        const auto& hull = ShipCatalog[ship.model];
        if (step == Campaign::index("ore_tax") && !ship.map &&
            (ship.model == Waymark || ship.speed < 5000 || view.lasers < int(hull.lasers)))
        {
            if (ship.model == Waymark && view.lasers == int(hull.lasers) &&
                view.generators.slots.back() != Generators::Empty && !view.yard.owns(watchpost) && view.credits < 300000)
            {
                if (!Hunts::find(view, Species::Heavy)) return order(Action(unsigned(Action::AcceptOffer) + 2));
                if (!view.rockets[2] && view.credits > 50000) return order(Action::BuyKiteIII);
                return fight(ship, view, field, "Heavy");
            }
            if ((ship.position() - Outpost01).squared() > OutpostRadius * OutpostRadius)
                return fly(ship, field, 50, Outpost01, 5000.);
            if (ship.velocity().squared() > 800. * 800. || ship.locked) return idle;
            if (view.pilotHull < hull.hull) return order(Action(Repair));
            if (view.lasers < int(hull.lasers)) return order(view.stored ? Action::FitTern : Action::BuyTern);
            const auto profile = ownerProfile(view);
            const auto loadout = shipLoadout(profile, ship.model);
            for (unsigned i = 0; i < hull.generators; ++i)
                if (loadout.generators[i] == Generators::Empty)
                    return order(storedGenerator(profile, Generators::VectorI) ?
                        slotAction(false, i, false, Generators::VectorI) :
                        Action(unsigned(Action::BuyGenerator) + Generators::VectorI));
            const auto action = view.yard.owns(watchpost) ? Action::SwitchShip : Action::BuyShip;
            return order(Action(unsigned(action) + watchpost));
        }
        const auto destination = Campaign::destination(*mission);
        // Climb clear of the gate patrol on the approach to North Ear.
        if (step == Campaign::index("snow_line"))
        {
            if (ship.map != 3) abovePatrol = false;
            else if (!abovePatrol)
            {
                if (ship.z < 110000.)
                    return fly(ship, field, 60, {-55000., 0., 130000.}, 2000.);
                abovePatrol = true;
            }
        }
        if (destination >= 0 && destination != int(ship.map))
        {
            const auto& gate = *SectorRoutes::firstHop(ship.map, unsigned(destination));
            if (SectorRoutes::nearby(ship.map, ship.position()) == &gate)
                return ship.jumpCooldown ? idle : order(Action::Jump, gate.destination + 1);
            return fly(ship, field, int(gate.destination), gate.position, 2000.);
        }
        switch (mission->type)
        {
        case Type::Contract: return order(Action(unsigned(Action::AcceptOffer) + 7)); // Ravagers
        case Type::Research: return order(Action::Learn);
        case Type::LabUpgrade: return order(step == Campaign::index("industry_online") ? Action::Instant :
            Action(unsigned(Action::Build) + FoundryBalance::CinderCollector));
        case Type::LabShip: return order(Action::Dispatch);
        case Type::Deliver:
            if (view.hold[0] >= mission->required)
            {
                if ((ship.position() - Outpost01).squared() > OutpostRadius * OutpostRadius)
                    return fly(ship, field, 50, Outpost01, 5000.);
                if (ship.velocity().squared() > 800. * 800. || ship.locked) return idle;
                if (view.pilotHull < hull.hull) return order(Action(Repair));
                return order(Action::DeliverStory);
            }
            [[fallthrough]];
        case Type::Collect:
            for (const auto& unit : view.contacts)
                if (unit.loot)
                    return fly(ship, field, 200 + int(unit.id), {unit.drop.x, unit.drop.y, unit.drop.z}, 400.);
            return fight(ship, view, field, "Scout");
        case Type::Kill: return fight(ship, view, field, mission->kind);
        default: break;
        }
        const auto goal = Campaign::marker(view, ship);
        const auto& site = mission->site;
        const auto offset = goal.position - ship.position();
        if (site.drift && offset.squared() < 26000. * 26000.)
        {
            const auto future = Campaign::site(story.state, int(ship.map), story.tick + 60.).position;
            const auto lead = future - ship.position();
            auto cmd = aim(ship, lead);
            cmd.forward = rotate(ship, {1, 0, 0}).dot(lead) > FlightPath::length(ship.velocity());
            return cmd;
        }
        if (site.speed && offset.squared() < 14000. * 14000.)
        {
            auto cmd = aim(ship, offset);
            cmd.forward = 1;
            cmd.boost = 1;
            return cmd;
        }
        if ((site.align || site.choice) && offset.squared() < goal.radius * goal.radius)
        {
            const auto point = site.choice && ending == Campaign::Channel::Public ?
                Campaign::ReturnGate : Campaign::Hubs[ship.map];
            return aim(ship, Campaign::flightPoint(point) - ship.position());
        }
        return fly(ship, field, 1000 + step * 10 + story.state.progress,
            goal.position, site.drift ? 200. : std::fmin(2000., .6 * goal.radius));
    }
};

inline bool runCampaignJourney(Field mapOne, const std::string& path, Campaign::Channel ending,
    bool returning, std::string& report)
{
    using std::to_string;
    constexpr int resume = Campaign::index("night_shift");
    const int first = returning ? resume : 0, last = returning ? Campaign::Count : resume;
    report = ending == Campaign::Channel::Public ? "Public" : "Private";
    report += returning ? " returning\n" : " fresh\n";
    auto world = std::make_unique<SectorWorld>();
    PilotAccount account;
    Ship ships[Capacity]{{1}};
    auto& ship = ships[0];
    auto fail = [&](const char* reason)
    {
        report += std::string(reason) + " step=" + to_string(account.profile.campaign.step) +
            " progress=" + to_string(account.profile.campaign.progress) + " tick=" + to_string(account.flightTick) +
            " result=" + to_string(unsigned(account.result)) + " map=" + to_string(ship.map) +
            " pos=" + to_string(ship.x) + "," + to_string(ship.y) + "," + to_string(ship.z) + "\n";
        return false;
    };
    const ProfileFile store{path.c_str(), ProfileKind::Offline};
    StationProfile disk;
    if (!mapOne.shapes || mapOne.count != 166 ||
        (ending != Campaign::Channel::Public && ending != Campaign::Channel::Private) ||
        store.load(disk) != (returning ? StationResult::Ok : StationResult::Missing) ||
        !account.open(path, ProfileKind::Offline, PilotStart::Standard) ||
        account.profile.campaign != Campaign::State{std::uint8_t(first)} ||
        (returning ? account.profile.yard.active != shipModel("defcom") : account.profile.credits != 0))
        return fail("open");
    world->seed(701);
    world->startPatrols(mapOne);
    world->bind(0, 1);
    account.equip(world->pilot(0), true);
    ship.life = world->pilot(0).life;
    ship.model = world->pilot(0).model;
    ship.speed = world->pilot(0).generators.speedCm();
    OfflineWingman escort;
    CampaignJourney pilot;
    unsigned rescues = 0, jumps = 0;
    for (int step = first; step < last; ++step)
    {
        const auto start = world->campaignTick();
        while (account.profile.campaign.step == step)
        {
            if (world->campaignTick() - start > 44000 || world->campaignTick() > 360000) return fail("timeout");
            auto view = world->view(0);
            account.describe(view);
            Input commands[Capacity]{pilot.command(ship, view, mapOne, ending)};
            const auto& cmd = commands[0];
            if (!cmd.valid(view.contactCount(ship.map))) return fail("invalid input");
            if (!account.request(cmd, ship, world->pilot(0), 0, PilotAccount::now(), &world->gates))
                return fail("request");
            if (cmd.action && account.result != StationResult::Ok)
            {
                report += "action=" + to_string(cmd.action) + " ";
                return fail("rejected");
            }
            jumps += cmd.action == unsigned(StationAction::Jump);
            const auto rescue = ship.rescue;
            escort.advance(*world, ships, commands, mapOne);
            rescues += !rescue && ship.rescue;
            account.progress(ship, world->pilot(0), world->campaignTick());
            if (!account.settle(world->pilot(0))) return fail("save");
        }
        const auto& profile = account.profile;
        auto owner = world->view(0);
        account.describe(owner);
        if (profile.campaign.step != step + 1 || !validOwner(owner, ship) || !validRoster(owner, ship.map) ||
            store.load(disk) != StationResult::Ok || disk.campaign != profile.campaign ||
            disk.credits != profile.credits || disk.points != profile.points) return fail("checkpoint");
        report += to_string(step + 1) + " " + Campaign::Steps[step].id + " tick=" + to_string(world->campaignTick()) +
            " credits=" + to_string(profile.credits) + " points=" + to_string(profile.points) +
            " ship=" + ShipCatalog[ship.model].name + " kills=" + to_string(owner.kills) +
            " rescues=" + to_string(rescues) + " jumps=" + to_string(jumps) + "\n";
    }
    if (!account.settle(world->pilot(0), true) || store.load(disk) != StationResult::Ok ||
        std::memcmp(&disk, &account.profile, sizeof(disk)) ||
        disk.campaign.channel != (returning ? ending : Campaign::Channel::Unset)) return fail("restart");
    if (returning)
    {
        const auto debrief = Campaign::radio({}, disk.campaign, true, false);
        if (debrief.find(ending == Campaign::Channel::Public ? "roll call" : "laughing") == std::string::npos)
            return fail("debrief");
    }
    return true;
}
}
