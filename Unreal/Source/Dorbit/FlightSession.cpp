#include "FlightPilot.h"

#include "FlightLink.h"
#include "FlightSector.h"
#include "PilotAccount.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

// Commands, selection and receipts belong to one authority only.
void AFlightPilot::ResetSessionControls()
{
    Menu.bOpen = Menu.bReleasing = false;
    Trade = {};
    TradePayload = Manifest = {};
    Action = Request = Transaction = Weapon = Press = AimTarget = AimLife = 0;
    MessageUntil = TradeNoticeUntil = WeaponUntil = PayoutUntil = SurveyUntil = DeliveryUntil = RadioUntil = 0.;
    bStation = bInspect = bTrackPulse = bEscortPulse = bHideHUD = bRadioReady = false;
    bForecast = bCollectors = bUtilities = false;
    UtilityIndex = 0;
    Workshop = {};
    WorkshopOrder = {};
    Panel = EServicePanel::Services;
    ConfirmChapter = Waypoint = DestinationIndex = INDEX_NONE;
    HuntBoard = {};
    JobBoard = {};
    Combat = {};
    VerticalFov = 65.f;
    HullMesh->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
    if (Sector.IsValid()) Sector->ResetTargets();
}

void AFlightPilot::LeaveServer(const FString& Message)
{
    if (Link->Ready()) Link->Leave();
    Link.Reset();
    ResetSessionControls();
    // Guest simulation, escort and account all stay local, including during
    // an online flight. Restore the parked ship without a respawn or refill.
    Drive = ParkedDrive;
    SetActorLocationAndRotation(Drive.Position(), ParkedFacing);
    Escort = MoveTemp(ParkedEscort);
    if (Solo)
    {
        auto View = Solo->view(0);
        Guest->describe(View);
        PresentCombat(View);
        if (Escort) UpdateEscort(0.f);
    }
    else
    {
        DisplayedMap = 0;
        if (Sector.IsValid())
        {
            Sector->ShowSector(0);
            Sector->ShowMemory(FVector::ZeroVector, false);
            Sector->ShowRift(0);
        }
        TourPose(FVector::ZeroVector, FRotator::ZeroRotator);
    }
    MainMenu.Open(FFlightLaunch::EPage::Address, 2, Message);
}

bool AFlightPilot::PollLaunch(APlayerController& PC, float Seconds)
{
    using Page = FFlightLaunch::EPage;
    using Choice = FFlightLaunch::EAction;
    if (MainMenu.bReleasing)
    {
        MainMenu.bReleasing = FFlightMenu::ControlsHeld(PC);
        return true;
    }
    if (!MainMenu.Visible())
    {
        if (!Menu.RequestsMainMenu(PC)) return false;
        Menu.bOpen = Menu.bReleasing = Trade.open = false;
        MainMenu.Open(Page::Home);
        return true;
    }
    if (Menu.bOpen)
    {
        Menu.Poll(PC, false);
        return true;
    }

    const Choice Selected = MainMenu.Poll(PC, Link.IsValid(), Link.IsValid() || Solo.IsValid());
    if (Selected != Choice::None) Menu.Play(&PC, FFlightMenu::ECue::Click);
    switch (Selected)
    {
    case Choice::Play:
        if (!Link && !Solo)
        {
            OpenGuest();
            if (bSaveError)
            {
                Guest.Reset();
                bSaveError = false;
                MainMenu.Notice = TEXT("Cannot open guest save. Check the file and retry.");
                break;
            }
            ResetFlight();
        }
        MainMenu.Open(Page::Closed);
        break;
    case Choice::Settings:
        Menu.bOpen = true;
        Menu.Row = FFlightMenu::Sensitivity;
        break;
    case Choice::Connect:
        if (MainMenu.bProbe || FPlatformMisc::GetEnvironmentVariable(TEXT("DORBIT_PILOT_FILE")).IsEmpty())
        {
            MainMenu.Notice = TEXT("Set DORBIT_PILOT_FILE before starting Dorbit.");
            break;
        }
        if (bSaveError || (Guest && !Guest->settle(Solo->pilot(0), true)))
        {
            MainMenu.Notice = TEXT("Guest save failed. Resolve the file error before switching.");
            break;
        }
        Joining = MakeShared<FFlightLink>(MainMenu.Endpoint(), true);
        if (Joining->Failed())
        {
            MainMenu.Notice = Joining->Status();
            Joining.Reset();
            break;
        }
        MainMenu.Open(Page::Connecting);
        break;
    case Choice::Cancel:
        Joining.Reset();
        MainMenu.Open(Page::Address, 2, TEXT("Connection cancelled."));
        break;
    case Choice::Disconnect:
        LeaveServer(TEXT("Disconnected. Connect again or return to the main menu."));
        break;
    case Choice::Exit:
        FPlatformMisc::RequestExit(false);
        break;
    case Choice::None:
        break;
    }
    if (Joining)
    {
        // Issued connections send no commands until the first snapshot.
        // Leave the paused flight untouched if authentication fails.
        FWaymarkDrive Arrival;
        Joining->Update(*this, *HullMesh, Arrival, {}, {Shapes.GetData(), Shapes.Num()}, Seconds);
        if (Joining->Failed())
        {
            Joining.Reset();
            MainMenu.Open(Page::Address, 2, TEXT("No connection. Check the server, pilot file and active logins."));
        }
        else if (Joining->Ready())
        {
            ParkedDrive = Drive;
            ParkedFacing = GetActorRotation();
            ParkedEscort = MoveTemp(Escort);
            if (EscortMesh) EscortMesh->SetVisibility(false);
            Link = MoveTemp(Joining);
            ResetSessionControls();
            Drive = Arrival;
            SetActorRotation(FRotator(Drive.Ship.pitch, Drive.Ship.yaw, 0.));
            PresentCombat(Link->Encounter());
            MainMenu.Joined();
        }
    }
    return true;
}
