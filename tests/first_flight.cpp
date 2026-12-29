// Keep assertions and the state transitions they exercise in optimized test builds.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../Unreal/Source/Dorbit/FirstFlight.h"
#include <cassert>

int main()
{
    using F = FFirstFlight;
    using Stage = F::EStage;
    using namespace DorbitFlight::Campaign;
    F guest;
    assert(!guest.InConsole() && guest.Begin(false));
    assert(guest.InConsole() && !guest.Observe(true) && guest.Stage == Stage::Ready);
    assert(!guest.Begin(true)); // Returning from F7 while browsing services.
    guest.Stage = Stage::Departing;
    assert(!guest.Observe(true) && guest.Stage == Stage::Ready); // rejected launch
    assert(guest.Observe(false) && !guest.InConsole()); // launched via services
    assert(!guest.Begin(false) && !guest.Observe(true)); // later docking stays in services
    F issued;
    assert(!issued.Begin(true) && issued.Stage == Stage::Ready);
    assert(issued.CanTrade(true, true, false, false));
    assert(!issued.CanTrade(false, true, false, false));
    assert(!issued.CanTrade(true, false, false, false));
    assert(!issued.CanTrade(true, true, true, false));
    assert(!issued.CanTrade(true, true, false, true));
    issued.Row = 5;
    // A trade acknowledgement does not launch or reset the selected row.
    assert(!issued.Observe(true) && issued.Row == 5 && issued.InConsole());
    assert(issued.CanTrade(true, true, false, false));
    issued.Stage = Stage::Departing;
    assert(!issued.CanTrade(true, true, false, false));
    issued = {};
    assert(issued.Begin(false) && !issued.Observe(false) && issued.Stage == Stage::Unavailable);

    static_assert(std::string_view(Controls[F::Steer].action) == "steer");
    static_assert(std::string_view(Controls[F::Journal].action) == "field_journal");
    static_assert(index("survey_run") == 1 && index("first_contact") == 3 && index("beacon_parts") == 7);
    F::Opportunity now;
    const auto intro = F::Lesson(0, now);
    assert(intro == (F::Bit(F::Steer) | F::Bit(F::Thrust) | F::Bit(F::Strafe)));
    guest.Teach(0, intro, F::Bit(F::Steer), 2.f);
    assert(guest.Showing == intro && guest.Remaining == 10.f);
    guest.Teach(0, intro, intro, .5f);
    assert(guest.Remaining == 1.f);
    guest.Teach(0, intro, 0, 1.f);
    guest.Teach(0, intro, 0, .1f);
    assert(!guest.Showing);
    const auto next = F::Lesson(1, now);
    assert(next == F::Bit(F::Map));
    guest.Teach(1, next, 0, 1.f);
    assert(guest.Showing && !guest.Practised && guest.Remaining == 11.f);
    guest.Teach(1, next, 0, 11.f);
    assert(!guest.Showing);
    now.Plotted = true;
    const auto route = F::Lesson(1, now);
    assert(route == F::Bit(F::Course));
    guest.Teach(1, route, 0, .1f);
    assert(guest.Showing == route && !guest.Practised);
    now.Guided = true;
    assert(!F::Lesson(1, now) && !F::Lesson(index("dead_air"), now));
    guest.Teach(1, 0, 0, 1.f);
    now.Guided = false;
    guest.Teach(1, route, 0, 1.f);
    assert(!guest.Showing); // Stopping autopilot does not restart this lesson.
    now.Sector = 1;
    assert(!F::Lesson(1, now) && !F::Lesson(index("ring_scan"), now));
    now.Sector = 0;
    assert(F::Lesson(index("ring_scan"), now) == (F::Bit(F::Layout) | F::Bit(F::Climb)));
    assert(F::Lesson(index("dead_air"), now) == F::Bit(F::Cruise));
    now.CruiseReady = false;
    assert(!F::Lesson(index("dead_air"), now));
    assert(F::Lesson(index("thread_the_eye"), now) == F::Bit(F::Journal));

    const auto combat = index("heavier_resistance");
    now.Single = now.CanEvade = now.Rack = true;
    assert(!F::Lesson(combat, now));
    now.Locked = true;
    assert(!F::Lesson(index("first_contact"), now));
    assert(F::Lesson(combat, now) == F::Bit(F::Load));
    guest.Teach(combat, F::Lesson(combat, now), 0, .2f);
    now.Loaded = true;
    assert(F::Lesson(combat, now) == F::Bit(F::Fire));
    guest.Teach(combat, F::Lesson(combat, now), 0, .2f);
    assert(!guest.Showing); // Loading and firing are the same lesson.
    int laterHunts = 0, intercepts = 0;
    for (int step = combat + 1; step < Count; ++step)
    {
        const auto& mission = Steps[step];
        if (mission.type != Type::Kill && !mission.site.intercept) continue;
        now.Sector = mission.map < 0 ? 0 : mission.map;
        assert(F::Lesson(step, now) == F::Bit(F::Fire));
        if (mission.site.intercept) ++intercepts;
        else ++laterHunts;
    }
    assert(laterHunts && intercepts);
    now.Rack = now.Loaded = false;
    assert(F::Lesson(combat, now) == F::Bit(F::Rocket));
    now.Single = false;
    assert(F::Lesson(combat, now) == F::Bit(F::Evade));
    now.CanEvade = false;
    assert(!F::Lesson(combat, now));
    assert(!F::Lesson(Count, now) && !F::Lesson(-1, now));
}
