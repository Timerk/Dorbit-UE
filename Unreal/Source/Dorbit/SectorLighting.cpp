#include "FlightSector.h"
#include "SectorGeometry.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

namespace SectorLighting
{
// Each sector is lit by its own sun, by light returned from the world it
// orbits and by its own sky. The world and sun come from SectorScenery.
struct FProfile
{
    FLinearColor Sun;
    float Key;
    // Reflected by the world, or emitted by the primary of an open rift.
    FLinearColor World;
    float Return;
    // Scale for the captured sky, and what replaces its lower half.
    float Ambient;
    FLinearColor Ground;
    // Scattered over distant rock.
    FLinearColor Air;
    // Tints the panorama mirrored in hull plating.
    FLinearColor Sheen;
};

FProfile Profile(uint32 MapId)
{
    switch (MapId)
    {
    // Low gold sun over ochre regolith.
    case 1: return {{1.f,.77f,.47f}, 9.2f, {1.f,.66f,.36f}, 2.f, 2.1f, {.165f,.112f,.070f}, {.031f,.016f,.005f}, {1.1f,.78f,.48f}};
    // Red-brown wreckage.
    case 2: return {{1.f,.62f,.42f}, 9.2f, {1.f,.40f,.25f}, 2.9f, 2.3f, {.195f,.102f,.082f}, {.024f,.006f,.004f}, {1.05f,.62f,.48f}};
    // A cold white sun on ash and ice.
    case 3: return {{.80f,.90f,1.f}, 8.6f, {.62f,.76f,1.f}, 1.9f, 2.1f, {.105f,.123f,.155f}, {.022f,.031f,.04f}, {.9f,.92f,1.f}};
    // Vashar has no sun disc. Its hot accretion ring lights the far side.
    case 4: return {{.90f,.78f,1.f}, 9.2f, {.72f,.56f,1.f}, 3.8f, 2.2f, {.110f,.056f,.170f}, {.022f,.004f,.043f}, {.9f,.55f,1.05f}};
    // Korrath burns from below.
    case 5: return {{1.f,.74f,.52f}, 8.6f, {1.f,.24f,.06f}, 3.4f, 2.f, {.185f,.068f,.034f}, {.013f,.004f,.002f}, {1.05f,.58f,.42f}};
    // Sylith's pulsar.
    case 6: return {{.74f,1.f,.95f}, 8.6f, {.46f,.84f,.88f}, 4.f, 2.2f, {.044f,.145f,.132f}, {.003f,.021f,.017f}, {.45f,.95f,.8f}};
    // Last Light, dim and teal below a tired gold sun.
    case 7: return {{1.f,.80f,.54f}, 7.2f, {.24f,.95f,.70f}, 1.7f, 1.6f, {.052f,.125f,.100f}, {.002f,.014f,.011f}, {.55f,.9f,.66f}};
    // Blue ocean light from the colony against a warm sun.
    default: return {{1.f,.85f,.68f}, 8.6f, {.34f,.62f,1.f}, 2.3f, 2.6f, {.125f,.168f,.225f}, {.005f,.015f,.028f}, FLinearColor(.85f,.87f,.9f)};
    }
}
}

void AFlightSector::LightSector(uint32 MapId, const FVector& SunAxis, const FVector& World, double WorldRadius)
{
    const auto Look = SectorLighting::Profile(MapId);
    const FVector Outward = World.GetSafeNormal();
    const bool bPrimary = MapId == 4 || MapId == 6;
    Sun->SetLightColor(Look.Sun);
    Sun->SetIntensity(Look.Key);
    Sun->SetWorldRotation((-SunAxis).Rotation());
    // Light from the world rims whatever stands between it and the pilot, and
    // reaches the faces the sun misses. It dims as the visible phase wanes.
    const double Phase = bPrimary ? 1. : .5 - .5 * FVector::DotProduct(Outward, SunAxis);
    const FVector From = bPrimary ? FVector(-Outward.X, -Outward.Y, .3).GetSafeNormal() : Outward;
    Bounce->SetWorldRotation((-From).Rotation());
    Bounce->SetLightColor(Look.World);
    Bounce->SetIntensity(Look.Return * float(.35 + .65 * Phase));
    Fill->SetIntensity(Look.Ambient);
    Fill->SetLowerHemisphereColor(Look.Ground);
    // The capture follows the sky that has just been set. One small cube per
    // arrival, while the scenery is registering anyway.
    if (Fill->IsRegistered()) Fill->RecaptureSky();

    // The scene materials read their air and reflections from the same profile.
    auto* Shared = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Trial/SectorLight.SectorLight"));
    auto* Values = Shared ? GetWorld()->GetParameterCollectionInstance(Shared) : nullptr;
    auto Tell = [&](const TCHAR* Name, const FLinearColor& Value)
    {
        bAssetsReady &= Values && Values->SetVectorParameterValue(Name, Value);
    };
    auto Axis4 = [](const FVector& V, double W) { return FLinearColor(V.X, V.Y, V.Z, W); };
    Tell(TEXT("Air"), Look.Air);
    Tell(TEXT("Sheen"), Look.Sheen);
    Tell(TEXT("SunAxis"), Axis4(SunAxis, 0.));
    Tell(TEXT("SunGlow"), Look.Sun * (bPrimary ? .02f : .012f * Look.Key));
    // Rift primaries are small, bright and shine on every side.
    Tell(TEXT("World"), Axis4(Outward, bPrimary ? .15 : FMath::Min(.95, WorldRadius / World.Size())));
    const FLinearColor Shine = Look.World * (bPrimary ? .75f : .19f);
    Tell(TEXT("Worldshine"), FLinearColor(Shine.R, Shine.G, Shine.B, bPrimary ? 1.f : 0.f));
}

// Light the working faces beside the strips that already glow on them.
// These lamps cast no shadows and leave with the rest of the sector's scenery.
void AFlightSector::LightWorks(uint32 MapId)
{
    using DorbitFlight::SectorGeometry::Part;
    const FLinearColor Sodium(1.f,.47f,.13f), Failing(1.f,.23f,.07f), Survey(.30f,.80f,1.f), Grow(1.f,.60f,.25f);
    for (const auto& Piece : DorbitFlight::SectorGeometry::layout(MapId)->pieces)
    {
        const FVector P = MapPoint(FVector(Piece.center.x, Piece.center.y, Piece.center.z));
        const FVector Half = FVector(Piece.size.z, Piece.size.x, Piece.size.y) * 50.;
        switch (Piece.part)
        {
        case Part::Mill:
            // Two lit control rooms on each upper drum, facing the approaches.
            if (Half.Z < 5400.) break;
            for (double Angle : {112.5, 292.5})
            {
                const double Radius = FMath::Min(Half.X, Half.Y);
                const FVector Out = FRotator(0., Angle, 0.).Vector();
                Lamp(P + Out * (Radius + 4500.) + FVector(0,0,Radius * .34), Sodium, 18000.f, 3500000.f);
            }
            break;
        case Part::Dock:
            // Four of the eight tall frames still have power.
            if (Half.Z < 13000. || FMath::IsNearlyEqual(Piece.center.x, 1620., 1.) ||
                FMath::IsNearlyEqual(Piece.center.x, 2055., 1.)) break;
            Lamp(P + FVector((Piece.center.z < 1910. ? -1. : 1.) * (Half.X + 4500.), 0, Half.Z * .66), Failing, 18000.f, 3000000.f);
            break;
        case Part::Spindle:
            // Survey light trapped between the tallest pairs of resonators.
            if (Half.Z < 15900.) break;
            Lamp(P + FVector(0, (Piece.center.x < -1750. ? 1. : -1.) * (Half.Y + 4500.), Half.Z * .08), Survey, 18000.f, 2400000.f);
            break;
        case Part::Gantry:
            for (double Side : {-1., 1.})
                Lamp(P + FVector(0, Side * Half.Y * .5, -Half.Z - 4500.), Grow, 18000.f, 3200000.f);
            break;
        default:
            break;
        }
    }
}
