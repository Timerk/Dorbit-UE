#include "FlightSector.h"
#include "SectorGeometry.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

namespace SectorLighting
{
// Every sector shares the same three lights. Only their colour and level
// change on arrival, so a jump costs no extra pass or sky capture.
struct FProfile
{
    FLinearColor Sun;
    float Key;
    // Tints the sky captured over Outpost 01, whose own cast is blue.
    FLinearColor Fill;
    float Ambient;
    float Bounce;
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
    case 1: return {{1.f,.79f,.5f}, 6.8f, {1.f,.62f,.34f}, 2.5f, 2.2f, {.031f,.016f,.005f}, {1.25f,.86f,.5f}};
    // Red-brown wreckage.
    case 2: return {{1.f,.62f,.42f}, 5.6f, {1.f,.47f,.34f}, 2.6f, 2.f, {.024f,.006f,.004f}, {1.2f,.7f,.52f}};
    // A cold white sun on ash and ice.
    case 3: return {{.80f,.90f,1.f}, 6.8f, {.84f,.90f,1.f}, 1.95f, 1.9f, {.022f,.031f,.04f}, {1.f,1.f,1.05f}};
    // Vashar has no sun disc. Its hot accretion ring supplies the key.
    case 4: return {{.90f,.79f,1.f}, 6.f, {.86f,.42f,1.f}, 2.2f, 2.4f, {.022f,.004f,.043f}, {1.f,.62f,1.15f}};
    // Korrath burns from below.
    case 5: return {{1.f,.70f,.47f}, 6.f, {1.f,.42f,.25f}, 2.5f, 2.9f, {.013f,.004f,.002f}, {1.2f,.64f,.44f}};
    // Sylith's pulsar.
    case 6: return {{.80f,1.f,.93f}, 5.8f, {.40f,1.f,.74f}, 2.1f, 2.2f, {.003f,.021f,.017f}, {.5f,1.05f,.85f}};
    // Last Light, dim and teal below a tired gold sun.
    case 7: return {{1.f,.84f,.62f}, 4.1f, {.45f,1.f,.68f}, 2.f, 1.3f, {.002f,.014f,.011f}, {.6f,1.f,.72f}};
    default: return {{1.f,.86f,.72f}, 6.5f, FLinearColor::White, 1.72f, 2.2f, {.005f,.015f,.028f}, FLinearColor::White};
    }
}
}

void AFlightSector::LightSector(uint32 MapId)
{
    const auto Look = SectorLighting::Profile(MapId);
    Sun->SetLightColor(Look.Sun);
    Sun->SetIntensity(Look.Key);
    Fill->SetLightColor(Look.Fill);
    Fill->SetIntensity(Look.Ambient);
    Bounce->SetIntensity(Look.Bounce);
    // The scene materials read their air and reflections from the same profile.
    auto* Shared = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Trial/SectorLight.SectorLight"));
    auto* Values = Shared ? GetWorld()->GetParameterCollectionInstance(Shared) : nullptr;
    bAssetsReady &= Values && Values->SetVectorParameterValue(TEXT("Air"), Look.Air) &&
        Values->SetVectorParameterValue(TEXT("Sheen"), Look.Sheen);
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
