#pragma once

#include "CampaignJourney.h"

namespace DorbitFlight
{
// A presentation boundary is a pause in the same live offline authority.
// No profile imports, inventory grants, position changes or chapter skips.
struct CampaignCockpit
{
    enum class Event { Ticking, Choice, Earned, Failed };
    static constexpr int Resume = Campaign::index("night_shift");
    static constexpr int Batch = 1800;
    CampaignJourney pilot;
    Campaign::Channel ending = Campaign::Channel::Unset;
    unsigned stageStart = 0;
    bool witnessed = false;
    const char* error = "";

    bool verified(PilotAccount& guest) const
    {
        StationProfile disk;
        return !guest.path.empty() && guest.kind == ProfileKind::Offline &&
            ProfileFile{guest.path.c_str(),guest.kind}.load(disk) == StationResult::Ok &&
            !std::memcmp(&disk,&guest.profile,sizeof(disk));
    }

    bool begin(PilotAccount& guest, Campaign::Channel channel, int part)
    {
        ending = channel;
        const auto& p = guest.profile;
        if (!verified(guest) || (channel != Campaign::Channel::Public && channel != Campaign::Channel::Private))
            return false;
        if (part == 0) return p.campaign == Campaign::State{} && !p.credits && !p.revision && p.yard.active == Waymark;
        if (part == 1) return p.campaign == Campaign::State{Resume} && p.yard.active == shipModel("defcom");
        return part == 2 && p.campaign.complete() && p.campaign.channel == ending;
    }

    Event advance(Field mapOne, SectorWorld& world, PilotAccount& guest, OfflineWingman& escort, Ship& ship)
    {
        const auto fail = [&](const char* reason) { error = reason; return Event::Failed; };
        const auto step = guest.profile.campaign.step;
        if (step >= Campaign::Count || !mapOne.shapes || mapOne.count != 166) return fail("stage");
        for (int i = 0; i < Batch; ++i)
        {
            if (world.campaignTick()-stageStart > 44000 || world.campaignTick() > 360000) return fail("timeout");
            auto view = world.view(0);
            guest.describe(view);
            Ship ships[Capacity]{ship};
            Input commands[Capacity]{pilot.command(ship,view,mapOne,ending)};
            const auto& cmd = commands[0];
            if (!cmd.valid(view.contactCount(ship.map))) return fail("command");
            if (!guest.request(cmd,ships[0],world.pilot(0),0,PilotAccount::now(),&world.gates) ||
                (cmd.action && guest.result != StationResult::Ok)) return fail("order");
            escort.advance(world,ships,commands,mapOne);
            ship = ships[0];
            guest.progress(ship,world.pilot(0),world.campaignTick());
            if (!guest.settle(world.pilot(0))) return fail("save");
            if (guest.profile.campaign.step != step)
            {
                auto owner = world.view(0);
                guest.describe(owner);
                if (guest.profile.campaign.step != step+1 || !validOwner(owner,ship) ||
                    !validRoster(owner,ship.map) || !verified(guest)) return fail("checkpoint");
                if (guest.profile.campaign.complete() && (!witnessed || guest.profile.campaign.channel != ending))
                    return fail("ending");
                stageStart = world.campaignTick();
                return Event::Earned;
            }
            if (!witnessed && Campaign::Steps[step].site.choice && guest.scan.ticks >= 12 &&
                guest.scan.channel == ending && Campaign::channel(ship) == ending)
            {
                witnessed = true;
                return Event::Choice;
            }
        }
        return Event::Ticking;
    }
};
}
