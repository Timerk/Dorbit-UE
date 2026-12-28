#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../Unreal/Source/Dorbit/FlightAlienDrive.h"
#include "../Unreal/Source/Dorbit/FlightRemoteDrive.h"
#include <algorithm>
#include <cassert>
#include <cmath>

using namespace DorbitFlight;

static void contactMounts()
{
    static_assert(std::size(AlienDrive::Drives) == 21);
    static_assert(std::size(ContactCatalog) == 23);
    for (unsigned i = 0; i < std::size(ContactCatalog); ++i)
    {
        const auto& rig = AlienDrive::forModel(Species(i));
        assert(rig.color != 0 && rig.reach >= 6 && rig.reach <= 18);
        assert(rig.ports[0].radius > 0);
        bool finished = false;
        for (const auto& port : rig.ports)
        {
            if (port.radius == 0)
            {
                finished = true;
                continue;
            }
            assert(!finished && port.x < 0 && port.radius > 0);
            assert(std::isfinite(port.x) && std::isfinite(port.y) && std::isfinite(port.z));
            assert(std::isfinite(port.radius * ContactCatalog[i].scale * rig.reach));
        }
        // Open hulls need a contact surface inside the shield on every axis.
        const auto& shield = rig.shield;
        const auto& hull = rig.hull;
        assert(std::min({shield.x, shield.y, shield.z}) > 0);
        assert(std::max({shield.x, shield.y, shield.z}) < 1000);
        if (hull.x || hull.y || hull.z)
        {
            assert(hull.x > 0 && hull.x < shield.x);
            assert(hull.y > 0 && hull.y < shield.y);
            assert(hull.z > 0 && hull.z < shield.z);
        }
    }
    assert(&AlienDrive::forModel(Species::ShieldDrone) == &AlienDrive::forModel(Species::Skirmisher));
    assert(&AlienDrive::forModel(Species::Harbinger) == &AlienDrive::forModel(Species::Overlord));
}

static void wingmanDrive()
{
    Ship ship{};
    const auto near = [](float a, float b) { return std::fabs(a - b) < .00001f; };
    assert(!remoteThrottle(ship, 4000, 1, .1f));
    ship.id = 1;
    assert(!remoteThrottle(ship, 0, 0, .1f));
    for (unsigned speed : {4100u, 5400u, 8200u, 10000u})
    {
        ship.speed = speed;
        assert(near(remoteThrottle(ship, speed, 0, .1f), .46f));
        assert(near(remoteThrottle(ship, speed * .5, 0, .1f), .23f));
        assert(near(remoteThrottle(ship, speed * 3., 0, .1f), .46f));
    }
    ship.boost = 1;
    assert(near(remoteThrottle(ship, 8800, 0, .1f), 1));
    assert(near(remoteThrottle(ship, -550, 0, .1f), .5f));
    assert(!remoteThrottle(ship, -1000, 0, .1f));
    ship.docked = 1;
    assert(!remoteThrottle(ship, 5500, 1, .02f));
    ship.docked = 0;
    ship.rescue = 88;
    assert(!remoteThrottle(ship, 5500, 1, .02f));
    ship.rescue = ship.boost = 0;
    ship.cruising = 1;
    assert(near(remoteThrottle(ship, 60, 0, .1f), .30f));
    ship.cruising = 0;
    ship.braking = 1;
    assert(near(remoteThrottle(ship, 28000, 1, .1f), .65f));
    ship.braking = 0;

    // One second to spool up, then one second in reverse.
    for (int fps : {24, 30, 60, 75, 120, 165})
    {
        float throttle = 0;
        for (int i = 0; i < fps; ++i)
        {
            const float next = remoteThrottle(ship, ship.speed, throttle, 1.f / fps);
            assert(next >= throttle && next <= .460001f);
            throttle = next;
        }
        assert(near(throttle, .46f));
        for (int i = 0; i < fps; ++i)
        {
            const float next = remoteThrottle(ship, -5000, throttle, 1.f / fps);
            assert(next <= throttle && next >= 0);
            throttle = next;
        }
        assert(throttle < .015f);
    }
}

int main()
{
    contactMounts();
    wingmanDrive();
}
