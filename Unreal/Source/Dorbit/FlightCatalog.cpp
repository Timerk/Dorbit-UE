#include "FlightSector.h"

#if WITH_EDITOR
#include "FlightPilot.h"
#include "SectorWorld.h"
#include "AssetCompilingManager.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "ContentStreaming.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogFlightCatalog, Log, All);

namespace FlightCatalog
{
constexpr int32 Hulls = int32(DorbitFlight::ShipCatalog.size());
constexpr int32 Roles = int32(std::size(DorbitFlight::ContactCatalog));
constexpr uint32 Home[] = {0,0,0, 1,1, 2,2, 3,3, 7,7,7, 4,4,4, 5,5,5, 6,6,6, 0,0};
static_assert(Hulls == 12 && Roles == 23 && UE_ARRAY_COUNT(Home) == Roles);

struct FAngle { const TCHAR* Name; FVector From; };
const FAngle Angles[] = {
    {TEXT("Chase"), FVector::ZeroVector},
    {TEXT("Bow"), {1., -.72, .6}},
    {TEXT("Beam"), {.06, 1., .08}},
    {TEXT("Stern"), {-1., .56, .42}},
    {TEXT("Underside"), {-.12, -.3, -1.}}
};
struct FPlace { const TCHAR* Name; uint32 Map; };
constexpr FPlace Places[] = {{TEXT("M1"),0}, {TEXT("M2"),1}, {TEXT("M3"),2}, {TEXT("M4"),3},
    {TEXT("M5"),7}, {TEXT("Vashar"),4}, {TEXT("Korrath"),5}, {TEXT("Sylith"),6}};
constexpr int32 PerShip = UE_ARRAY_COUNT(Angles);
constexpr int32 ShipShots = (Hulls + Roles) * PerShip;
constexpr int32 Shots = ShipShots + 2 * UE_ARRAY_COUNT(Places);

FVector At(DorbitFlight::Vector P) { return {P.x, P.y, P.z}; }

// Frame the actual transformed box, including an off-centre mesh pivot.
// For each corner, solve for a distance that fits both axes with a margin.
FVector Corner(const FVector& Extent, int32 I)
{
    return {(I & 1) ? Extent.X : -Extent.X, (I & 2) ? Extent.Y : -Extent.Y,
        (I & 4) ? Extent.Z : -Extent.Z};
}

void Frame(ACameraActor& Camera, const UStaticMeshComponent& Part, const FVector& From)
{
    const FRotator Rotation = (-Part.GetComponentQuat().RotateVector(From)).Rotation();
    const double Tangent = FMath::Tan(FMath::DegreesToRadians(30.));
    double Distance = 0.;
    for (int32 I = 0; I < 8; ++I)
    {
        const auto P = Rotation.UnrotateVector(Corner(Part.Bounds.BoxExtent, I));
        const double Depth = FMath::Max(FMath::Abs(P.Y), FMath::Abs(P.Z) * 16. / 9.) / (.79 * Tangent);
        Distance = FMath::Max(Distance, Depth - P.X + 20.);
    }
    Camera.SetActorLocationAndRotation(Part.Bounds.Origin - Rotation.Vector() * Distance, Rotation);
}

bool InFrame(APlayerController& PC, const UStaticMeshComponent& Part)
{
    FBox2D Rect(ForceInit);
    for (int32 I = 0; I < 8; ++I)
    {
        FVector2D Pixel;
        if (!PC.ProjectWorldLocationToScreen(Part.Bounds.Origin + Corner(Part.Bounds.BoxExtent, I), Pixel, true) ||
            Pixel.X < 40. || Pixel.X > 1880. || Pixel.Y < 40. || Pixel.Y > 1040.) return false;
        Rect += Pixel;
    }
    return Rect.GetSize().GetMax() >= 450.;
}
}

// This editor-only gallery stages static subjects. No real pilot, server,
// persistent settings or input simulation participates in these frames.
void AFlightSector::CheckCatalog()
{
    namespace C = FlightCatalog;
    using namespace DorbitFlight;
    auto* PC = GetWorld()->GetFirstPlayerController();
    auto* Pilot = PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    auto Fail = [this](const TCHAR* Reason)
    {
        UE_LOG(LogFlightCatalog, Error, TEXT("Catalog shot %d tick %d: %s"), SmokeStep, MotionTick, Reason);
        bTest = false;
        FPlatformMisc::RequestExit(false);
    };
    if (TimeInFlight > 95.f) return Fail(TEXT("timeout"));
    if (!Pilot || TimeInFlight < 1.f) return;
    auto* HUD = Cast<AFlightHUD>(PC->GetHUD());
    if (!bAssetsReady || !Pilot->Solo || Pilot->Guest || Pilot->Link || !Pilot->Menu.Path.IsEmpty() ||
        !Pilot->Deck.Path.IsEmpty() || !HUD || !HUD->bShowHUD || !PC->PlayerCameraManager ||
        Pilot->GetFlightSector().Get() != this) return Fail(TEXT("expected isolated gallery and HUD"));

    const int32 Tick = MotionTick++;
    if (!SmokeStep && !Tick)
    {
        if (!Pilot->bTrial || !bGallery) return Fail(TEXT("unsaved gallery required"));
        // Freeze the gallery pilot and its single independently banking guard.
        // Leave the normal camera manager, scenery, renderer and HUD running.
        Pilot->SetActorTickEnabled(false);
        Pilot->bTrial = false; // Use the ordinary HUD with quickslots instead of the tour legend.
        bGallery = false;
        auto* Camera = GetWorld()->SpawnActor<ACameraActor>();
        if (!Camera) return Fail(TEXT("diagnostic camera unavailable"));
        Camera->GetCameraComponent()->SetAspectRatio(16.f / 9.f);
        Camera->GetCameraComponent()->SetConstraintAspectRatio(true);
        Camera->GetCameraComponent()->SetFieldOfView(60.f);
        CatalogCamera = Camera;
    }
    if (!CatalogCamera.IsValid()) return Fail(TEXT("lost diagnostic camera"));

    const int32 ShipIndex = SmokeStep / C::PerShip;
    const bool bPlace = SmokeStep >= C::ShipShots;
    const bool bEnemy = !bPlace && ShipIndex >= C::Hulls;
    const uint32 HullIndex = !bPlace && !bEnemy ? uint32(ShipIndex) : Waymark;
    const int32 Angle = bPlace ? 0 : SmokeStep % C::PerShip;
    const bool bReverse = bPlace && (SmokeStep - C::ShipShots) % 2 != 0;
    const auto& Place = C::Places[bPlace ? (SmokeStep - C::ShipShots) / 2 : 0];
    const int32 RoleIndex = bPlace ? int32(rosterSlot(Place.Map, 0).species) : bEnemy ? ShipIndex - C::Hulls : 0;
    const uint32 Map = bPlace ? Place.Map : C::Home[RoleIndex];
    const auto& Hull = ShipCatalog[HullIndex];
    const auto& Spec = ContactCatalog[RoleIndex];
    const FString Name = bPlace ? FString(Place.Name) :
        FString(UTF8_TO_TCHAR(bEnemy ? Spec.model : Hull.name)).Replace(TEXT(" "), TEXT(""));
    const TCHAR* ViewName = bPlace ? (bReverse ? TEXT("Reverse") : TEXT("Approach")) : C::Angles[Angle].Name;
    const FString Stem = FString::Printf(TEXT("%03d-%s-%s"), SmokeStep, *Name, ViewName);
    const auto Kind = Species(RoleIndex);
    const bool bPaint = bEnemy && (Kind == Species::Harbinger || Kind == Species::ShieldDrone);
    const FString MeshName = bPaint ? FString(Kind == Species::Harbinger ? TEXT("Overlord") : TEXT("Skirmisher")) :
        bPlace ? FString(UTF8_TO_TCHAR(Hull.name)) : Name;

    if (!Tick)
    {
        ShowSector(Map);
        ShowRift(0);
        UpdateConstruction({}, false);
        ResetTargets();
        Pilot->DisplayedMap = Map;
        auto& Local = Pilot->Solo->pilot(0);
        Local.model = HullIndex;
        Local.hull = Local.maximumHull();
        Local.lasers = FMath::Min(4, int32(Hull.lasers));
        Local.generators = Generators::stats(std::array<uint32, 1>{Generators::WardI}, Hull.speed, 0, 0);
        Local.shield = Local.generators.shield;
        Pilot->Combat = {};
        auto& View = Pilot->Combat.View;
        View = Pilot->Solo->view(0);
        View.yard.active = HullIndex;
        View.yard.owned |= 1u << HullIndex;
        View.contacts = {};
        FVector Position(-16000., 0., 52000.);
        FRotator Facing = FRotator::ZeroRotator;
        if (bPlace)
        {
            const bool bArena = GalaxyGates::find(Map) != nullptr;
            const auto Focus = C::At(bArena ? GalaxyGates::Exit : Expedition::location(Map, Expedition::Hub));
            const double Range = bArena ? 12500. : Map == 7 ? 112000. : 71000.;
            Position = Focus + (bReverse ? FVector(-.4, .72, -.62) : FVector(.55, -.65, .56)) * Range;
            Facing = (Focus - Position).Rotation() + FRotator(5., 0., 0.);
        }
        Pilot->TourPose(Position, Facing);
        Pilot->Drive.Ship.map = Map;
        Pilot->bHideHUD = Angle != 0;
        Pilot->HullMesh->SetVisibility(!bEnemy || !Angle);
        SetDrive(*Pilot->HullMesh, HullIndex, 0.f, false);
        // Keep a single visible contact and use the runtime mesh, material
        // overrides, damage parameter and engine layout for the selected role.
        auto& Contact = View.contacts[0];
        Contact.id = 1;
        Contact.life = 1 + ShipIndex;
        Contact.species = Kind;
        Contact.hull = float(Spec.hull);
        Contact.shield = float(Spec.shield);
        const auto Offset = Facing.RotateVector(FVector(15500., bEnemy ? -1600. : 7900., 400.));
        const auto Target = !bPlace ? Position + Offset : GalaxyGates::find(Map) ?
            FVector(35000., 1300., -2100.) : C::At(rosterSlot(Map, 0).position);
        const auto Nose = (Position - Target).GetSafeNormal();
        Contact.position = Vector{Target.X, Target.Y, Target.Z};
        Contact.facing = Vector{Nose.X, Nose.Y, Nose.Z};
        Contact.respawn = Angle && !bEnemy ? 1u : 0u;
        BeginContactFrame(View);
        MoveTarget(Contact, Target, Nose);
        if (bEnemy) Pilot->SelectTarget(1);
        auto* Subject = bEnemy ? Contacts[0].Get() : Pilot->HullMesh.Get();
        if (!Subject || !Subject->GetStaticMesh()) return Fail(TEXT("missing subject"));
        if (Angle)
        {
            C::Frame(*CatalogCamera.Get(), *Subject, C::Angles[Angle].From);
            PC->SetViewTarget(CatalogCamera.Get());
        }
        else PC->SetViewTarget(Pilot);
        PC->PlayerCameraManager->SetGameCameraCutThisFrame();
        bHasEye = false;
        DriftSpeed = FVector::ZeroVector;
    }

    auto* Subject = bEnemy ? Contacts[0].Get() : Pilot->HullMesh.Get();
    if (Tick == 2 && !Angle)
    {
        FAssetCompilingManager::Get().FinishAllCompilation();
        for (auto* Material : Subject->GetMaterials())
        {
            if (!Material || !Material->GetBaseMaterial()) return Fail(TEXT("missing material"));
            Material->GetBaseMaterial()->EnsureIsComplete();
        }
        IStreamingManager::Get().StreamAllResources(10.f);
    }
    const int32 Settle = Angle ? 13 : 23;
    if (Tick == Settle)
    {
        int32 W = 0, H = 0;
        PC->GetViewportSize(W, H);
        const FVector Eye = PC->PlayerCameraManager->GetCameraLocation();
        const float Fov = PC->PlayerCameraManager->GetFOVAngle();
        if (W != 1920 || H != 1080 || !Subject || !Subject->IsRegistered() || !Subject->IsVisible() ||
            !Subject->GetStaticMesh() || Subject->GetStaticMesh()->GetName() != MeshName ||
            Subject->GetNumMaterials() <= 0 || VisibleSector != Map || Pilot->Drive.Ship.map != Map ||
            !Scenery.Contains(Map) || Scenery.FindChecked(Map).IsEmpty() ||
            Pilot->Drive.Ship.model != HullIndex || Pilot->Combat.View.yard.active != HullIndex ||
            Pilot->IsHUDHidden() != (Angle != 0)) return Fail(TEXT("mesh, map, viewport or HUD mismatch"));
        if (bEnemy)
        {
            const auto& Data = Subject->GetCustomPrimitiveData().Data;
            const float Paint = Data.IsValidIndex(1) ? Data[1] : 0.f;
            if (ContactModels[0] != uint32(RoleIndex) || !Pilot->HasTarget() ||
                !Subject->GetComponentScale().Equals(FVector(Spec.scale), .001) || Paint != float(bPaint) ||
                (Kind == Species::Custodian && !Cast<UMaterialInstanceDynamic>(Subject->GetMaterial(0))))
                return Fail(TEXT("contact role, scale or material mismatch"));
        }
        const FVector Aim = Subject->Bounds.Origin;
        if (!Pilot->ClearSight(Eye, Aim)) return Fail(TEXT("subject obscured"));
        if (Angle)
        {
            if (PC->GetViewTarget() != CatalogCamera.Get() || !FMath::IsNearlyEqual(Fov, 60.f, .2f) ||
                !C::InFrame(*PC, *Subject)) return Fail(TEXT("diagnostic framing"));
        }
        else
        {
            if (PC->GetViewTarget() != Pilot || Pilot->IsInspecting() || !Pilot->HullMesh->IsVisible() ||
                Fov < 95.f || Fov > 100.f || GetExhausts(HullIndex).IsEmpty())
                return Fail(TEXT("ordinary chase camera required"));
            FVector2D Pixel;
            float Radius;
            if (bEnemy && !Pilot->ProjectContact(*PC, 1, Pixel, Radius))
                return Fail(TEXT("contact out of view"));
        }
        UE_LOG(LogFlightCatalog, Display, TEXT("DORBIT_CATALOG_SHOT %s map=%u mesh=%s paint=%d hud=%d"),
            *Stem, Map, *MeshName, int32(bPaint), int32(Angle == 0));
        UE_LOG(LogFlightCatalog, Display, TEXT("Catalog camera %s eye=%s rot=%s fov=%.2f subject=%s"),
            *Stem, *Eye.ToString(), *PC->PlayerCameraManager->GetCameraRotation().ToString(), Fov, *Aim.ToString());
        const FString File = FString::Printf(TEXT("Catalog-%lld/%s.png"), MotionRun, *Stem);
        FScreenshotRequest::RequestScreenshot(
            FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / File), false, false);
    }
    if (Tick != Settle + 3) return;
    MotionTick = 0;
    if (++SmokeStep != C::Shots) return;
    UE_LOG(LogFlightCatalog, Display, TEXT("DORBIT_CATALOG_OK run=%lld shots=%d"), MotionRun, C::Shots);
    bTest = false;
    UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, true);
}
#endif
