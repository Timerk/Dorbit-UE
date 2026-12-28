#pragma once

#include "MapOneContacts.h"

namespace DorbitFlight
{
// Godot forward x up in the reflected Unreal frame. Near a pole use
// Godot's right axis instead, so even a vertical shot has a stable fan.
inline Vector attackRight(Vector aim)
{
    const Vector side = std::abs(aim.z) < .97 ? Vector{-aim.y, aim.x, 0} : Vector{aim.z, 0, -aim.x};
    return side * (1. / std::sqrt(side.squared()));
}

// alien_tactics.gd at 8f50b76e. Per-life state, local to the authority.
struct ContactTactics
{
    std::uint32_t focus = 0;
    double clock = 0., wing = 1.;
    int sidestep = 0, realign = 0, formationDue = 0, lane = 0;
    bool braced = false, canFire = true;
    Vector bearing{}, screen{};

    // A guard commits to its firing lane for the last half-second of
    // reload. Crossing more than twelve degrees forces it to line up again.
    void brace(Vector forward, int reload)
    {
        if (realign)
        {
            --realign;
            canFire = false;
        }
        else if (reload > 30) braced = false;
        else if (!braced)
        {
            bearing = forward;
            braced = true;
        }
        else if (bearing.dot(forward) < std::cos(12. * Radians))
        {
            braced = canFire = false;
            realign = 21;
        }
    }

    Vector steer(const ContactHome& home, Vector position, Vector offset, Vector velocity,
        int reload, double patrolTime)
    {
        const auto kind = home.species;
        const double reach = home.stats().range;
        const double distance = std::sqrt(offset.squared());
        canFire = distance >= 10.;
        if (!canFire) return {0., 1000., 0.};
        const auto forward = offset * (1. / distance);
        const auto right = attackRight(forward);
        const Vector up{forward.y * right.z - forward.z * right.y, forward.z * right.x - forward.x * right.z,
            forward.x * right.y - forward.y * right.x};
        const bool orchard = kind == Species::Needle || kind == Species::Grafter || kind == Species::Custodian;
        const double hold = std::fmin(distance, reach * (orchard ? .75 : .72));
        const auto advance = forward * (distance - hold);
        if (kind == Species::Custodian) return advance;
        if (sidestep)
        {
            --sidestep;
            return right * (wing * 7500.) + up * 3500. + advance * .25;
        }
        if (kind == Species::Needle)
            return advance - right * (wing * std::cos(patrolTime * .7) * std::fmin(9000., hold));
        if (kind == Species::Grafter)
            return advance - right * (std::sin(patrolTime * .6) * 2500.);

        const auto lead = velocity.limited(5500.);
        const auto crossing = lead - forward * lead.dot(forward);
        if (kind == Species::Scout || kind == Species::Shardling || kind == Species::Husk || kind == Species::Wisp)
        {
            const double beat = std::fmod(clock + (lane % 4) * 2., 8.);
            auto flank = right * wing;
            if (kind == Species::Shardling) flank = (right + up) * (wing / std::sqrt(2.));
            if (kind == Species::Wisp) flank = (up * std::cos(clock) + right * std::sin(clock)) * wing;
            if (kind == Species::Husk) flank = flank * .3;
            if (distance > reach) return forward * (distance - reach * .65) + crossing + flank * 2500.;
            if (beat < 4.5)
            {
                const double dive = kind == Species::Husk ? 3500. : 8000.;
                return forward * std::fmax(distance - dive, 0.) + crossing + flank * 2200.;
            }
            if (beat >= 6.8) canFire = false;
            return flank * 8500. + screen.limited(5500.) + forward * std::fmax(distance - 15000., 0.);
        }
        if (distance > reach)
        {
            braced = false;
            return advance + crossing * .9;
        }
        switch (kind)
        {
        case Species::Sentinel:
            return advance + crossing * 1.6;
        case Species::Spireguard:
            brace(forward, reload);
            return advance + up * (wing * 6000.) + crossing;
        case Species::Bulwark:
            brace(forward, reload);
            return forward * std::fmax(distance - 10500., 0.);
        case Species::Veilcaster:
            brace(forward, reload);
            return advance + up * (7000. * std::cos(clock * .55)) + right * (wing * 7000. * std::sin(clock * .55));
        case Species::Skirmisher:
            return advance + right * (wing * 6500.) + up * (std::sin(clock * 1.5) * 3200.) - screen.limited(3000.);
        case Species::Raider:
            return advance + right * (wing * 8000. * std::cos(clock * .65)) - crossing;
        case Species::Marauder:
            return forward * std::fmax(distance - 5500., 0.) + crossing * 1.4 - screen.limited(3200.);
        case Species::Ravager:
            if (std::fmod(clock + lane * 2., 6.) < 4.) return offset + crossing * .9;
            return up * (wing * 9000.) + right * 4000. + screen.limited(4500.);
        case Species::Heavy:
        case Species::Warden:
        case Species::Overlord:
        {
            brace(forward, reload);
            const auto anchor = home.position - position;
            const bool high = kind == Species::Overlord;
            const bool warden = kind == Species::Warden;
            const auto point = offset - anchor + (high ? up * (wing * 9500.) : warden ? crossing * 2. : Vector{});
            const double radius = std::fmin(high ? 15500. : warden ? 13000. : 8500.,
                std::fmax(0., std::sqrt(point.squared()) - 5500.));
            const auto post = anchor + point.limited(radius);
            return offset + (post - offset).limited(reach - 1200.);
        }
        default: return advance;
        }
    }
};
}
