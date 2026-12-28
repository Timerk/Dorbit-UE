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
    issued = {};
    assert(issued.Begin(false) && !issued.Observe(false) && issued.Stage == Stage::Unavailable);

    static_assert(std::string_view(Controls[F::Steer].action) == "steer");
    static_assert(std::string_view(Controls[F::Journal].action) == "field_journal");
    static_assert(index("survey_run") == 1 && index("first_contact") == 3 && index("beacon_parts") == 7);
    const auto intro = F::Lesson(0, false, false, false, false, false);
    assert(intro == (F::Bit(F::Steer) | F::Bit(F::Thrust) | F::Bit(F::Strafe)));
    guest.Teach(0, intro, F::Bit(F::Steer), 2.f);
    assert(guest.Showing == intro && guest.Remaining == 10.f);
    guest.Teach(0, intro, intro, .5f);
    assert(guest.Remaining == 1.f);
    guest.Teach(0, intro, 0, 1.f);
    guest.Teach(0, intro, 0, .1f);
    assert(!guest.Showing);
    const auto next = F::Lesson(1, false, false, false, false, false);
    guest.Teach(1, next, 0, 1.f);
    assert(guest.Showing && !guest.Practised && guest.Remaining == 11.f);
    guest.Teach(1, next, 0, 11.f);
    assert(!guest.Showing);
    const auto combat = index("heavier_resistance");
    assert(!F::Lesson(index("first_contact"), true, true, true, true, true));
    assert(!F::Lesson(combat, false, true, true, false, true));
    assert(!F::Lesson(combat, true, false, false, false, false));
    assert(F::Lesson(combat, true, false, true, false, false) == F::Bit(F::Load));
    assert(F::Lesson(combat, true, false, true, true, false) == F::Bit(F::Fire));
    assert(F::Lesson(combat, true, true, false, false, false) == F::Bit(F::Rocket));
    assert(F::Lesson(combat, true, false, false, false, true) == F::Bit(F::Evade));
    assert(F::Lesson(index("dead_air"), false, false, false, false, false) == F::Bit(F::Cruise));
    assert(F::Lesson(index("thread_the_eye"), false, false, false, false, false) == F::Bit(F::Journal));
    assert(!F::Lesson(Count, true, true, true, true, true));
}
