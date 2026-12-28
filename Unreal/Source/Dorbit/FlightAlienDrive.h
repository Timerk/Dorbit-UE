#pragma once

#include "MapOneContacts.h"

// Dorbit 8f50b76e, scripts/alien_drive.gd and alien.gd. Local UE
// centimetres before applying ContactStats::scale. X points toward the nose.
namespace DorbitFlight::AlienDrive
{
struct Port
{
    double x, y, z, radius;
};

struct Radii
{
    double x, y, z;
};

struct Layout
{
    unsigned color;
    double reach;
    Port ports[4];
    Radii shield;
    // Open Sylith shapes need a separate contact surface inside the fins.
    Radii hull{};
};

// Indexed by Species. The last two assault roles reuse existing hulls.
inline constexpr Layout Drives[] = {
    {0xff3a22, 14, {{-287, 98.9, -0.2, 20}, {-287, -98.9, -0.2, 20}}, {381, 508, 339}}, // Sentinel
    {0xff9a2e, 17, {{-220, 47.2, 16, 20}, {-220, -47.2, 16, 20}}, {300, 336, 252}}, // Scout
    {0x9a4dff, 10, {{-426, 181.3, 44.7, 36}, {-426, -181.3, 44.7, 36}}, {621, 522, 310}}, // Heavy
    {0x4dffb0, 18, {{-362, 52.8, -4.9, 21}, {-362, -52.8, -4.9, 21}}, {432, 323, 216}}, // Skirmisher
    {0x2ee6ff, 12, {{-395, 199.4, -3.8, 38}, {-395, -199.4, -3.8, 38}}, {552, 464, 276}}, // Raider
    {0xffb02e, 14, {{-480, 65.6, -54.7, 28}, {-480, -65.6, -54.7, 28}, {-480, 0, 46.1, 28}}, {633, 399, 316}}, // Marauder
    {0xff6a26, 9, {{-452, 137.2, -15.4, 55}, {-452, -137.2, -15.4, 55}}, {616, 461, 308}}, // Warden
    {0x8b4dff, 13, {{-595, 127.3, 9.9, 42}, {-595, -127.3, 9.9, 42}, {-599, 0, -57, 23}}, {692, 653, 346}}, // Ravager
    {0xff45c4, 9, {{-620, 239.3, -133.8, 52}, {-620, -239.3, -133.8, 52}, {-620, 239.3, 69.7, 52}, {-620, -239.3, 69.7, 52}}, {968, 575, 484}}, // Overlord
    {0xff8c24, 14, {{-259, 0, 0, 39.2}}, {628, 701, 701}}, // Needle
    {0xff8c24, 9, {{-253, 0, -41.3, 44.5}}, {457, 586, 586}}, // Grafter
    {0xff8c24, 8, {{-211, 10.2, 8.7, 34.8}}, {411, 519, 519}}, // Custodian
    {0xa65cff, 18, {{-275, 0, -78.8, 18}}, {465, 492, 438}}, // Shardling
    {0xa65cff, 16, {{-305, 0, 0, 20}}, {365, 325, 217}}, // Spireguard
    {0xff3d86, 7, {{-383, 136.1, -50.8, 30}, {-383, 0, -50.8, 30}, {-383, -136.1, -50.8, 30}}, {596, 596, 298}}, // Mothership
    {0xff7a1f, 13, {{-379, 68.5, -18, 33}, {-379, -68.5, -18, 33}}, {443, 372, 221}}, // Husk
    {0xff6a1a, 8, {{-462, 211.3, -18.5, 55}, {-462, -211.3, -18.5, 55}, {-462, 0, -17.2, 44}}, {668, 473, 334}}, // Bulwark
    {0xff7a24, 6, {{-460, 209.4, -21.9, 45}, {-460, -209.4, -21.9, 45}, {-453, 0, -25.3, 34}}, {622, 466, 311}}, // Siegebreaker
    {0x3ee6ff, 18, {{-386.19, 0, 0, 54.35}}, {581, 326, 290}, {300, 130, 80}}, // Wisp
    {0x3ee6ff, 11, {{-196.52, 0, 10.08, 48.88}}, {348, 348, 627}, {170, 160, 490}}, // Veilcaster
    {0x3ee6ff, 9, {{-93.14, 0, 21.71, 36.07}, {-93.14, 0, -88.24, 36.07}}, {235, 235, 575}, {105, 175, 510}}, // Ascendant
};

static_assert(std::size(Drives) == unsigned(Species::Harbinger));

inline constexpr const Layout& forModel(Species species)
{
    if (species == Species::Harbinger) species = Species::Overlord;
    if (species == Species::ShieldDrone) species = Species::Skirmisher;
    return Drives[unsigned(species)];
}
}
