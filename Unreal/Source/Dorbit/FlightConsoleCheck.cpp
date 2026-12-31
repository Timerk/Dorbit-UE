#include "FlightSector.h"

#if WITH_EDITOR
#include "FlightPilot.h"
#include "FlightViewportClient.h"
#include "DynamicRHI.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "UnrealClient.h"

bool AFlightSector::CheckConsoleViewport(AFlightPilot& P,APlayerController& PC,uint64 Run,int Tick)
{
    auto* Client=Cast<UFlightViewportClient>(GetWorld()->GetGameViewport());
    if (!Client || Client->bDisableWorldRendering)
    {
        FailProbe(TEXT("Console viewport missing or world rendering left disabled"));
        return true;
    }

    // Discard the first 30 frames after each change. No screenshot readbacks
    // while sampling. The fixed simulation delta is not a frame timer.
    constexpr int Pages[]={Station::Overview,int(EServicePanel::Shipyard),
        int(EServicePanel::Lasers),int(EServicePanel::Foundry)};
    constexpr int Frames=80;
    const int Index=Tick/Frames, Frame=Tick%Frames;
    const double Now=FPlatformTime::Seconds(), Elapsed=Now-ConsoleFrameStart;
    ConsoleFrameStart=Now;
    P.Console.now=JourneyTick/60.;
    if (Index<int(UE_ARRAY_COUNT(Pages)))
    {
        const int PageId=Pages[Index];
        if (!Frame)
        {
            P.bGalleryBareHull=false;
            P.bStation=false;
            P.ShipIndex=6;
            if (PageId!=Station::Overview) P.OpenConsolePanel(PageId);
        }
        if (PageId!=P.ConsolePage() || !Client->SkippedLastView())
        {
            FailProbe(TEXT("Expected opaque console"));
            return true;
        }
        P.ViewerYaw=(Index==0 ? 86. : 140.)+.05*Frame;
        P.UpdateShipViewer(PC);
        if (Frame>=30)
            UE_LOG(LogTemp,Display,TEXT("DORBIT_VIEW,%d,%d,%.5f,%.5f"),Index,Frame,
                FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()),Elapsed*1000.);
        return true;
    }

    // Reveal the first frame directly, then reopen Overview and launch with doors.
    // This staged pilot never polls input, simulates a flight or writes a save.
    const int Step=Tick-int(UE_ARRAY_COUNT(Pages))*Frames;
    const bool ExpectCovered=Step==0 || (Step>2 && Step<=20);
    if (Client->SkippedLastView()!=ExpectCovered)
    {
        FailProbe(TEXT("Flight view not restored on the reveal frame"));
        return true;
    }
    if (Step==0 || Step==20)
    {
        P.bStation=false;
        P.FirstFlight.Stage=FFirstFlight::EStage::Flying;
        P.Drive.Ship.docked=0;
        if (Step==20) P.Console.launch=GetWorld()->GetTimeSeconds();
    }
    if (Step==2)
    {
        P.FirstFlight.Stage=FFirstFlight::EStage::Ready;
        P.Drive.Ship.docked=1;
    }
    P.UpdateShipViewer(PC);
    if (Step==0 || Step==12 || Step==20 || Step==21 || Step==26 || Step==32 || Step==44 || Step==56 || Step==80)
    {
        const FString File=FString::Printf(TEXT("Console-%llu/Launch/Door-%03d.png"),Run,Step);
        FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/File),false,false);
    }
    return Step<=80;
}
#endif
