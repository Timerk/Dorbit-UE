#include "FlightSector.h"

#if !UE_BUILD_SHIPPING
#include "FlightLink.h"
#include "FlightPilot.h"
#include "HuntBoard.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Misc/App.h"
#include "UnrealClient.h"

void AFlightSector::CheckPreferences()
{
    if (++JourneyTick < 60) return;
    const int32 Step = (JourneyTick - 60) / 16, Frame = (JourneyTick - 60) % 16;
    const auto Fail = [&](const TCHAR* Reason)
    {
        UE_LOG(LogTemp, Error, TEXT("DORBIT_PREFERENCES_FAIL step=%d reason=%s"), Step, Reason);
        bMenuCheck = false;
        FPlatformMisc::RequestExit(false);
    };
    auto* PC = GetWorld()->GetFirstPlayerController();
    auto* Pilot = PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    const auto* Args = FCommandLine::Get();
    if (!Pilot || !bAssetsReady || !Pilot->MainMenu.bProbe || !Pilot->bCampaign || Pilot->Link ||
        Pilot->Joining || Pilot->bSaveError || !FApp::IsUnattended() || !FParse::Param(Args, TEXT("RenderOffscreen")))
        return Fail(TEXT("expected unattended guest"));

    auto& Menu = Pilot->Menu;
    auto& Deck = Pilot->Deck;
    const bool bReload = FParse::Param(Args, TEXT("DorbitReload"));
    if (!Step && !Frame)
    {
        uint64 Run = 0;
        FString Directory;
        if (!Menu.Path.IsEmpty() || !Deck.Path.IsEmpty() || Pilot->Guest ||
            !FParse::Value(Args, TEXT("DorbitJourneyId="), Run) || !Run ||
            !FParse::Value(Args, TEXT("UserDir="), Directory) || Directory.IsEmpty() ||
            !FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()), Directory))
            return Fail(TEXT("missing isolation"));
        // Only this probe opts in, inside the automation guest. ApplyVideo still skips unattended runs.
        const FString Root = FFlightLink::ProfileRoot(true) / TEXT("Automation/Menu") / LexToString(Run);
        if (FPaths::DirectoryExists(Root) != bReload || FPaths::FileExists(Root / TEXT("guest.profile")) != bReload)
            return Fail(TEXT("unexpected guest"));
        Menu.Load(Root / TEXT("Flight.ini"));
        Deck.Load(Menu.Path);
    }

    struct FTap { FKey Key; const TCHAR* Capture = nullptr; int32 FlightScale = 0; };
    static const FTap Edit[] = {
        {EKeys::Right}, {EKeys::B}, {EKeys::Five}, {EKeys::Escape}, {EKeys::Enter}, // Accept Sentinel, launch
        {EKeys::F6}, {EKeys::Down}, {EKeys::Down}, {EKeys::Left}, // Effects
        {EKeys::Down}, {EKeys::Right}, {EKeys::Down}, {EKeys::Left}, // Ambience, master
        {EKeys::Down}, {EKeys::Right}, {EKeys::Down}, {EKeys::Right, TEXT("Mixer.png")},
        {EKeys::Down}, {EKeys::Down}, {EKeys::Down}, {EKeys::Down}, {EKeys::Down}, {EKeys::Down},
        {EKeys::Right, TEXT("Vision.png")}, {EKeys::Escape},
        {EKeys::F5}, {EKeys::Enter}, {EKeys::H, TEXT("Bindings.png")}, // Swap Forward and Show HUD
        {EKeys::Tab}, {EKeys::Tab}, // Quickslots, HUD layout
        {EKeys::Down}, {EKeys::Down}, {EKeys::Enter}, // Opt in to radar before the first survey
        {EKeys::Tab}, {EKeys::Right}, {EKeys::Down}, // Graphics quality, custom cap
        {EKeys::One}, {EKeys::One}, {EKeys::Seven}, {EKeys::Enter},
        {EKeys::Up}, {EKeys::Up}, {EKeys::Right}, {EKeys::Escape},
        {EKeys::Tab, TEXT("HUD115.png"), 115},
        {EKeys::F5}, {EKeys::Right, TEXT("Graphics.png")}, {EKeys::Escape}
    };
    static const FTap Replay[] = {
        {EKeys::Right}, {EKeys::Enter}, {EKeys::W}, {EKeys::W}, {EKeys::H},
        {EKeys::Tab, TEXT("HUD130.png"), 130}
    };
    if (Menu.bSaveFailed || Deck.bSaveFailed || Deck.bReadFailed) return Fail(TEXT("settings I/O"));
    if (Step >= (bReload ? 2 : 5) && (!Pilot->CanResetGuest() || Pilot->MainMenu.Visible() || Pilot->FirstFlight.InConsole() ||
        Pilot->Drive.Ship.docked || Pilot->bStation || Pilot->Chart.bOpen))
        return Fail(TEXT("guest launch"));
    if (Frame == 0 && bReload && Step >= 2 && Pilot->IsHUDHidden() != (Step == 3))
        return Fail(TEXT("remapped HUD toggle"));
    if (bReload && Step >= int32(UE_ARRAY_COUNT(Replay)))
    {
        // After the ordinary reload and live lock, freeze the pawn. Stage
        // just the local display for mission two, without saving a promotion.
        const int32 Pose = Step - int32(UE_ARRAY_COUNT(Replay));
        if (Pose < 4)
        {
            if (Frame == 0)
            {
                if (!Pose && Deck.HudIndex != 4) return Fail(TEXT("missing restored scale"));
                Pilot->SetActorTickEnabled(false);
                Pilot->Combat.View.campaign.state.step = DorbitFlight::Campaign::index("survey_run");
                Pilot->FirstFlight.Showing = 0;
                Deck.Slots[9] = FFlightDeck::Repair;
                Deck.bCustom = true;
                Deck.HudIndex = Pose < 2 ? 3 : 4;
                Menu.Pad.bActive = (Pose % 2) != 0;
                Menu.MessagePercent = 160;
            }
            if (Frame == 10)
            {
                if (!Pilot->HasTarget() || Deck.bPicker || Pilot->FlightSlots().Num() != 10 ||
                    !Deck.ShouldShow(FFlightDeck::Tips, Pilot->IntroductionStep()) ||
                    !Pilot->Radio.Caption() || FScreenshotRequest::IsScreenshotRequested())
                    return Fail(TEXT("expected survey hint strip with lock, ten slots and caption"));
                const auto Name = FString::Printf(TEXT("Survey%d%s.png"), Pose < 2 ? 115 : 130,
                    Menu.Pad.bActive ? TEXT("Pad") : TEXT("Keys"));
                FScreenshotRequest::RequestScreenshot(
                    FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / Name), false, false);
            }
            return;
        }
    }
    if (Step == int32(bReload ? UE_ARRAY_COUNT(Replay) + 4 : UE_ARRAY_COUNT(Edit)))
    {
        if (!Pilot->ShowRadar() || FScreenshotRequest::IsScreenshotRequested() ||
            Deck.Key(EKeys::W) != EKeys::H || Deck.Key(EKeys::H) != EKeys::W ||
            Deck.WindowType != -1 || Deck.WindowPreset != -1 || (bReload && Pilot->Drive.Ship.x <= 0.))
            return Fail(TEXT("binding, display or radar"));
        UE_LOG(LogTemp, Display, TEXT("DORBIT_PREFERENCES_OK reload=%d forward=H hudKey=W master=%d effects=%d ambience=%d engine=%d music=%d vision=%d symbols=%d quality=%d cap=%d hud=%d radar=1"),
            int32(bReload), Menu.MasterPercent, Menu.EffectsPercent, Menu.AmbiencePercent, Menu.EnginePercent,
            Menu.MusicPercent, Menu.Vision, int32(Menu.bSymbols), Deck.Quality, Deck.FrameLimit,
            FMath::RoundToInt(Deck.HudFactor() * 100.f));
        bMenuCheck = false;
        FPlatformMisc::RequestExit(false);
        return;
    }
    const auto& Tap = bReload ? Replay[Step] : Edit[Step];
    if (Frame == 0 || Frame == 8)
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(Tap.Key, Frame ? IE_Released : IE_Pressed, Frame ? 0.f : 1.f));
    if (Frame == 12 && Tap.Capture)
    {
        if (Tap.FlightScale)
        {
            const auto* Caption = Pilot->Radio.Caption();
            if (!Pilot->ShowRadar() || !Pilot->HasTarget() || !Caption || !Caption->bSeen ||
                Pilot->Combat.View.campaign.intercept || !DorbitFlight::Hunts::find(Pilot->Combat.View, DorbitFlight::Species::Sentinel) ||
                FMath::RoundToInt(Deck.HudFactor() * 100.f) != Tap.FlightScale)
                return Fail(TEXT("expected visible radar, lock, radio and Sentinel hunt"));
            UE_LOG(LogTemp, Display, TEXT("DORBIT_PREFERENCES_HUD scale=%d target=1 radio=1 hunt=1"), Tap.FlightScale);
        }
        FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / Tap.Capture), false, false);
    }
}
#endif
