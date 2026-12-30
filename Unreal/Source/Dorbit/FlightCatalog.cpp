#include "FlightSector.h"

#if WITH_EDITOR
#include "FlightPilot.h"
#include "SectorWorld.h"
#include "SectorInspection.h"
#include "AssetCompilingManager.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "ContentStreaming.h"
#include "InputKeyEventArgs.h"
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

// Record every shot, or the zero-based ranges in -DorbitCatalogViews=5,175-190.
const TArray<int32>& Selection()
{
    static const TArray<int32> Numbers = []
    {
        TArray<int32> Out;
        FString Text;
        if (!FParse::Value(FCommandLine::Get(), TEXT("-DorbitCatalogViews="), Text, false)) Text = FString::Printf(TEXT("0-%d"), Shots - 1);
        TArray<FString> Ranges;
        Text.ParseIntoArray(Ranges, TEXT(","));
        for (const FString& Range : Ranges)
        {
            FString First = Range, Last = Range;
            Range.Split(TEXT("-"), &First, &Last);
            for (int32 I = FMath::Max(0, FCString::Atoi(*First)); I <= FMath::Min(Shots - 1, FCString::Atoi(*Last)); ++I) Out.AddUnique(I);
        }
        Out.Sort();
        return Out;
    }();
    return Numbers;
}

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

// Two independent moving takes per destination. Stage only the in-memory
// gallery pose, keeping the Waymark, its chase camera, lights and flight HUD.
void AFlightSector::CheckSectorMotion()
{
    namespace C = FlightCatalog;
    namespace I = DorbitFlight::SectorInspection;
    using namespace DorbitFlight;
    auto* PC = GetWorld()->GetFirstPlayerController();
    auto* Pilot = PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    auto Fail = [this](const TCHAR* Reason)
    {
        UE_LOG(LogFlightCatalog, Error, TEXT("Sector motion take %d tick %d: %s"), SmokeStep, MotionTick, Reason);
        bTest = false;
        FPlatformMisc::RequestExit(false);
    };
    if (TimeInFlight > 45.f) return Fail(TEXT("timeout"));
    if (!Pilot || TimeInFlight < 1.f) return;
    auto* HUD = Cast<AFlightHUD>(PC->GetHUD());
    if (!bAssetsReady || !Pilot->Solo || Pilot->Guest || Pilot->Link || !Pilot->Menu.Path.IsEmpty() ||
        !Pilot->Deck.Path.IsEmpty() || !HUD || !HUD->bShowHUD || !PC->PlayerCameraManager ||
        Pilot->GetFlightSector().Get() != this || !FMath::IsNearlyEqual(GetWorld()->GetDeltaSeconds(), 1.f / 60.f, .0001f))
        return Fail(TEXT("expected isolated gallery and HUD at fixed 60 Hz"));

    constexpr int32 Takes = (UE_ARRAY_COUNT(C::Places) - 1) * 2;
    constexpr int32 Settle = 24;
    const auto& Place = C::Places[1 + SmokeStep / 2]; // Skip M1, covered by the hunt.
    const bool bReverse = SmokeStep % 2 != 0;
    const auto Rail = I::route(Place.Map, bReverse);
    const int32 Tick = MotionTick++;
    const int32 Sample = Tick - Settle;
    const FVector Position = C::At(Rail.at(FMath::Clamp(Sample, 0, I::LastTick)));
    const FVector Focus = C::At(Rail.focus);
    const FRotator Facing = (Focus - Position).Rotation() + FRotator(5., 0., 0.);
    if (!Tick)
    {
        if (!I::clear(Place.Map, Rail)) return Fail(TEXT("obstructed flight corridor"));
        if (!SmokeStep)
        {
            if (!Pilot->bTrial || !bGallery) return Fail(TEXT("unsaved gallery required"));
            Pilot->SetActorTickEnabled(false);
            Pilot->bTrial = false;
            bGallery = false;
        }
        ShowSector(Place.Map);
        ShowRift(0);
        UpdateConstruction({}, false);
        ResetTargets();
        Pilot->DisplayedMap = Place.Map;
        Pilot->Combat = {};
        Pilot->Combat.View = Pilot->Solo->view(0);
        Pilot->Combat.View.contacts = {};
        Pilot->TourPose(Position, Facing);
        Pilot->Drive.Ship.map = Place.Map;
        BeginContactFrame(Pilot->Combat.View);
        PC->SetViewTarget(Pilot);
        PC->PlayerCameraManager->SetGameCameraCutThisFrame();
        bHasEye = false;
        DriftSpeed = FVector::ZeroVector;
    }
    if (Tick == 2)
    {
        FAssetCompilingManager::Get().FinishAllCompilation();
        IStreamingManager::Get().StreamAllResources(10.f);
    }
    if (Sample >= 0 && Sample <= I::LastTick)
    {
        auto& Ship = Pilot->Drive.Ship;
        const auto V = (Rail.finish - Rail.start) * (60. / I::LastTick);
        Pilot->SetActorLocationAndRotation(Position, Facing);
        Ship.x = float(Position.X);
        Ship.y = float(Position.Y);
        Ship.z = float(Position.Z);
        Ship.yaw = float(Facing.Yaw);
        Ship.pitch = float(Facing.Pitch);
        Ship.vx = float(V.x);
        Ship.vy = float(V.y);
        Ship.vz = float(V.z);
        SetDrive(*Pilot->HullMesh, Ship.model, Pilot->SpeedMetres() / 41.f, false);
        if (Sample % I::Stride) return;

        int32 W = 0, H = 0;
        PC->GetViewportSize(W, H);
        const auto* Hull = Pilot->HullMesh.Get();
        if (W != 1920 || H != 1080 || !Hull || !Hull->IsRegistered() || !Hull->IsVisible() ||
            !Hull->GetStaticMesh() || Hull->GetStaticMesh()->GetName() != TEXT("Waymark") ||
            Ship.map != Place.Map || Ship.model != Waymark || VisibleSector != Place.Map ||
            !Scenery.Contains(Place.Map) || Scenery.FindChecked(Place.Map).IsEmpty() || !FittingsMatch(0, 0))
            return Fail(TEXT("viewport, hull or scenery mismatch"));

        const FVector Eye = PC->PlayerCameraManager->GetCameraLocation();
        const double Boom = FVector::Dist(Eye, Position);
        const double Step = FVector::Dist(Eye, SectorMotionEye);
        const float Fov = PC->PlayerCameraManager->GetFOVAngle();
        FVector2D Pixel;
        if (PC->GetViewTarget() != Pilot || Pilot->IsInspecting() || Pilot->IsHUDHidden() ||
            Fov < 95.f || Fov > 100.f || Boom < 950. || Boom > 1300. ||
            (Sample && (Step < 30. || Step > 200.)) || !Pilot->ClearSight(Eye, Hull->Bounds.Origin) ||
            !PC->ProjectWorldLocationToScreen(Focus, Pixel) || FMath::Abs(Pixel.X - 960.) > 180. ||
            FMath::Abs(Pixel.Y - 540.) > 180.) return Fail(TEXT("lost moving chase view or landmark framing"));
        SectorMotionEye = Eye;
        const int32 Frame = SmokeStep * I::Frames + Sample / I::Stride;
        UE_LOG(LogFlightCatalog, Display, TEXT("DORBIT_SECTOR_FRAME %03d %s %s map=%u tick=%d hud=1"),
            Frame, Place.Name, bReverse ? TEXT("Reverse") : TEXT("Approach"), Place.Map, Sample);
        UE_LOG(LogFlightCatalog, Display, TEXT("Sector camera %03d eye=%s rot=%s fov=%.2f range=%.1f"),
            Frame, *Eye.ToString(), *PC->PlayerCameraManager->GetCameraRotation().ToString(), Fov,
            FVector::Dist(Eye, Focus));
        const FString File = FString::Printf(TEXT("SectorMotion-%lld/Frame-%03d.png"), MotionRun, Frame);
        FScreenshotRequest::RequestScreenshot(
            FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / File), false, false);
    }
    if (Sample != I::LastTick + 3) return;
    MotionTick = 0;
    if (++SmokeStep != Takes) return;
    UE_LOG(LogFlightCatalog, Display, TEXT("DORBIT_SECTOR_OK run=%lld takes=%d frames=%d"),
        MotionRun, Takes, Takes * I::Frames);
    bTest = false;
    UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, true);
}

// This editor-only gallery stages static subjects. No real pilot, server,
// persistent settings or input simulation participates in these frames.
void AFlightSector::CheckCatalog()
{
    namespace C = FlightCatalog;
    using namespace DorbitFlight;
    const auto& Selected = C::Selection();
    const int32 Shot = Selected.IsValidIndex(SmokeStep) ? Selected[SmokeStep] : 0;
    auto* PC = GetWorld()->GetFirstPlayerController();
    auto* Pilot = PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    auto Fail = [this, &Selected](const TCHAR* Reason)
    {
        UE_LOG(LogFlightCatalog, Error, TEXT("Catalog shot %d tick %d: %s"), Selected.IsValidIndex(SmokeStep) ? Selected[SmokeStep] : -1, MotionTick, Reason);
        bTest = false;
        FPlatformMisc::RequestExit(false);
    };
    if (Selected.IsEmpty()) return Fail(TEXT("no views selected"));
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

    const int32 ShipIndex = Shot / C::PerShip;
    const bool bPlace = Shot >= C::ShipShots;
    const bool bEnemy = !bPlace && ShipIndex >= C::Hulls;
    const uint32 HullIndex = !bPlace && !bEnemy ? uint32(ShipIndex) : Waymark;
    const int32 Angle = bPlace ? 0 : Shot % C::PerShip;
    const bool bReverse = bPlace && (Shot - C::ShipShots) % 2 != 0;
    const auto& Place = C::Places[bPlace ? (Shot - C::ShipShots) / 2 : 0];
    const int32 RoleIndex = bPlace ? int32(rosterSlot(Place.Map, 0).species) : bEnemy ? ShipIndex - C::Hulls : 0;
    const uint32 Map = bPlace ? Place.Map : C::Home[RoleIndex];
    const auto& Hull = ShipCatalog[HullIndex];
    const auto& Spec = ContactCatalog[RoleIndex];
    const FString Name = bPlace ? FString(Place.Name) :
        FString(UTF8_TO_TCHAR(bEnemy ? Spec.model : Hull.name)).Replace(TEXT(" "), TEXT(""));
    const TCHAR* ViewName = bPlace ? (bReverse ? TEXT("Reverse") : TEXT("Approach")) : C::Angles[Angle].Name;
    const FString Stem = FString::Printf(TEXT("%03d-%s-%s"), Shot, *Name, ViewName);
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
            const auto Site = SectorInspection::viewpoint(Map, bReverse);
            const auto Focus = C::At(Site.focus);
            Position = Focus + C::At(Site.axis) * Site.range;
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
    // A view range can start under a hull, skipping the chase warmup.
    const bool bFirstView = !SmokeStep || Selected[SmokeStep - 1] / C::PerShip != ShipIndex;
    if (Tick == 2 && (!Angle || bFirstView))
    {
        FAssetCompilingManager::Get().FinishAllCompilation();
        for (auto* Material : Subject->GetMaterials())
        {
            if (!Material || !Material->GetBaseMaterial()) return Fail(TEXT("missing material"));
            Material->GetBaseMaterial()->EnsureIsComplete();
        }
        IStreamingManager::Get().StreamAllResources(10.f);
    }
    const int32 Settle = Angle && !bFirstView ? 13 : 23;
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
        if (!FittingsMatch(bEnemy && Kind == Species::Harbinger, bEnemy && Kind == Species::ShieldDrone))
            return Fail(TEXT("contact fitting count or attachment"));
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
    if (++SmokeStep != Selected.Num()) return;
    UE_LOG(LogFlightCatalog, Display, TEXT("DORBIT_CATALOG_OK run=%lld shots=%d"), MotionRun, Selected.Num());
    bTest = false;
    UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, true);
}

void AFlightSector::StageGalleryHull(AFlightPilot& Pilot, uint32 Index)
{
    using namespace DorbitFlight;
    Pilot.ResetFlight();
    auto& Local = Pilot.Solo->pilot(0);
    const auto& Spec = ShipCatalog[Index];
    Local.model = Index;
    Local.hull = Local.maximumHull();
    Local.lasers = FMath::Min(Local.lasers, int32(Spec.lasers));
    Local.generators = Generators::stats(std::array<uint32, 1>{Generators::WardI}, Spec.speed, 0, 0);
    Local.shield = Local.generators.shield;
}

void AFlightSector::FailProbe(const TCHAR* Reason)
{
    UE_LOG(LogFlightCatalog, Error, TEXT("Gallery probe %d take %d tick %d: %s"),
        int32(Probe), SmokeStep, MotionTick, Reason);
    bTest = false;
    FPlatformMisc::RequestExit(false);
}

void AFlightSector::CheckGalleryProbe()
{
    auto* PC = GetWorld()->GetFirstPlayerController();
    auto* Pilot = PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    const float Limit = Probe == EProbe::Haven ? 12.f : Probe == EProbe::Contact ? 15.f : 75.f;
    if (TimeInFlight > Limit) return FailProbe(TEXT("timeout"));
    if (!Pilot || TimeInFlight < 1.f) return;
    auto* HUD = Cast<AFlightHUD>(PC->GetHUD());
    if (!bAssetsReady || !bGallery || !Pilot->Solo || Pilot->Guest || Pilot->Link ||
        !Pilot->Menu.Path.IsEmpty() || !Pilot->Deck.Path.IsEmpty() || Pilot->GetFlightSector().Get() != this ||
        !FMath::IsNearlyEqual(GetWorld()->GetDeltaSeconds(), 1.f / 60.f, .00001f) || !HUD || !HUD->bShowHUD ||
        !PC->PlayerCameraManager || PC->GetViewTarget() != Pilot || Pilot->IsInspecting() || Pilot->IsHUDHidden())
        return FailProbe(TEXT("expected isolated 60 Hz smoke gallery and chase camera"));
    if (!SmokeStep && !MotionTick && !Pilot->bTrial) return FailProbe(TEXT("fresh smoke gallery required"));
    if (Probe == EProbe::Haven) return CheckHavenMotion(Pilot, PC, HUD);
    if (Probe == EProbe::Banking) return CheckBanking(Pilot, PC, HUD);
    CheckContactMotion(Pilot, PC, HUD);
}

// Use the real outer patrol and Vashar wave. Only setup skips time, before
// the pilot tick takes over both the encounter and the ordinary flight HUD.
void AFlightSector::CheckContactMotion(AFlightPilot* Pilot, APlayerController* PC, AFlightHUD* HUD)
{
    using namespace DorbitFlight;
    namespace G = DorbitFlight::GalaxyGates;
    const bool bArena = SmokeStep == 1;
    const uint32 Map = bArena ? G::Vashar : 1;
    const auto Kind = bArena ? Species::Shardling : Species::Skirmisher;
    const auto& Spec = ContactCatalog[uint32(Kind)];
    const int32 Tick = MotionTick++;
    if (!Tick)
    {
        StageGalleryHull(*Pilot, Waymark);
        Pilot->bGalleryProbe = true;
        Pilot->bTrial = false;
        auto& World = *Pilot->Solo;
        World.seed(5489u);
        auto& Local = World.pilot(0);
        Local.laserSlots = {3, 3, 3, 3}; // Tern III, gallery Pulse II
        Local.fittedDamage = LaserBay::damage(Local.laserSlots, 0);
        if (bArena)
        {
            uint32 Revision = 0;
            auto& Run = World.gates.run;
            Local.gates.gates[0].parts = G::Catalog[0].cost;
            if (Run.request(G::Action::Assemble, Map, 1, true, 1, Revision, Local.gates) != G::Result::Ok ||
                Run.jump(World.gates.keys[0], {0, Map, G::Catalog[0].portal, true, false, 0}) != G::Result::Ok)
                return FailProbe(TEXT("arena entry"));
            Ship Ships[Capacity]{Pilot->Drive.Ship};
            Ships[0].map = Map;
            Input Commands[Capacity]{};
            Commands[0].life = Ships[0].life;
            for (unsigned I = 0; I < G::FirstDelay; ++I) World.advance(Ships, Commands, {});
            if (World.view(0).gate.phase != G::Phase::Fighting) return FailProbe(TEXT("missing first wave"));
        }
        else World.locate(0, Map);

        const auto Point = World.fight(0).enemies[0].position;
        // Look up at the lit face of M2 or away from Vashar's rift.
        const FVector Aim = bArena ? FVector(-1., 0., 0.) : FVector(3550., 2000., 1450.).GetSafeNormal();
        Pilot->TourPose(FVector(Point.x, Point.y, Point.z) - Aim * 27900., Aim.Rotation());
        Pilot->Drive.Ship.map = Map;
        PC->PlayerCameraManager->SetGameCameraCutThisFrame();
    }
    if (Tick == 4)
    {
        FAssetCompilingManager::Get().FinishAllCompilation();
        IStreamingManager::Get().StreamAllResources(10.f);
    }
    if (Tick < 20) return;
    auto Key = [PC](const FKey& Button, bool bDown)
    {
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(Button, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
    };
    if (Tick == 24 || Tick == 82) Key(EKeys::D, Tick == 24);
    if (Tick == 40) PC->SetMouseLocation(960, 540);
    if (Tick == 40 || Tick == 44) Key(EKeys::Tab, Tick == 40);
    if (Tick == 64 || Tick == 68) Key(EKeys::SpaceBar, Tick == 64);

    const int32 Frame = SmokeStep * 120 + (Tick - 20) / 2;
    if (Tick < 260 && Tick % 2 == 0)
    {
        HUD->bProbeBarDrawn = false;
        const FString File = FString::Printf(TEXT("ContactMotion-%lld/Frame-%03d.png"), MotionRun, Frame);
        FScreenshotRequest::RequestScreenshot(
            FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / File), false, false);
    }
    // The pilot ticks after the sector. Check each completed capture on the next tick.
    if (Tick < 260 && Tick % 2)
    {
        int32 W = 0, H = 0;
        PC->GetViewportSize(W, H);
        const auto& View = Pilot->Combat.View;
        const auto& Unit = View.contacts[0];
        const auto* Mesh = Contacts.IsEmpty() ? nullptr : Contacts[0].Get();
        const FString Name = UTF8_TO_TCHAR(Spec.model);
        if (W != 1920 || H != 1080 || !HUD->bProbeBarDrawn || !Pilot->ShowRadar() ||
            Pilot->Drive.Ship.map != Map || VisibleSector != Map || !validRoster(View, Map) ||
            Unit.species != Kind || !Mesh || !Mesh->GetStaticMesh() || Mesh->GetStaticMesh()->GetName() != Name ||
            Mesh->IsVisible() != Unit.available()) return FailProbe(TEXT("wrong HUD, roster or mesh"));
        FVector2D Pixel;
        float Radius;
        if (!Unit.respawn && (!Pilot->ProjectContact(*PC, 1, Pixel, Radius) ||
            FVector::Dist(Pilot->Drive.Position(), TargetPosition(1)) > 31000.))
            return FailProbe(TEXT("lost contact or range"));
        // Tab sets the combat lock independently of the navigation chart.
        if (Tick >= 49 && !Unit.respawn && (!Pilot->HasTarget() || Pilot->Combat.Selected != 1))
            return FailProbe(TEXT("lost combat lock"));

        const int32 Break = bArena ? 121 : 95;
        const int32 Kill = bArena ? 199 : 147;
        const TCHAR* Cue = Tick == 21 ? TEXT("Free") : Tick == 49 ? TEXT("Lock") : Tick == 69 ? TEXT("Shield") :
            Tick == Break ? TEXT("Break") : Tick == Break + 26 ? TEXT("Hull") : Tick == Kill ? TEXT("Kill") : nullptr;
        if (!Cue) return;
        if (Tick < 69)
        {
            if (View.shots || Pilot->HasTarget() != (Tick == 49) || Unit.shield != Spec.shield || Unit.hull != Spec.hull)
                return FailProbe(TEXT("expected full-strength contact before fire"));
        }
        else if (View.shots != uint32(1 + (Tick - 69) / 26) || View.shotTarget != 1 || ImpactTarget != 1 ||
            PulseAge >= .18f || !bShowBeams || Beams.Num() != 2 || !Beams[0]->IsVisible() || !Beams[1]->IsVisible() ||
            bShieldStrike != (Tick <= Break) || bShieldBreak != (Tick == Break) || bDetonating != (Tick == Kill) ||
            (Unit.shield > 0) != (Tick == 69) || (Unit.hull == 0) != (Tick == Kill) ||
            (Tick == Kill && (!Unit.respawn || View.kills != 1 || Pilot->HasTarget() || Pilot->Combat.bAuto)))
            return FailProbe(TEXT("unexpected volley, damage, impact or destruction"));
        UE_LOG(LogFlightCatalog, Display, TEXT("DORBIT_CONTACT_CUE frame=%03d %s %s shots=%u shield=%.0f hull=%.0f"),
            Frame, *Name, Cue, View.shots, Unit.shield, Unit.hull);
    }
    if (Tick != 262) return;
    MotionTick = 0;
    if (++SmokeStep < 2) return;
    UE_LOG(LogFlightCatalog, Display, TEXT("DORBIT_CONTACT_OK run=%lld frames=240"), MotionRun);
    bTest = false;
    UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, true);
}

// Cross the Sentinel's sightline from each side. Stage the starting pose
// and lock, then let the pilot tick drive the bank, zoom, beams and HUD.
void AFlightSector::CheckBanking(AFlightPilot* Pilot, APlayerController* PC, AFlightHUD* HUD)
{
    using namespace DorbitFlight;
    const uint32 Index = uint32(SmokeStep / 2);
    const int32 Side = SmokeStep % 2 ? 1 : -1;
    const auto Steer = [PC, Side](bool bDown)
    {
        for (const FKey& Key : {EKeys::LeftShift, Side > 0 ? EKeys::D : EKeys::A})
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
    };
    const int32 Tick = MotionTick++;
    constexpr int32 Capture = 150; // Even the 80 m/s Breakline reaches full speed after 120 input ticks.
    if (!Tick)
    {
        StageGalleryHull(*Pilot, Index);
        Pilot->bGalleryProbe = true;
        Pilot->bTrial = false;
        Pilot->TourPose(FVector(-12500., -10500. * Side, 2400.), FRotator::ZeroRotator);
        PC->PlayerCameraManager->SetGameCameraCutThisFrame();
    }
    if (Tick == 4)
    {
        FAssetCompilingManager::Get().FinishAllCompilation();
        IStreamingManager::Get().StreamAllResources(10.f);
        Steer(true);
    }
    if (Tick == Capture - 4)
    {
        Pilot->SelectTarget(1);
        Pilot->ToggleFire();
    }
    if (Tick < Capture) return;
    const FString Name = UTF8_TO_TCHAR(ShipCatalog[Index].name);
    const FString Stem = FString::Printf(TEXT("%02d-%s-%s"), SmokeStep, *Name, Side < 0 ? TEXT("Left") : TEXT("Right"));
    if (Tick == Capture)
    {
        HUD->bProbeBarDrawn = false;
        const FString File = FString::Printf(TEXT("Banking-%lld/%s.png"), MotionRun, *Stem);
        FScreenshotRequest::RequestScreenshot(
            FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / File), false, false);
    }
    // The pilot ticks after the sector. Inspect the completed capture frame.
    if (Tick == Capture + 1)
    {
        Steer(false);
        int32 W = 0, H = 0;
        PC->GetViewportSize(W, H);
        const auto* Hull = Pilot->HullMesh.Get();
        const auto& Ship = Pilot->Drive.Ship;
        const auto& View = Pilot->Combat.View;
        const FVector Eye = PC->PlayerCameraManager->GetCameraLocation();
        const float Fov = PC->PlayerCameraManager->GetFOVAngle();
        if (W != 1920 || H != 1080 || !HUD->bProbeBarDrawn || Ship.map || Ship.model != Index ||
            View.yard.active != Index || !Hull || !Hull->IsVisible() || !Hull->GetStaticMesh() ||
            Hull->GetStaticMesh()->GetName() != Name || !Pilot->ClearSight(Eye, Hull->Bounds.Origin))
            return FailProbe(TEXT("wrong viewport, HUD or hull"));
        const int32 Ports = GetExhausts(Index).Num();
        if (!Ports || Ports > Jets.Num()) return FailProbe(TEXT("invalid exhaust count"));
        for (int32 I = 0; I < Jets.Num(); ++I)
            if (Jets[I]->IsVisible() != (I < Ports)) return FailProbe(TEXT("incorrect nozzle visibility"));
        const double Roll = Hull->GetRelativeRotation().Roll;
        if (!Ship.boost || Throttle < .99f || Roll * Side < 13. ||
            FMath::Abs(Pilot->SpeedMetres() - Pilot->Solo->pilot(0).generators.boost) > .05 ||
            Fov < 105.f || Fov > 106.f) return FailProbe(TEXT("missing full boost, bank or lens change"));
        FVector2D Target;
        float Radius;
        if (!Pilot->HasTarget() || !Pilot->ProjectContact(*PC, 1, Target, Radius) || View.shots != 1 ||
            View.shotTarget != 1 || PulseAge >= .18f || !bShowBeams || Beams.Num() != 2 ||
            !Beams[0]->IsVisible() || !Beams[1]->IsVisible()) return FailProbe(TEXT("missing lock or laser pulse"));
        UE_LOG(LogFlightCatalog, Display, TEXT("DORBIT_BANK_SHOT %s boost=1 fire=1 bar=1"), *Stem);
        UE_LOG(LogFlightCatalog, Display, TEXT("Bank camera %s eye=%s fov=%.2f roll=%.2f mps=%.2f target=%s"),
            *Stem, *Eye.ToString(), Fov, Roll, Pilot->SpeedMetres(), *Target.ToString());
    }
    if (Tick != Capture + 3) return;
    MotionTick = 0;
    if (++SmokeStep != 2 * int32(ShipCatalog.size())) return;
    UE_LOG(LogFlightCatalog, Display, TEXT("DORBIT_BANK_OK run=%lld shots=%d"), MotionRun, SmokeStep);
    bTest = false;
    UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, true);
}

// Stage only the smoke gallery model, second berth and opening cue.
// FindSector makes the normal pilot tick follow this sector. Observe its
// completed camera and HUD on the following tick, including the handoff.
void AFlightSector::CheckHavenMotion(AFlightPilot* Pilot, APlayerController* PC, AFlightHUD* HUD)
{
    using namespace DorbitFlight;
    const float Delta = GetWorld()->GetDeltaSeconds();
    constexpr uint32 HavenIndex = 9;
    constexpr int32 Settle = 24, Ticks = 300;
    static_assert(FBayDeparture::Duration * 60. == 255.);
    const FVector Berth(0., 480., 0.); // Slot 1 of the two-column row in Encounter.
    const int32 Tick = MotionTick++;
    if (!Tick)
    {
        if (Pilot->DepartureShot.Active()) return FailProbe(TEXT("fresh smoke gallery required"));
        StageGalleryHull(*Pilot, HavenIndex);
        Pilot->Drive.Ship.y = float(Berth.Y);
    }
    if (Tick == 4)
    {
        FAssetCompilingManager::Get().FinishAllCompilation();
        for (auto* Material : Pilot->HullMesh->GetMaterials())
        {
            if (!Material || !Material->GetBaseMaterial()) return FailProbe(TEXT("missing hull material"));
            Material->GetBaseMaterial()->EnsureIsComplete();
        }
        IStreamingManager::Get().StreamAllResources(10.f);
    }
    if (Tick < Settle) return;

    int32 W = 0, H = 0;
    PC->GetViewportSize(W, H);
    const auto* Hull = Pilot->HullMesh.Get();
    const auto& Ship = Pilot->Drive.Ship;
    if (W != 1920 || H != 1080 || !Hull || !Hull->IsVisible() || !Hull->GetStaticMesh() ||
        Hull->GetStaticMesh()->GetName() != TEXT("Havenframe") || GetExhausts(HavenIndex).IsEmpty() ||
        Pilot->Combat.View.yard.active != HavenIndex || Ship.model != HavenIndex || Ship.map || Ship.docked ||
        Ship.rescue || !Pilot->GetActorLocation().Equals(Berth, .5))
        return FailProbe(TEXT("expected visible Havenframe at berth 1"));

    const int32 Sample = Tick - Settle;
    auto& Shot = Pilot->DepartureShot;
    if (!Sample)
    {
        Pilot->bGalleryProbe = true;
        Pilot->bTrial = false;
        Shot.Berth = Berth;
        Shot.Age = -double(Delta); // Pilot::Tick advances once before the first rendered frame.
        PC->PlayerCameraManager->SetGameCameraCutThisFrame();
    }
    else
    {
        const int32 Previous = Sample - 1;
        const bool bFlight = Previous >= 255;
        const FVector Eye = PC->PlayerCameraManager->GetCameraLocation();
        if (Shot.Active() == bFlight || HUD->bProbeBarDrawn != bFlight ||
            FMath::Abs(Shot.Age - FMath::Min(Previous, 255) / 60.) > .0001)
            return FailProbe(TEXT("interrupted launch or incorrect quickbar transition"));
        if (!bFlight && !Eye.Equals(Shot.Eye, 1.)) return FailProbe(TEXT("departure camera mismatch"));
        if (bFlight)
        {
            const FRotator Chase(FMath::RadiansToDegrees(-.12), 0., 0.);
            const FVector End = Berth + FVector(0., -479., 252.) - Chase.Vector() * (1060. + FBayDeparture::Setback(HavenIndex));
            if (!Eye.Equals(End, 1.) || !Hull->GetComponentLocation().Equals(Berth, 1.))
                return FailProbe(TEXT("Havenframe did not settle into chase"));
        }
        if (Previous < Ticks && Previous % 2 == 0)
            UE_LOG(LogFlightCatalog, Display, TEXT("DORBIT_HAVEN_FRAME %03d tick=%d bar=%d"),
                Previous / 2, Previous, int32(HUD->bProbeBarDrawn));
    }
    HUD->bProbeBarDrawn = false;
    if (Sample < Ticks && Sample % 2 == 0)
    {
        const FString File = FString::Printf(TEXT("Haven-%lld/Launch-%03d.png"), MotionRun, Sample / 2);
        FScreenshotRequest::RequestScreenshot(
            FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / File), false, false);
    }
    if (Sample != Ticks + 1) return;
    UE_LOG(LogFlightCatalog, Display, TEXT("DORBIT_HAVEN_OK run=%lld model=Havenframe slot=1 frames=150"), MotionRun);
    bTest = false;
    UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, true);
}
#endif
