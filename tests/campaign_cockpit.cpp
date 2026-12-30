#include "../Unreal/Source/Dorbit/CampaignCockpit.h"
#include "../Unreal/Source/Dorbit/GuestStore.h"
#include <cassert>
#include <fstream>
#include <iostream>

int main(int argc, char** argv)
{
    using namespace DorbitFlight;
    using Run = CampaignCockpit;
    if (argc != 2) return 1;
    std::ifstream in(argv[1]);
    std::string tag;
    int count = 0;
    if (!(in >> tag >> count) || tag != "MapOne1" || count != 166) return 1;
    std::vector<Collider> shapes(count);
    for (auto& c : shapes)
        if (!(in >> c.position.x >> c.position.y >> c.position.z >> c.extent.x >> c.extent.y >> c.extent.z >> c.radius))
            return 1;
    const Field map{shapes.data(),count};
    for (auto ending : {Campaign::Channel::Public,Campaign::Channel::Private})
    {
        int earned = 0, choices = 0;
        const auto path = ending == Campaign::Channel::Public ? "public.profile" : "private.profile";
        for (int part = 0; part < 3; ++part)
        {
            GuestStore save;
            PilotAccount guest;
            Run run;
            const auto mode = save.start(guest,path);
            if (mode != GuestStore::Mode::Writer || !run.begin(guest,ending,part))
            {
                std::cerr << "start mode " << int(mode) << " part " << part << " step " << int(guest.profile.campaign.step)
                    << " hull " << guest.profile.yard.active << " disk " << run.verified(guest) << std::endl;
                return 1;
            }
            if (part == 2)
            {
                assert(!run.begin(guest,ending == Campaign::Channel::Private ? Campaign::Channel::Public :
                    Campaign::Channel::Private,2));
                continue;
            }
            auto world = std::make_unique<SectorWorld>();
            world->seed(701);
            world->startPatrols(map);
            world->bind(0,1);
            auto& live = world->pilot(0);
            guest.equip(live,true);
            OfflineWingman wing;
            Ship ship{1};
            ship.life = live.life;
            ship.model = live.model;
            ship.speed = live.generators.speedCm();
            int batches = 0;
            while (earned < (part ? Campaign::Count : Run::Resume))
            {
                if (++batches > 400) { std::cerr << "batches" << std::endl; return 1; }
                const auto before = guest.profile.campaign;
                const auto revision = guest.profile.revision;
                const auto event = run.advance(map,*world,guest,wing,ship);
                if (event == Run::Event::Failed)
                {
                    std::cerr << earned << ": " << run.error << std::endl;
                    return 1;
                }
                if (event == Run::Event::Choice)
                {
                    assert(earned == 63 && Campaign::channel(ship) == ending && guest.scan.ticks >= 12);
                    ++choices;
                }
                if (event == Run::Event::Earned)
                {
                    ++earned;
                    assert(!ship.docked && !ship.rescue);
                    auto owner = world->view(0);
                    guest.describe(owner);
                    assert(owner.credits == guest.profile.credits && owner.revision == guest.profile.revision);
                    assert(owner.jobs.state.tracked < 0);
                    assert(owner.campaign.state == guest.profile.campaign);
                    assert(guest.profile.revision >= revision);
                    assert(guest.profile.campaign.step == earned);
                    assert(!Campaign::radio(before,guest.profile.campaign,false,false).empty());
                }
            }
            const auto revision = guest.profile.revision;
            if (!guest.settle(world->pilot(0),true) || !run.verified(guest) || guest.profile.revision != revision) return 1;
            std::cout << "part " << part << " stages " << earned << " batches " << batches << std::endl;
        }
        if (earned != 64 || choices != 1) return 1;
    }
}
