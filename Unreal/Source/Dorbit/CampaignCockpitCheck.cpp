#include "CampaignCockpitCheck.h"

#if !UE_BUILD_SHIPPING
#include "FlightPilot.h"
#include "FlightSector.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Misc/App.h"
#include "UnrealClient.h"

bool FCampaignCockpitCheck::Start(const FString& Route)
{
    uint64 Run = 0;
    FString Folder;
    Channel = Route;
    const auto* Args = FCommandLine::Get();
    if (!FApp::IsUnattended() || !FParse::Param(Args,TEXT("RenderOffscreen")) ||
        !FParse::Value(Args,TEXT("UserDir="),Folder) || Folder.IsEmpty() ||
        !FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()),Folder) ||
        !FParse::Value(Args,TEXT("DorbitJourneyId="),Run) || !Run ||
        !FParse::Value(Args,TEXT("DorbitCampaignPart="),Part) || Part < 0 || Part > 2 ||
        (Route != TEXT("Public") && Route != TEXT("Private"))) return false;
    const FString File = FPaths::ProjectSavedDir() / TEXT("DorbitUE/Automation/Crew") /
        LexToString(Run) / TEXT("guest.profile");
    return FPaths::FileExists(File) == (Part != 0);
}

void FCampaignCockpitCheck::Fail(const TCHAR* Reason)
{
    UE_LOG(LogTemp,Error,TEXT("DORBIT_COCKPIT_FAIL %s part=%d phase=%d frame=%d %s"),
        *Channel,Part,int32(Phase),Frames,Reason);
    Phase = EPhase::Done;
    FPlatformMisc::RequestExit(false);
}

void FCampaignCockpitCheck::Present(AFlightPilot& Pilot)
{
    const auto Before = Pilot.Combat.View.campaign.state;
    auto View = Pilot.Solo->view(0);
    Pilot.Guest->describe(View);
    if (!Pilot.bRadioReady || Before.step != View.campaign.state.step)
    {
        // The probe checks the current receipt, not real-time listening.
        // Leave the previous page only after its journal and HUD were drawn.
        Pilot.Radio.Clear();
        const auto Text = DorbitFlight::Campaign::radio(Before,View.campaign.state,!Pilot.bRadioReady,false);
        ExpectedCaption = UTF8_TO_TCHAR(Text.c_str());
    }
    const auto& Ship = Pilot.Drive.Ship;
    Pilot.SetActorLocationAndRotation(Pilot.Drive.Position(),FRotator(Ship.pitch,Ship.yaw,0.));
    Pilot.HullMesh->SetRelativeLocationAndRotation(FVector::ZeroVector,FRotator::ZeroRotator);
    Pilot.UpdateEscort(0.f);
    Pilot.PresentCombat(View);
    Objective = Journal = -1;
    Meter = DorbitFlight::Campaign::Channel::Unset;
    Wait = 4;
}

void FCampaignCockpitCheck::Finish(AFlightPilot& Pilot)
{
    auto& Guest = *Pilot.Guest;
    if (!Guest.settle(Pilot.Solo->pilot(0),true) || !Flight.verified(Guest) ||
        FScreenshotRequest::IsScreenshotRequested()) return Fail(TEXT("save or capture"));
    const auto& State = Guest.profile.campaign;
    if (Part == 0 ? State.step != Flight.Resume : !State.complete() || State.channel != Flight.ending)
        return Fail(TEXT("final state"));
    UE_LOG(LogTemp,Display,TEXT("DORBIT_COCKPIT_OK %s part=%d step=%d revision=%u credits=%u"),
        *Channel,Part,int32(State.step),Guest.profile.revision,Guest.profile.credits);
    Phase = EPhase::Done;
    FPlatformMisc::RequestExit(false);
}

void FCampaignCockpitCheck::Tick(AFlightPilot& P,APlayerController& PC)
{
    using namespace DorbitFlight;
    using Event = CampaignCockpit::Event;
    if (Phase == EPhase::Done) return;
    if (++Frames > 2700 || !P.CanResetGuest() || !P.Escort || P.Link || !P.bCampaign ||
        !P.Menu.Path.IsEmpty() || P.bHideHUD || P.MainMenu.Visible()) return Fail(TEXT("offline writer or timeout"));
    const auto Key = [&](FKey Code,bool bDown)
    {
        PC.InputKey(FInputKeyEventArgs::CreateSimulated(Code,bDown ? IE_Pressed : IE_Released,bDown ? 1.f : 0.f));
    };
    const auto Press = [&](FKey Code,EPhase Next)
    {
        Journal = -1;
        Down = Code;
        Key(Code,true);
        Phase = Next;
        Wait = 3;
    };
    const auto Shot = [&](const FString& Name)
    {
        const auto File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / (Name+TEXT(".png")));
        FScreenshotRequest::RequestScreenshot(File,false,false);
    };
    // Only the station UI is live while the offline authority is paused.
    // Deliver through normal controller edges and journal order handling.
    P.StationInput(PC);
    if (P.Action || P.Weapon) return Fail(TEXT("unexpected order"));
    if (Down.IsValid())
    {
        Key(Down,false);
        Down = FKey();
    }
    if (Phase == EPhase::Replay && P.Radio.QueuedBriefing(FMath::Min(P.JournalPage,Campaign::Count-1))) bReplay = true;
    P.Radio.Tick(&P,P.bStation,P.Menu.bMuted);
    if (Wait > 0) { --Wait; return; }
    const auto& State = P.Guest->profile.campaign;
    const int32 Step = State.step;
    const int32 Entry = FMath::Min(Step,Campaign::Count-1);
    const auto& View = P.Combat.View;
    switch (Phase)
    {
    case EPhase::Start:
        if (!P.Sector.IsValid() || !Flight.begin(*P.Guest,Channel == TEXT("Public") ?
            Campaign::Channel::Public : Campaign::Channel::Private,Part)) return Fail(TEXT("entry state"));
        UE_LOG(LogTemp,Display,TEXT("DORBIT_COCKPIT_OPEN %s part=%d step=%d revision=%u credits=%u"),
            *Channel,Part,Step,P.Guest->profile.revision,P.Guest->profile.credits);
        Present(P);
        Phase = EPhase::Flight;
        break;
    case EPhase::Flight:
    {
        const auto* Caption = P.Radio.Caption();
        if (P.bStation || State != View.campaign.state || Objective != Step || !Caption ||
            Caption->Text != ExpectedCaption || (!Caption->bSeen && !View.campaign.intercept && !View.rescue))
            return Fail(TEXT("objective or caption"));
        if (!Step || Step == Flight.Resume || State.complete())
            Shot(!Step ? TEXT("Opening") : Step == Flight.Resume ? TEXT("Resume") :
                Part == 1 ? TEXT("EndingFlight") : TEXT("ReopenedFlight"));
        else if (Step == Campaign::index("nineteen") || Step == Campaign::index("open_channel"))
            Shot(FString::Printf(TEXT("Flight-%03d"),Step+1));
        Press(EKeys::L,EPhase::Journal);
        break;
    }
    case EPhase::Journal:
        if (!P.bStation || P.Panel != EServicePanel::Journal || Journal != Entry ||
            bActivePage != !State.complete()) return Fail(TEXT("journal"));
        if (State.complete())
        {
            if (!EndingText.Contains(Flight.ending == Campaign::Channel::Private ? TEXT("laughing") : TEXT("roll call")))
                return Fail(TEXT("debrief"));
            Shot(Part == 1 ? TEXT("Ending") : TEXT("Reopened"));
        }
        else Shot(FString::Printf(TEXT("Stage-%03d"),Step+1));
        bReplay = false;
        Press(EKeys::Home,EPhase::Replay);
        break;
    case EPhase::Replay:
        if (!bReplay || Journal != Entry) return Fail(TEXT("manual radio request"));
        if (!State.complete())
            UE_LOG(LogTemp,Display,TEXT("DORBIT_COCKPIT_PAGE %s %d %s revision=%u credits=%u"),
                *Channel,Step+1,UTF8_TO_TCHAR(Campaign::Steps[Step].id),View.revision,View.credits);
        if (Step == Flight.Resume || Part == 2) Press(EKeys::Up,EPhase::History);
        else Press(EKeys::L,EPhase::Close);
        break;
    case EPhase::History:
        if (Journal != Entry-1 || bActivePage) return Fail(TEXT("prior journal entry"));
        Shot(Part == 1 ? TEXT("History") : TEXT("ReopenedHistory"));
        Press(EKeys::End,EPhase::Latest);
        break;
    case EPhase::Latest:
        if (Journal != Entry || bActivePage != !State.complete()) return Fail(TEXT("latest entry"));
        Press(EKeys::L,EPhase::Close);
        break;
    case EPhase::Close:
        if (P.bStation) return Fail(TEXT("close journal"));
        if (State.complete()) return Finish(P);
        Phase = EPhase::Advance;
        break;
    case EPhase::Advance:
    {
        const auto Result = Flight.advance({P.Shapes.GetData(),P.Shapes.Num()},*P.Solo,*P.Guest,*P.Escort,P.Drive.Ship);
        if (Result == Event::Failed) return Fail(UTF8_TO_TCHAR(Flight.error));
        if (Result == Event::Ticking)
        {
            // Keep sector, hull and contact presentation on the same batch.
            Present(P);
            break;
        }
        if (Result == Event::Earned)
        {
            UE_LOG(LogTemp,Display,TEXT("DORBIT_COCKPIT_EARNED %s %d tick=%u revision=%u credits=%u"),
                *Channel,Step+1,P.Solo->campaignTick(),P.Guest->profile.revision,P.Guest->profile.credits);
            if (!Part && Step+1 == Flight.Resume) return Finish(P);
        }
        Present(P);
        Phase = Result == Event::Choice ? EPhase::Choice : EPhase::Flight;
        break;
    }
    case EPhase::Choice:
        if (Objective != 63 || !View.campaign.scanning || Meter != Flight.ending ||
            Campaign::channel(P.Drive.Ship) != Flight.ending || State.complete()) return Fail(TEXT("choice meter"));
        UE_LOG(LogTemp,Display,TEXT("DORBIT_COCKPIT_CHOICE %s"),*Channel);
        Shot(TEXT("Choice"));
        Phase = EPhase::Advance;
        Wait = 3;
        break;
    case EPhase::Done: break;
    }
}
#endif
