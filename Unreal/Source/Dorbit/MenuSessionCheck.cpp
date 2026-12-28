#include "MenuSessionCheck.h"

#if WITH_EDITOR
#include "FlightLink.h"
#include "FlightPilot.h"
#include "SectorWorld.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/OutputDeviceRedirector.h"

DEFINE_LOG_CATEGORY_STATIC(LogMenuSession, Log, All);

bool FMenuSessionCheck::Start(const FString& Mode, bool bDirect)
{
    bRejected = Mode == TEXT("rejected");
    bLost = Mode == TEXT("lost");
    const TCHAR* Args = FCommandLine::Get();
    FString UserDir, OtherCheck;
    uint64 GuestId = 0;
    int32 Number = 0;
    if ((!bRejected && !bLost && Mode != TEXT("accepted")) || bDirect ||
        !FApp::IsUnattended() || !FApp::CanEverRender() ||
        !FParse::Value(Args, TEXT("UserDir="), UserDir) || UserDir.IsEmpty() ||
        !FParse::Value(Args, TEXT("DorbitJourneyId="), GuestId) || !GuestId ||
        FParse::Value(Args, TEXT("DorbitIssued="), OtherCheck) ||
        FParse::Param(Args, TEXT("DorbitMenu")) || FParse::Param(Args, TEXT("DorbitPairTest")) ||
        FPlatformMisc::GetEnvironmentVariable(TEXT("DORBIT_PILOT_FILE")).IsEmpty() ||
        !FParse::Value(Args, TEXT("DorbitSessionPort="), Port) ||
        !LexTryParseString(Number, *Port) || Number < 1 || Number > 65535 || Port != LexToString(Number))
    {
        Finish(TEXT("Invalid menu session check configuration"));
        return false;
    }
    Deadline = FPlatformTime::Seconds() + 60.;
    return true;
}

void FMenuSessionCheck::Finish(const TCHAR* Error)
{
    if (Error)
    {
        UE_LOG(LogMenuSession, Error, TEXT("%s at step %d"), Error, int32(Step));
    }
    else
    {
        UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_RESUMED_OK"));
    }
    Step = EStep::Done;
    FPlatformMisc::RequestExit(false);
}

// Observe the normal input path after PollInput. Each simulated press and
// release goes through the controller on a separate frame.
void FMenuSessionCheck::Tick(AFlightPilot& Pilot, APlayerController& PC)
{
    using Page = FFlightLaunch::EPage;
    if (Step == EStep::Done) return;
    if (FPlatformTime::Seconds() >= Deadline) return Finish(TEXT("Menu session timed out"));
    const auto& Menu = Pilot.MainMenu;
    if (!Menu.bEnabled || Menu.bProbe || !Pilot.Menu.Path.IsEmpty() || Pilot.bSaveError)
        return Finish(TEXT("Menu session isolation or guest save failed"));
    if (Solo && (Pilot.Solo.Get() != Solo || !Guest.IsValid() || Guest.Pin() != Pilot.Guest ||
        (Step != EStep::Resumed && Solo->campaignTick() != GuestTick)))
        return Finish(TEXT("Parked guest changed"));
    // Keep the menu's attempt just long enough to inspect closure after
    // PollLaunch clears it, even if the response arrives on key release.
    if (Step == EStep::Joining && !Attempt)
    {
        Attempt = Pilot.Joining;
        if (!Attempt || Menu.Page != Page::Connecting || !Attempt->bIssued ||
            !Attempt->bCredentialReady || Attempt->Profile.IsValid())
            return Finish(TEXT("Expected issued menu connection"));
    }

    const auto Key = [&](FKey Name, bool bDown)
    {
        PC.InputKey(FInputKeyEventArgs::CreateSimulated(Name, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
    };
    if (Release.IsValid())
    {
        Key(Release, false);
        Release = FKey();
        return;
    }
    const auto Tap = [&](FKey Name, EStep Next)
    {
        Key(Name, true);
        Release = Name;
        Step = Next;
    };
    const auto At = [&](Page Expected, int32 Row) { return Menu.Page == Expected && Menu.Row == Row; };
    const auto& Link = Pilot.Link;
    switch (Step)
    {
    case EStep::Launch:
        if (Pilot.GetGameTimeSinceCreation() < .8f) return;
        if (!At(Page::Home, 0) || Pilot.Guest || Pilot.Solo || Link || Pilot.Joining)
            return Finish(TEXT("Expected fresh main menu"));
        Tap(EKeys::Enter, EStep::Guest);
        break;
    case EStep::Guest:
        if (Menu.Visible() || !Pilot.Guest || !Pilot.Solo || Link) return Finish(TEXT("Guest launch failed"));
        if (Menu.bReleasing) return;
        Key(EKeys::W, true);
        Step = EStep::Thrust;
        break;
    case EStep::Thrust:
        if (Pilot.Drive.Ship.x < 100.) return;
        Key(EKeys::W, false);
        Tap(EKeys::F7, EStep::Park);
        break;
    case EStep::Park:
        if (!At(Page::Home, 0) || !Pilot.Guest || !Pilot.Solo || Link || Pilot.Drive.Ship.vx <= 0.)
            return Finish(TEXT("F7 did not pause a moving guest"));
        Guest = Pilot.Guest;
        Solo = Pilot.Solo.Get();
        GuestTick = Solo->campaignTick();
        Position = Pilot.Drive.Position();
        Velocity = Pilot.Drive.Velocity();
        UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_PARKED"));
        Tap(EKeys::Down, EStep::Private);
        break;
    case EStep::Private:
        if (!At(Page::Home, 1)) return Finish(TEXT("Expected private multiplayer"));
        Tap(EKeys::Enter, EStep::Address);
        break;
    case EStep::Address:
        if (!At(Page::Address, 2)) return Finish(TEXT("Expected connection form"));
        Tap(EKeys::Up, EStep::Port);
        break;
    case EStep::Port:
    {
        if (!At(Page::Address, 1)) return Finish(TEXT("Expected port field"));
        const FKey Numbers[] = {EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four,
            EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine};
        if (Digit < Port.Len()) Tap(Numbers[Port[Digit++] - '0'], EStep::Port);
        else Tap(EKeys::Down, EStep::Connect);
        break;
    }
    case EStep::Connect:
        if (!At(Page::Address, 2) || Menu.Host != TEXT("127.0.0.1") || Menu.Port != Port || Link || Pilot.Joining)
            return Finish(TEXT("Unexpected connection target"));
        Tap(EKeys::Enter, EStep::Joining);
        break;
    case EStep::Joining:
        if (Pilot.Joining) return;
        if (bRejected)
        {
            if (Link || !Attempt->bClosedAfterProof || !Menu.Notice.StartsWith(TEXT("No connection.")))
                return Finish(TEXT("Expected closure after proof before any snapshot"));
            Attempt.Reset();
            UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_REJECTED"));
            Step = EStep::Recovery;
            break;
        }
        if (!Link || Link != Attempt || !Link->Ready() || !Link->bProofSent || Link->Pilots != 1 ||
            !At(Page::Home, 0) || Pilot.ParkedDrive.Position() != Position || Pilot.ParkedDrive.Velocity() != Velocity)
            return Finish(TEXT("Expected isolated login and parked ship"));
        Attempt.Reset();
        Tap(EKeys::Enter, EStep::Entered);
        break;
    case EStep::Entered:
        if (Menu.Visible() || !Link || !Link->Ready()) return Finish(TEXT("Enter flight failed"));
        if (Menu.bReleasing) return;
        Sent = Link->Owner.sequence;
        Step = EStep::Online;
        break;
    case EStep::Online:
        if (Menu.Visible() || !Link || !Link->Ready() || Link->Pilots != 1)
            return Finish(TEXT("Online flight interrupted"));
        if (Link->Snapshot().ack <= Sent) return;
        if (bLost)
        {
            UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_LOST_JOINED"));
            GLog->Flush();
            Step = EStep::Recovery;
        }
        else
        {
            UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_ACCEPTED"));
            Tap(EKeys::F7, EStep::OnlineMenu);
        }
        break;
    case EStep::OnlineMenu:
        if (!At(Page::Home, 0) || !Link || !Link->Ready()) return Finish(TEXT("Online F7 failed"));
        Tap(EKeys::Down, EStep::Disconnect);
        break;
    case EStep::Disconnect:
        if (!At(Page::Home, 1) || !Link || !Link->Ready()) return Finish(TEXT("Expected disconnect option"));
        Tap(EKeys::Enter, EStep::Recovery);
        break;
    case EStep::Recovery:
        if (bLost && Link) return; // Only the external operator stops the authority.
        if (Link || Pilot.Joining || !At(Page::Address, 2) || Pilot.Drive.Position() != Position ||
            Pilot.Drive.Velocity() != Velocity || Pilot.GetActorLocation() != Position)
            return Finish(TEXT("Expected connection form and original ship"));
        if (bLost)
        {
            if (!Menu.Notice.StartsWith(TEXT("Connection lost."))) return Finish(TEXT("Missing loss notice"));
            UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_LOST"));
        }
        else if (!bRejected)
        {
            if (!Menu.Notice.StartsWith(TEXT("Disconnected."))) return Finish(TEXT("Missing disconnect notice"));
            UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_DISCONNECTED"));
        }
        Tap(EKeys::Escape, EStep::Back);
        break;
    case EStep::Back:
        if (!At(Page::Home, 1)) return Finish(TEXT("Return to main menu failed"));
        Tap(EKeys::Up, EStep::Resume);
        break;
    case EStep::Resume:
        if (!At(Page::Home, 0) || Pilot.Drive.Position() != Position || Pilot.Drive.Velocity() != Velocity)
            return Finish(TEXT("Guest moved before resume"));
        Tap(EKeys::Enter, EStep::Resumed);
        break;
    case EStep::Resumed:
        if (Menu.Visible() || Link || Pilot.Joining) return Finish(TEXT("Guest resume failed"));
        if (Menu.bReleasing || Solo->campaignTick() == GuestTick) return;
        if (Pilot.Drive.Ship.x <= Position.X) return Finish(TEXT("Guest did not continue moving"));
        Finish();
        break;
    case EStep::Done:
        break;
    }
}
#endif
