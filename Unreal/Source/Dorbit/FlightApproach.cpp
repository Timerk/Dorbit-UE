#include "FlightSector.h"
#if !UE_BUILD_SHIPPING
#include "FlightPilot.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UnrealClient.h"

// The wave and initial broadside are staged by CheckOutpost. From here on
// drive only through player input. Sample even on key-down and release ticks.
void AFlightSector::CheckApproach(AFlightPilot& Pilot, APlayerController& PC)
{
    using namespace DorbitFlight;
    const auto& Event = Pilot.Combat.View.assault;
    const auto& Guide = Pilot.Drive.Navigator;
    const auto& Ship = Pilot.Drive.Ship;
    const bool bBravo = ApproachStep >= 5;
    const auto& Lane = Assault::Emitters[bBravo ? 1 : 0];
    const FVector Centre(Lane.point.x, Lane.point.y, Lane.point.z);
    const double Range = FVector::Dist(Centre, Pilot.GetActorLocation()) * .01;
    const double Speed = Pilot.SpeedMetres();
    const auto& Hull = Pilot.HullMesh->Bounds;
    // Enclose even the tilted wreck, lowest mast corner and rotating ring.
    const double Gap = (FVector::Dist(Centre, Hull.Origin) - Hull.SphereRadius) * .01 - 24.;
    // Include departure from the first ring and passage near any other
    // lane. Do not lose that check when the selected destination changes.
    double FrameGap = 1.e9;
    const char* Nearest = Lane.name;
    for (const auto& Other : Assault::Emitters)
    {
        const FVector Origin(Other.point.x, Other.point.y, Other.point.z);
        const double Clearance = (FVector::Dist(Origin, Hull.Origin) - Hull.SphereRadius) * .01 - 24.;
        if (Clearance < FrameGap)
        {
            FrameGap = Clearance;
            Nearest = Other.name;
        }
    }
    ClosestGap = FMath::Min(ClosestGap, FrameGap);
    PeakSpeed = FMath::Max(PeakSpeed, Speed);
    const bool bSelected = Pilot.HasWaypoint() && Pilot.WaypointPosition().Equals(Centre);
    const auto Fail = [&] {
        UE_LOG(LogTemp, Error, TEXT("Approach failed step=%d tick=%d lanes=%u selected=%d status=%d range=%.2f speed=%.2f gap=%.2f nearest=%s frameGap=%.2f minGap=%.2f"),
            ApproachStep, MotionTick, unsigned(Event.lanes), int32(bSelected), int32(Guide.status()), Range, Speed, Gap,
            UTF8_TO_TCHAR(Nearest), FrameGap, ClosestGap);
        UKismetSystemLibrary::QuitGame(this, &PC, EQuitPreference::Quit, true);
    };
    if (Event.lanes != 4 || ClosestGap <= 0. || Hull.SphereRadius <= 0. || Ship.rescue ||
        (ApproachStep != 5 && !bSelected) || Guide.status() == FlightAutopilot::Status::Blocked) return Fail();

    const auto Shot = [](const FString& File) {
        FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / File), false, false);
    };
    if (MotionRun > 0 && MotionTick % 2 == 0)
        Shot(FString::Printf(TEXT("Approach-%lld/Frame-%04d.png"), MotionRun, MotionTick / 2));
    if (MotionTick % 15 == 0)
        UE_LOG(LogTemp, Display, TEXT("DORBIT_APPROACH tick=%d step=%d lane=%s state=%d range=%.2f speed=%.2f gap=%.2f"),
            MotionTick, ApproachStep, UTF8_TO_TCHAR(Lane.name), int32(Guide.status()), Range, Speed, Gap);
    ++MotionTick;
    ++ApproachTicks;
    const auto Key = [&](FKey Name, bool Down = true) {
        PC.InputKey(FInputKeyEventArgs::CreateSimulated(Name, Down ? IE_Pressed : IE_Released, Down ? 1.f : 0.f));
    };
    const auto Next = [&] { ++ApproachStep; ApproachTicks = 0; };
    switch (ApproachStep)
    {
    case 0:
        if (Range < 500. || Guide.enabled()) return Fail();
        if (ApproachTicks == 20) { Key(EKeys::P); Next(); }
        break;
    case 1: case 10:
        if (ApproachTicks == 1) Key(EKeys::P, false);
        if (Guide.enabled()) Next();
        else if (ApproachTicks > 6) return Fail();
        break;
    case 2: case 11:
        if (Guide.enabled()) break;
        if (Guide.status() != FlightAutopilot::Status::Arrived || PeakSpeed < 30. ||
            Speed >= 1. || Range < 40. || Range > 46.1) return Fail();
        UE_LOG(LogTemp, Display, TEXT("DORBIT_STOP lane=%s tick=%d range=%.2f peak=%.2f speed=%.2f minGap=%.2f allLanes=1"),
            UTF8_TO_TCHAR(Lane.name), MotionTick, Range, PeakSpeed, Speed, ClosestGap);
        Next();
        break;
    case 3: case 12:
        if (ApproachTicks == 29 && !MotionRun) Shot(bBravo ? TEXT("BravoArrival.png") : TEXT("DefenseArrival.png"));
        if (ApproachTicks == 60) { Pilot.bClearanceView = true; Next(); }
        break;
    case 4: case 13:
        if (ApproachTicks == 29 && !MotionRun) Shot(bBravo ? TEXT("BravoSide.png") : TEXT("AlphaSide.png"));
        if (ApproachTicks < 90) break;
        Pilot.bClearanceView = false;
        if (bBravo)
        {
            UE_LOG(LogTemp, Display, TEXT("DORBIT_APPROACH_OK frames=%d interrupted=1 steering=1"), (MotionTick + 1) / 2);
            ++SmokeStep;
            break;
        }
        Key(EKeys::LeftAlt);
        Key(EKeys::N);
        ClosestGap = 1.e9;
        PeakSpeed = 0.;
        Next();
        break;
    case 5:
        if (ApproachTicks == 1) { Key(EKeys::N, false); Key(EKeys::LeftAlt, false); }
        if (ApproachTicks < 15) break;
        if (!bSelected || Range < 300.) return Fail();
        Key(EKeys::P);
        Next();
        break;
    case 6:
        if (ApproachTicks == 1) Key(EKeys::P, false);
        if (Guide.enabled() && Speed > 35.) { Key(EKeys::D); Next(); }
        break;
    case 7:
        if (ApproachTicks < 16) break;
        if (Guide.enabled()) return Fail();
        Key(EKeys::D, false);
        Heading = Pilot.GetActorRotation().Yaw;
        Key(EKeys::RightMouseButton);
        Next();
        break;
    case 8:
        if (ApproachTicks >= 3 && ApproachTicks <= 14)
            PC.InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::MouseX, IE_Axis, 12.f, 1));
        if (ApproachTicks == 20) { Key(EKeys::RightMouseButton, false); Next(); }
        break;
    case 9:
        if (ApproachTicks < 25) break;
        if (Guide.enabled() || FMath::Abs(FMath::FindDeltaAngleDegrees(Heading, Pilot.GetActorRotation().Yaw)) < 2.) return Fail();
        Key(EKeys::P);
        Next();
        break;
    }
}
#endif
