#include "FlightSector.h"

#if WITH_EDITOR
#include "FlightPilot.h"
#include "SectorWorld.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "UnrealClient.h"

// Three staged gallery takes through the usual contact, damage and pulse paths.
// No combat simulation, save, network connection or camera override.
void AFlightSector::CheckBlastMotion()
{
    using namespace DorbitFlight;
    auto* PC = GetWorld()->GetFirstPlayerController();
    auto* Pilot = PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    auto Fail = [this](const TCHAR* Reason)
    {
        UE_LOG(LogTemp, Error, TEXT("Blast take failed at tick %d: %s"), MotionTick, Reason);
        bTest = false;
        FPlatformMisc::RequestExit(false);
    };
    if (TimeInFlight > 16.f) return Fail(TEXT("timeout"));
    if (!Pilot || TimeInFlight < 1.f) return;
    if (!bAssetsReady || !Pilot->Solo || Pilot->Guest || Pilot->Link ||
        !Pilot->Menu.Path.IsEmpty() || !Pilot->Deck.Path.IsEmpty() || !PC->PlayerCameraManager ||
        !PC->GetHUD() || !PC->GetHUD()->bShowHUD || Pilot->IsHUDHidden() || PC->GetViewTarget() != Pilot)
        return Fail(TEXT("expected the offline gallery and flight HUD"));

    // The sky tracks the previous camera pose. Let it settle after the M2
    // cut without advancing the recorded timeline or dropping a frame.
    constexpr int32 Settle = 12;
    const int32 Elapsed = MotionTick++ - 20;
    const int32 Tick = Elapsed < 600 ? Elapsed : FMath::Max(600, Elapsed - Settle);
    const FVector Origin(-16000., 0., 52000.);
    if (Tick == -20)
    {
        if (!Pilot->bTrial || !bGallery) return Fail(TEXT("unsaved gallery required"));
        Pilot->SetActorTickEnabled(false);
        Pilot->bTrial = bGallery = false;
        Pilot->Combat = {};
        Pilot->Combat.View = Pilot->Solo->view(0);
        Pilot->TourPose(Origin, FRotator::ZeroRotator);
        PC->PlayerCameraManager->SetGameCameraCutThisFrame();
    }
    if (Elapsed == 600 || Tick == 780)
    {
        if (Clouds->GetInstanceCount() || Embers->GetInstanceCount() || !Leaks.IsEmpty() ||
            Shrapnel[0]->GetInstanceCount()) return Fail(TEXT("unretired particles"));
        if (Tick == 780)
        {
            UE_LOG(LogTemp, Display, TEXT("DORBIT_BLAST_OK frames=390 hud=1"));
            FPlatformMisc::RequestExit(false);
            return;
        }
    }
    auto& View = Pilot->Combat.View;
    View.contacts = {};
    View.assault = {};
    const auto MaxHull = View.skills.hull(ShipCatalog[View.yard.active].hull);
    View.pilotHull = float(MaxHull * (Tick < 90 ? .24 : 1.));
    const auto Stage = [&](uint32 Id, Species Kind, FVector Offset, int32 Death, double Health)
    {
        auto& Unit = View.contacts[Id-1];
        const auto& Spec = ContactCatalog[uint32(Kind)];
        const FVector Point = Origin + Offset;
        Unit.id = Id;
        Unit.species = Kind;
        Unit.life = 1;
        Unit.position = Vector{Point.X, Point.Y, Point.Z};
        Unit.facing = Vector{-.72,.69,.08};
        Unit.hull = Tick < Death ? float(Spec.hull * Health) : 0.f;
        Unit.respawn = Tick >= Death;
    };
    constexpr uint32 Boss = WorldContacts + 1;
    const bool bSecond = Tick >= 192;
    const bool bDaylight = Tick >= 600;
    if (bDaylight)
    {
        // Match the M2 contact probe's bright disc and 279 m engagement.
        const auto Home = rosterSlot(1, 0).position;
        const FVector Point(Home.x, Home.y, Home.z);
        const FVector Aim = FVector(3550.,2000.,1450.).GetSafeNormal();
        if (Elapsed == 600)
        {
            ShowSector(1);
            Pilot->DisplayedMap = 1;
            Pilot->TourPose(Point - Aim * 27900., Aim.Rotation());
            Pilot->Drive.Ship.map = 1;
            PC->PlayerCameraManager->SetGameCameraCutThisFrame();
        }
        Stage(1, Species::Skirmisher, Point-Origin, 624, 1.);
    }
    else if (!bSecond)
    {
        Stage(2, Species::Scout, {7200.,-1630.,280.}, 50, 1.);
        Stage(3, Species::Heavy, {8900.,1450.,420.}, 76, .23);
        if (Tick >= 12 && Tick < 38)
        {
            auto& Heavy = View.contacts[2];
            Heavy.incoming = 1;
            const FVector Tip = Origin + FVector(8900.,1450.,420.) * ((38-Tick)/26.);
            Heavy.bolts[0] = Vector{Tip.X,Tip.Y,Tip.Z};
        }
    }
    else
    {
        if (Tick == 192) ClearCombatFX();
        Stage(Boss, Species::Harbinger, {20100.,0.,450.}, 316, Tick < 272 ? 1. : .21);
        if (Tick < 272)
        {
            View.assault.phase = Assault::Phase::Fighting;
            View.assault.stage = Assault::Stage::Barrier;
            View.contacts[Boss-1].shield = 30000.f;
            Stage(Boss+2, Species::ShieldDrone, {17600.,-7500.,2480.}, 272, 1.);
            Stage(Boss+3, Species::ShieldDrone, {16700.,6120.,-1250.}, 272, 1.);
            Stage(Boss+4, Species::ShieldDrone, {23800.,6800.,3800.}, 272, 1.);
        }
        else if (Tick < 316)
        {
            View.assault.phase = Assault::Phase::Fighting;
            View.assault.stage = Assault::Stage::Exposed;
        }
    }
    ShowAssault(View, Tick == 192);
    for (const auto& Unit : View.contacts)
        if (Unit.id) MoveTarget(Unit, FVector(Unit.position.x,Unit.position.y,Unit.position.z), FVector(-.72,.69,.08));
    // The frozen pilot cannot refresh radar pins through PresentCombat.
    Pilot->RefreshChart();
    int32 Hostiles = 0;
    for (const auto& Pin : Pilot->Chart.Pins)
        if (Pin.Key.kind == DorbitFlight::Navigation::Kind::Hostile) ++Hostiles;
    int32 Expected = 0;
    for (const auto& Unit : View.contacts)
        if (Unit.available()) ++Expected;
    if (!Pilot->ShowRadar() || Hostiles != Expected) return Fail(TEXT("stale radar contacts"));
    const FVector Muzzle = Pilot->GetActorLocation() + Pilot->GetActorForwardVector() * 70.;
    const auto HasBlast = [this](uint32 Id)
    {
        for (const auto& Blast : Blasts.Slots)
            if (Blast.Id == Id) return true;
        return false;
    };
    if (Tick == 50 || Tick == 76 || Tick == 212 || Tick == 252 || Tick == 276 || Tick == 316 || Tick == 624)
    {
        const uint32 Id = bDaylight ? 1 : bSecond ? Boss : Tick == 50 ? 2 : 3;
        const auto Impact = View.contacts[Id-1].respawn ? EFlightImpact::Destruction :
            Tick == 276 ? EFlightImpact::Hull : EFlightImpact::Shield;
        FireLaser(Id, Muzzle, TargetPosition(Id), Impact, true, Pilot->Pulse);
        if (Impact == EFlightImpact::Destruction && !HasBlast(Id)) return Fail(TEXT("missing breakup"));
        if (Impact == EFlightImpact::Shield && (!bBarrierHit || Shield->IsVisible())) return Fail(TEXT("barrier contact"));
    }
    TrackLaser(Muzzle, Pilot->GetActorRightVector());
    if (Tick == 78 && (!HasBlast(2) || !HasBlast(3) || ShowingKillFlash(2) || !ShowingKillFlash(3)))
        return Fail(TEXT("overwritten kill or delayed loot"));
    if (Tick == 34 && Leaks.IsEmpty()) return Fail(TEXT("missing hull vent"));
    if (Tick == 102 && !Leaks.IsEmpty()) return Fail(TEXT("repair did not clear smoke"));
    if (Tick == 452 && !Clouds->GetInstanceCount()) return Fail(TEXT("missing aftermath"));
    if (Tick == 438 && !bReduceMotion && !Embers->GetInstanceCount()) return Fail(TEXT("missing coasting embers"));
    if (Embers->GetInstanceCount() > FlightBreakup::Capacity*80 + FlightBreakup::TrailLimit*5)
        return Fail(TEXT("spark budget exceeded"));
    if (Tick < 0 || Tick % 2 || (bDaylight && Elapsed < 600 + Settle)) return;
    const auto File = FString::Printf(TEXT("Blast-%lld/Frame-%03d.png"), MotionRun, Tick / 2);
    FScreenshotRequest::RequestScreenshot(
        FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / File), false, false);
}
#endif
