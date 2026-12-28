#include "../Unreal/Source/Dorbit/CampaignJourney.h"
#include <fstream>
#include <iostream>

int main(int argc, char** argv)
{
    using namespace DorbitFlight;
    if (argc != 2) return 1;
    std::ifstream in(argv[1]);
    std::string tag;
    int count = 0;
    if (!(in >> tag >> count) || tag != "MapOne1" || count != 166) return 1;
    std::vector<Collider> shapes(count);
    for (auto& c : shapes)
        if (!(in >> c.position.x >> c.position.y >> c.position.z >> c.extent.x >> c.extent.y >> c.extent.z >> c.radius))
            return 1;
    const Field map{shapes.data(), count};
    for (auto ending : {Campaign::Channel::Public, Campaign::Channel::Private})
    {
        const char* file = ending == Campaign::Channel::Public ? "public.profile" : "private.profile";
        std::string report;
        if (runCampaignJourney(map, file, ending, true, report)) return 1;
        for (bool returning : {false, true})
        {
            const auto ok = runCampaignJourney(map, file, ending, returning, report);
            std::cout << report << std::flush;
            if (!ok) return 1;
        }
        if (runCampaignJourney(map, file, ending, false, report) ||
            runCampaignJourney(map, file, ending, true, report)) return 1;
        PilotAccount reloaded;
        if (!reloaded.open(file, ProfileKind::Offline) || !reloaded.profile.campaign.complete() ||
            reloaded.profile.campaign.channel != ending) return 1;
    }
}
