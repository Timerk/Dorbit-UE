#include "FlightPilot.h"

#include "FlightLink.h"
#include "FlightSector.h"
#include "PilotAccount.h"
#include "GuestStore.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

// Commands, selection and receipts belong to one authority only.
void AFlightPilot::ResetSessionControls()
{
    Radio.Clear();
    Menu.bOpen = Menu.bReleasing = false;
    Menu.bCanReturn = Menu.bRequestReturn = false;
    Menu.ReturnUntil = 0.;
    Menu.Pad.bSettings = Menu.Pad.bCapture = false;
    Trade = {};
    TradePayload = Manifest = {};
    Action = Request = Transaction = Weapon = Press = AimTarget = AimLife = 0;
    MessageUntil = TradeNoticeUntil = WeaponUntil = PayoutUntil = SurveyUntil = DeliveryUntil = 0.;
    bStation = bInspect = bTrackPulse = bEscortPulse = bHideHUD = bRadioReady = false;
    bForecast = bCollectors = bUtilities = false;
    Pulse = Kite = ShipIndex = GateIndex = 0;
    Rook = 4;
    Batches = OrderedBatches = EquipmentQuantity = RobotCount = CargoAmount = BoostAmount = 1;
    StoredController = UtilityIndex = CollectorIndex = ModuleIndex = SkillIndex = GeneratorIndex = 0;
    ResourceIndex = CargoIndex = BoostIndex = LaserIndex = ForecastOre = 0;
    SlotIndex = 2;
    LaserSlot = 1;
    JournalPage = 0;
    ForecastHour = DorbitFlight::FoundryForecast::Hours;
    Workshop = {};
    WorkshopOrder = {};
    Panel = EServicePanel::Services;
    ServicePointer = {};
    ConfirmChapter = Waypoint = DestinationIndex = INDEX_NONE;
    Chart.Reset();
    Deck.ClosePicker();
    Deck.AlertUntil = 0.;
    Deck.bListening = Deck.bOpen = Deck.bReleasing = bBarClick = false;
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
    FirstFlight = ParkedFirstFlight;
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
        MainMenu.bReleasing = FlightControlsHeld(PC);
        return true;
    }
    if (!MainMenu.Visible())
    {
        if (!Menu.RequestsMainMenu(PC))
        {
            if (!FirstFlight.InConsole() || bStation || Trade.open) return false;
            PollPreflight(PC);
            // Give TradeInput exclusive control on the opening frame, including A or LT.
            return !Menu.Pad.bTrade;
        }
        Menu.bOpen = Menu.bReleasing = false;
        MainMenu.Open(Page::Home);
        return true;
    }
    if (Menu.bOpen)
    {
        Menu.Poll(PC, false);
        return true;
    }

    const Choice Selected = MainMenu.Poll(PC, Menu.Pad, Link.IsValid(), Link.IsValid() || Solo.IsValid(), CanResetGuest());
    if (Selected != Choice::None) Menu.Play(&PC, FFlightMenu::ECue::Click);
    switch (Selected)
    {
    case Choice::ResetGuest:
    {
        if (!CanResetGuest()) break;
        if (!Guest->settle(Solo->pilot(0), true))
        {
            bSaveError = true;
            break;
        }
        const auto Outcome = GuestSave->reset(*Guest);
        if (Outcome != DorbitFlight::StationResult::Ok)
        {
            bSaveError = Outcome == DorbitFlight::StationResult::DurabilityUnknown ||
                Outcome == DorbitFlight::StationResult::Stale;
            MainMenu.Notice = TEXT("Guest reset stopped. Check the Offline folder.");
            break;
        }
        ResetSessionControls();
        FirstFlight = {};
        if (Sector.IsValid())
        {
            Sector->ShowSector(0);
            Sector->ShowMemory(FVector::ZeroVector, false);
            Sector->ShowRift(0);
        }
        ResetFlight();
    }
        [[fallthrough]];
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
        // Standard issued pilots arrive docked, including the loopback
        // session check. Its funded trade pilot and moving guest start aloft.
        if ((!IsMenuCheck() || MainMenu.bProbe || (Link && Drive.Ship.docked)) &&
            FirstFlight.Stage == FFirstFlight::EStage::Fresh)
        {
            bStation = false;
            if (FirstFlight.Begin(Drive.Ship.docked != 0)) PreflightOrder(DorbitFlight::Dock);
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
            ParkedFirstFlight = FirstFlight;
            FirstFlight = {};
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
