#include "FlightPilot.h"

#include "FlightLink.h"
#include "FlightSector.h"
#include "PilotAccount.h"
#include "GuestStore.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

// Read only the saved snapshot for Overview. No writer, simulation or guest
// session until the pilot actually chooses an offline action.
void AFlightPilot::PreviewGuest()
{
    using namespace DorbitFlight;
    PilotAccount Preview;
    if (!IsMenuCheck() && !Menu.Path.IsEmpty())
    {
        const auto Path = FFlightLink::ProfileRoot(false)/TEXT("Offline/guest.profile");
        StationProfile Saved;
        if (ProfileFile{TCHAR_TO_UTF8(*Path),ProfileKind::Offline}.load(Saved) == StationResult::Ok)
            Preview.profile = Saved;
    }
    Preview.describe(Combat.View);
    const auto Stats = shipStats(Preview.profile);
    Combat.View.credits = Preview.profile.credits;
    Combat.View.pilotHull = Stats.hull;
    Combat.View.pilotShield = Stats.generators.shield;
    Combat.View.cargo = int32(cargoUnits(Preview.profile.cargo));
    Combat.View.lasers = Stats.lasers;
}

// Commands, selection and receipts belong to one authority only.
void AFlightPilot::ResetSessionControls()
{
    Console.pending = -1;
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
    const int Hit = ConsoleHit;
    const bool bPanel = Hit >= 0 && (Hit < int(Station::Overview) || Hit == Station::Modules ||
        Hit == Station::Robots || Hit == Station::Forecast);
    if (Hit == -2 && !Joining && !MainMenu.Visible()) return true;
    if (Hit == Station::Settings && !Menu.bOpen)
    {
        Menu.bOpen = true;
        Menu.Row = FFlightMenu::Sensitivity;
        return true;
    }
    if (Hit >= 0 && Menu.bOpen)
    {
        if (Menu.Pad.bSettings) return true;
        Menu.bOpen = false;
        Menu.ReturnUntil = 0.;
        if (Hit == Station::Settings) return true;
    }
    if (Hit == Station::Back && bStation && !MainMenu.Visible())
    {
        bStation = bForecast = bCollectors = false;
        EquipmentQuantity = 1;
        ConfirmChapter = INDEX_NONE;
        ServicePointer = {};
        return true;
    }
    if (Hit == Station::Overview && !MainMenu.Visible())
    {
        bStation = false;
        if (!FirstFlight.InConsole() && MainMenu.bEnabled) MainMenu.Open(Page::Home);
        return true;
    }
    if (Hit == Station::Connection || Hit == Station::Quit || Hit == Station::Reset)
    {
        if (!MainMenu.bEnabled || Joining) return true;
        bStation = false;
        MainMenu.Open(Page::Home);
    }
    if (bPanel && !MainMenu.Visible())
    {
        if (!FirstFlight.InConsole() || Drive.Ship.docked) OpenConsolePanel(Hit);
        return true;
    }
    if (!MainMenu.Visible())
    {
        if (!MainMenu.bEnabled || !Menu.RequestsMainMenu(PC))
        {
            if (!FirstFlight.InConsole() || bStation || Trade.open) return false;
            if (Console.pending >= 0 && !Action)
            {
                const int Target = Console.pending;
                Console.pending = -1;
                if (Target == Station::Partner && !Link) ToggleEscort();
                else if (Drive.Ship.docked && !bSaveError && !Combat.View.rescue)
                {
                    if (Target == Station::Start)
                    {
                        FirstFlight.Stage = FFirstFlight::EStage::Departing;
                        PreflightOrder(DorbitFlight::Launch);
                    }
                    else if (Target == Station::Partner) Menu.Pad.bTrade = true;
                    else OpenConsolePanel(Target);
                }
            }
            else PollPreflight(PC);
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

    const bool bVisit = bPanel || Hit == Station::Partner || Hit == Station::Overview ||
        (MainMenu.Page == Page::Home && (PC.WasInputKeyJustPressed(EKeys::Right) || Menu.Pad.Horizontal>0));
    const bool bStart = MainMenu.Page == Page::Home && !bVisit && (Hit == Station::Start ||
        (!MainMenu.Row && (PC.WasInputKeyJustPressed(EKeys::Enter) || Menu.Pad.Navigate(EKeys::Enter))));
    const Choice Selected = Hit == -2 ? Choice::None : bVisit ? Choice::Play : MainMenu.Poll(PC, Menu.Pad, Link.IsValid(),
        Link.IsValid() || Solo.IsValid(), CanResetGuest(),Hit);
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
        if (FirstFlight.InConsole())
        {
            if (bStart) Console.pending = Station::Start;
            else if (bPanel || Hit == Station::Partner) Console.pending = Hit;
        }
        else if (bPanel) OpenConsolePanel(Hit);
        else if (Hit == Station::Partner && !Link) ToggleEscort();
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
