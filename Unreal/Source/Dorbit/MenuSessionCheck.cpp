#include "MenuSessionCheck.h"

#if WITH_EDITOR
#include "FlightLink.h"
#include "FlightPilot.h"
#include "FlightSector.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "SectorWorld.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogMenuSession, Log, All);

bool FMenuSessionCheck::Start(const FString& Mode, bool bDirect)
{
    bRejected = Mode == TEXT("rejected");
    bLost = Mode == TEXT("lost");
    bTrade = Mode == TEXT("trade");
    bRejoin = Mode == TEXT("rejoin");
    const TCHAR* Args = FCommandLine::Get();
    FString UserDir, OtherCheck;
    uint64 GuestId = 0;
    int32 Number = 0;
    if ((!bRejected && !bLost && !bTrade && !bRejoin && Mode != TEXT("accepted")) || bDirect ||
        !FApp::IsUnattended() || !FApp::CanEverRender() ||
        !FParse::Value(Args, TEXT("UserDir="), UserDir) || UserDir.IsEmpty() ||
        !FParse::Value(Args, TEXT("DorbitJourneyId="), GuestId) || !GuestId ||
        FParse::Value(Args, TEXT("DorbitIssued="), OtherCheck) ||
        FParse::Param(Args, TEXT("DorbitMenu")) || FParse::Param(Args, TEXT("DorbitPairTest")) ||
        FPlatformMisc::GetEnvironmentVariable(TEXT("DORBIT_PILOT_FILE")).IsEmpty() ||
        (bTrade && FPlatformMisc::GetEnvironmentVariable(TEXT("DORBIT_TRADE_PILOT_FILE")).IsEmpty()) ||
        !FParse::Value(Args, TEXT("DorbitSessionPort="), Port) ||
        !LexTryParseString(Number, *Port) || Number < 1 || Number > 65535 || Port != LexToString(Number))
    {
        Finish(TEXT("Invalid menu session check configuration"));
        return false;
    }
    if (bTrade) TradeCapture = UserDir / TEXT("Trade.png");
    if (bRejoin) RejoinDir = UserDir;
    Deadline = FPlatformTime::Seconds() + (bRejoin ? 90. : 60.);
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

// A valid packet alone does not prove that the rendered ships switched sectors.
bool FMenuSessionCheck::PatrolVisible(const AFlightPilot& Pilot, uint32 Map) const
{
    const auto* Sector = Pilot.Sector.Get();
    const auto* Roster = DorbitFlight::sectorContacts(Map);
    if (!Sector || !Roster || Pilot.Drive.Ship.map != Map || Pilot.DisplayedMap != Map ||
        Sector->VisibleSector != Map || Sector->Contacts.Num() < int32(DorbitFlight::ContactCount)) return false;
    for (uint32 I = 0; I < DorbitFlight::ContactCount; ++I)
    {
        const auto& Home = (*Roster)[I];
        const auto& Unit = Pilot.Combat.View.contacts[I];
        const auto* Mesh = Sector->Contacts[I].Get();
        if (Unit.id != I + 1 || Unit.species != Home.species || Unit.respawn ||
            !Mesh || !Mesh->IsVisible() || !Mesh->GetStaticMesh() ||
            Mesh->GetStaticMesh()->GetFName() != FName(UTF8_TO_TCHAR(Home.stats().model))) return false;
    }
    return true;
}

// Observe the normal input path after PollInput. Each simulated press and
// release goes through the controller on a separate frame.
void FMenuSessionCheck::Tick(AFlightPilot& Pilot, APlayerController& PC)
{
    using Page = FFlightLaunch::EPage;
    using TradeAction = DorbitFlight::TradeAction;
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

    const auto& Link = Pilot.Link;
    const auto& Trade = Pilot.Combat.View.trade;
    const DorbitFlight::Field Field{Pilot.Shapes.GetData(), Pilot.Shapes.Num()};
    const auto Matched = [&]()
    {
        const auto& Other = Partner->Encounter().trade;
        return Trade.partner == Partner->Snapshot().owner && Other.partner == Link->Snapshot().owner &&
            Trade.token == Other.token && Trade.version == Other.version && Trade.joined == Other.joined &&
            Trade.own == Other.other && Trade.other == Other.own &&
            Trade.confirmed == Other.otherConfirmed && Trade.otherConfirmed == Other.confirmed;
    };
    if (Step >= EStep::PadInvite && Step <= EStep::PadBack)
    {
        if (!Link || !Link->Ready() || !Pilot.Menu.Pad.bActive || Menu.Visible() || Pilot.Menu.bOpen ||
            Pilot.bStation || !Pilot.Drive.Ship.docked || Pilot.FirstFlight.Row != 5 ||
            Pilot.FirstFlight.Stage != FFirstFlight::EStage::Ready)
            return Finish(TEXT("Controller trade left preflight"));
        if (Pilot.Combat.View.credits != Credits || Pilot.Combat.View.revision != Revision ||
            (Partner && (Partner->Encounter().credits != OtherCredits || Partner->Encounter().revision != OtherRevision)))
            return Finish(TEXT("Trade changed an account without mutual consent"));
    }
    if (Partner)
    {
        if (!Link || !Link->Ready() || !Partner->Socket || !Partner->Exchange(FPlatformTime::Seconds(), Field))
            return Finish(TEXT("Trade pilot disconnected"));
        if (Step != EStep::Partner && (Link->Pilots != 2 || Partner->Pilots != 2))
            return Finish(TEXT("Expected two isolated trade pilots"));
        if ((Step == EStep::Withdraw || Step == EStep::Cancel) &&
            (Menu.Page != Page::Home || Menu.Row || Pilot.Trade.open))
            return Finish(TEXT("F7 must keep the menu open throughout withdrawal"));
        // Keep the partner online throughout slow frames. Wait for each
        // input acknowledgement before sending the next one.
        if (Partner->Ready() && Partner->Snapshot().ack == Partner->Owner.sequence)
        {
            const auto& Other = Partner->Encounter().trade;
            DorbitFlight::Input Command;
            Command.life = Partner->Encounter().life;
            // The partner drives only its issued connection. Never confirm
            // on both sides. All primary choices go through PC.InputKey.
            if ((Step == EStep::Draft || Step == EStep::PadInvite) &&
                Other.partner == Link->Snapshot().owner && !Other.joined)
                Command.action = uint32(TradeAction::Join);
            else if (Step == EStep::PartnerInvite && !Other.partner)
                Command.action = uint32(TradeAction::Invite);
            else if ((Step == EStep::PartnerEdit || Step == EStep::PartnerTerms) &&
                Other.joined && Other.own.empty())
                Command.action = uint32(TradeAction::Offer);
            else if (Step == EStep::PartnerLock && Other.joined && !Other.confirmed && !Other.otherConfirmed)
                Command.action = uint32(TradeAction::Confirm);
            if (Command.action)
            {
                Command.request = Partner->Encounter().handled + 1;
                if (Command.action == uint32(TradeAction::Invite))
                    Command.manifest[0] = Link->Snapshot().owner;
                else
                {
                    DorbitFlight::TradeOffer Terms;
                    if (Command.action == uint32(TradeAction::Offer)) Terms.credits = 2;
                    Command.transaction = Other.version;
                    Command.manifest = Terms.encode(Other.token);
                    Command.batches = Terms.batches();
                }
            }
            const auto Sample = Partner->Owner.predict(Command, Field);
            Partner->Outgoing.Append(reinterpret_cast<const uint8*>(&Sample), sizeof(Sample));
        }
    }

    const auto Key = [&](FKey Name, bool bDown)
    {
        PC.InputKey(FInputKeyEventArgs::CreateSimulated(Name, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
    };
    if (bHolding && (!PC.IsInputKeyDown(EKeys::W) || !PC.IsInputKeyDown(EKeys::SpaceBar)))
        return Finish(TEXT("Lost held inputs during reconnect"));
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
    const auto SelectEquipment = [&] {
        Pilot.Pulse = 3;
        Pilot.Kite = 2;
        Pilot.Rook = 5;
        Pilot.Batches = 100;
        Pilot.ShipIndex = 1;
    };
    const auto DefaultEquipment = [&] {
        return !Pilot.Pulse && !Pilot.Kite && Pilot.Rook == 4 && Pilot.Batches == 1 && !Pilot.ShipIndex;
    };
    const auto& Fight = Pilot.Combat.View;
    const auto& Ship = Pilot.Drive.Ship;
    // An isolated issued server assigns the only pilot to the first slot.
    const auto* Self = bRejoin && Link && Link->Ready() && Link->Pilots == 1 &&
        Link->Snapshot().ships[0].id == Link->Snapshot().owner ? &Link->Snapshot().ships[0] : nullptr;
    const auto Purchased = [&] {
        return Fight.revision == 1 && Fight.credits == 18000 - DorbitFlight::Armory::BatchPrices[0] &&
            Fight.rounds == 10000 && Fight.pulse[0] == 100 && !Fight.pulse[1] && !Fight.pulse[2] &&
            Fight.rockets == DorbitFlight::StarterRockets && Fight.yard.active == DorbitFlight::Waymark;
    };
    if (Step >= EStep::Armory && Step <= EStep::FreshThrust &&
        (!Self || Menu.Visible() || Ship.docked || Ship.rescue || Ship.id != Self->id || Ship.map != Self->map))
        return Finish(TEXT("Interrupted issued rejoin flight"));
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
        if (!bRejoin) SelectEquipment();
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
        if (!DefaultEquipment()) return Finish(TEXT("Online pilot inherited guest selections"));
        if (!Link || Link != Attempt || !Link->Ready() || !Link->bProofSent || Link->Pilots != 1 ||
            !At(Page::Home, 0) || Pilot.ParkedDrive.Position() != Position || Pilot.ParkedDrive.Velocity() != Velocity)
            return Finish(TEXT("Expected isolated login and parked ship"));
        if (bRejoin)
        {
            if (!Self || Ship.docked || Self->map || Ship.id != Self->id)
                return Finish(TEXT("Expected isolated airborne M1 test pilot"));
            if (PreviousOwner)
            {
                if (Self->id == PreviousOwner || Link->Challenge.nonce == PreviousNonce || !Purchased())
                    return Finish(TEXT("Expected new issued login with purchased inventory"));
                Sent = Link->Owner.sequence;
            }
            else if (Fight.credits != 18000 || Fight.revision || Fight.pulse[0])
                return Finish(TEXT("Expected fresh funded test pilot"));
        }
        if (!bTrade && !bRejoin && !Pilot.Drive.Ship.docked) return Finish(TEXT("Expected docked issued pilot"));
        Attempt.Reset();
        Tap(Pilot.Drive.Ship.docked ? EKeys::Right : EKeys::Enter, PreviousOwner ? EStep::Held : EStep::Entered);
        break;
    case EStep::Entered:
        if (Menu.Visible() || !Link || !Link->Ready()) return Finish(TEXT("Enter flight failed"));
        if (Menu.bReleasing) return;
        if (Pilot.Drive.Ship.docked)
        {
            if (Pilot.FirstFlight.Stage != FFirstFlight::EStage::Ready)
                return Finish(TEXT("Missing preflight console"));
            Tap(EKeys::Enter, EStep::Launching);
            break;
        }
        if (!bTrade && !bRejoin) return Finish(TEXT("Unexpected automatic launch"));
        Step = EStep::Launching;
        break;
    case EStep::Launching:
        if (Menu.Visible() || !Link || !Link->Ready()) return Finish(TEXT("Launch lost the session"));
        if (Menu.bReleasing || Pilot.Action) return;
        if (Pilot.Drive.Ship.docked || Pilot.FirstFlight.InConsole())
            return Finish(TEXT("Launch did not release the ship"));
        Sent = Link->Owner.sequence;
        Step = EStep::Online;
        break;
    case EStep::Online:
        if (Menu.Visible() || !Link || !Link->Ready() || Link->Pilots != 1)
            return Finish(TEXT("Online flight interrupted"));
        if (Link->Snapshot().ack <= Sent) return;
        if (bRejoin)
        {
            Tap(EKeys::B, EStep::Armory);
            break;
        }
        SelectEquipment();
        if (bTrade)
        {
            Partner = MakeShareable(new FFlightLink(Menu.Endpoint(),
                FPlatformMisc::GetEnvironmentVariable(TEXT("DORBIT_TRADE_PILOT_FILE"))));
            if (!Partner->bCredentialReady) return Finish(TEXT("Cannot read trade pilot"));
            Partner->Connect();
            Step = EStep::Partner;
        }
        else if (bLost)
        {
            UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_LOST_JOINED"));
            GLog->Flush();
            Step = EStep::Recovery;
        }
        else
        {
            Tap(EKeys::F6, EStep::FlightMenu);
        }
        break;
    case EStep::Armory:
        if (!Pilot.bStation || Pilot.Panel != EServicePanel::Services) return Finish(TEXT("Services did not open"));
        Tap(EKeys::Tab, EStep::Ammunition);
        break;
    case EStep::Ammunition:
        if (Pilot.Panel != EServicePanel::Armory) return Finish(TEXT("Missing armory"));
        Tap(EKeys::T, EStep::Buy);
        break;
    case EStep::Buy:
        if (Pilot.Pulse != 1 || Pilot.Batches != 1) return Finish(TEXT("Expected one Pulse II batch"));
        Tap(EKeys::One, EStep::Inventory);
        break;
    case EStep::Inventory:
        if (Pilot.Action) return;
        if (!Purchased() || Fight.result != uint32(DorbitFlight::StationResult::Ok))
        {
            UE_LOG(LogMenuSession, Display, TEXT("Rejoin purchase request=%u handled=%u result=%u revision=%u credits=%u rounds=%d pulse=%u/%u/%u rockets=%u model=%u"),
                Pilot.Request, Fight.handled, Fight.result, Fight.revision, Fight.credits, Fight.rounds,
                Fight.pulse[0], Fight.pulse[1], Fight.pulse[2], Fight.rockets[0], Fight.yard.active);
            return Finish(TEXT("Pulse II inventory or debit mismatch"));
        }
        UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_PURCHASED"));
        Tap(EKeys::B, EStep::Plot);
        break;
    case EStep::Plot:
        if (Pilot.bStation || Pilot.HasWaypoint()) return Finish(TEXT("Expected clear route before plotting"));
        Key(EKeys::LeftAlt, true);
        Tap(EKeys::M, EStep::Guide);
        break;
    case EStep::Guide:
        Key(EKeys::LeftAlt, false);
        if (Pilot.DestinationIndex != 1 || !Pilot.HasWaypoint()) return Finish(TEXT("Missing Outer Patrol route"));
        Tap(EKeys::P, EStep::Approach);
        break;
    case EStep::Approach:
        if (Self->map || (!Pilot.Drive.Navigator.enabled() &&
            Pilot.Drive.Navigator.status() != DorbitFlight::FlightAutopilot::Status::Arrived))
            return Finish(TEXT("Autopilot failed on the way to M2"));
        if (DorbitFlight::SectorRoutes::nearby(0, Self->position()) != DorbitFlight::SectorRoutes::link(0, 1) ||
            DorbitFlight::SectorRoutes::nearby(0, Ship.position()) != DorbitFlight::SectorRoutes::link(0, 1)) return;
        Tap(EKeys::J, EStep::Arrive);
        break;
    case EStep::Arrive:
        if (Pilot.Action) return;
        if (Fight.result != uint32(DorbitFlight::StationResult::Ok) || !Self->jumpCooldown ||
            DorbitFlight::SectorRoutes::nearby(1, Self->position()) != DorbitFlight::SectorRoutes::link(1, 0) ||
            Pilot.HasWaypoint() || !PatrolVisible(Pilot, 1) || !Purchased() || Pilot.Pulse != 1)
            return Finish(TEXT("Expected M2 arrival, patrol and purchased stock"));
        // Allow the chase camera to follow the new pose before picking a visible contact.
        Sent = Link->Owner.sequence;
        Step = EStep::Target;
        break;
    case EStep::Target:
        if (Link->Snapshot().ack <= Sent) return;
        Tap(EKeys::Tab, EStep::Lock);
        break;
    case EStep::Lock:
    {
        const auto& Pin = Pilot.Chart.Selection.Key;
        FVector2D Pixel;
        float Radius;
        if (!Pilot.HasTarget() || !Pilot.HasWaypoint() || Pin.kind != DorbitFlight::Navigation::Kind::Hostile ||
            Pin.map != 1 || Pin.id != Pilot.Combat.Selected || !Pilot.ProjectContact(PC, Pin.id, Pixel, Radius))
            return Finish(TEXT("Expected a visible M2 lock and matching chart selection"));
        FScreenshotRequest::RequestScreenshot(RejoinDir / TEXT("RejoinM2.png"), false, false);
        Step = EStep::AwayCapture;
        break;
    }
    case EStep::AwayCapture:
        if (FScreenshotRequest::IsScreenshotRequested()) return;
        if (!Pilot.HasTarget() || !PatrolVisible(Pilot, 1)) return Finish(TEXT("Lost M2 lock before disconnect"));
        PreviousOwner = Self->id;
        PreviousNonce = Link->Challenge.nonce;
        UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_M2_LOCK"));
        Key(EKeys::W, true);
        Key(EKeys::SpaceBar, true);
        bHolding = true;
        Tap(EKeys::F7, EStep::OnlineMenu);
        break;
    case EStep::Held:
    case EStep::Released:
        if (!PatrolVisible(Pilot, 0) || !Purchased() || !DefaultEquipment() || Pilot.Combat.Selected ||
            Pilot.Combat.Focus != 1 || Pilot.Combat.bAuto || Pilot.HasWaypoint() ||
            !(Pilot.Chart.Selection.Key == DorbitFlight::Navigation::Key{}) ||
            Pilot.DestinationIndex != INDEX_NONE || Pilot.Drive.Navigator.enabled() ||
            Pilot.Action || Pilot.Weapon || Fight.shots || Fight.handled || Fight.handledPress ||
            Self->position().squared() != 0. || Self->velocity().squared() != 0. ||
            Ship.position().squared() != 0. || Ship.velocity().squared() != 0.)
            return Finish(TEXT("Rejoin leaked input or selections, or restored the wrong M1 state"));
        if (Step == EStep::Held)
        {
            if (!Menu.bReleasing) return Finish(TEXT("Held controls bypassed the release guard"));
            if (Link->Snapshot().ack < Sent + 12) return;
            UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_M1_HELD"));
            Key(EKeys::W, false);
            Key(EKeys::SpaceBar, false);
            bHolding = false;
            Step = EStep::Released;
            break;
        }
        if (Menu.bReleasing) return;
        FScreenshotRequest::RequestScreenshot(RejoinDir / TEXT("RejoinM1.png"), false, false);
        Step = EStep::HomeCapture;
        break;
    case EStep::HomeCapture:
        if (FScreenshotRequest::IsScreenshotRequested()) return;
        if (Self->x != 0.f || Ship.x != 0.f || !Purchased()) return Finish(TEXT("Movement before fresh input"));
        Key(EKeys::W, true);
        Step = EStep::FreshThrust;
        break;
    case EStep::FreshThrust:
        if (Self->x <= 100. || Ship.x <= 100.) return;
        Key(EKeys::W, false);
        UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_M1_FLYING"));
        Tap(EKeys::F7, EStep::OnlineMenu);
        break;
    case EStep::Partner:
        if (!Partner->Ready() || Partner->Pilots != 2 || Link->Pilots != 2) return;
        if (!Partner->bProofSent || Partner->Snapshot().owner == Link->Snapshot().owner)
            return Finish(TEXT("Expected a second issued pilot"));
        Tap(EKeys::F8, EStep::Invite);
        break;
    case EStep::Invite:
        if (Menu.Visible() || !Pilot.Trade.open) return Finish(TEXT("F8 did not open trading"));
        if (Pilot.Action || Pilot.Trade.selected != Partner->Snapshot().owner) return;
        Link->bDeferTradeSnapshots = true;
        Tap(EKeys::One, EStep::Pending);
        break;
    case EStep::Pending:
        if (Trade.partner || Pilot.Action != uint32(TradeAction::Invite))
            return Finish(TEXT("Expected an unacknowledged invitation"));
        if (Partner->Encounter().trade.partner != Link->Snapshot().owner) return;
        Tap(EKeys::F7, EStep::Withdraw);
        break;
    case EStep::Withdraw:
    case EStep::Cancel:
    {
        if (Link->bDeferTradeSnapshots)
        {
            if (!Pilot.Trade.invitation || Pilot.Trade.invitation != Pilot.Request)
                return Finish(TEXT("F7 lost the pending invitation"));
            Link->bDeferTradeSnapshots = false;
        }
        const auto& Other = Partner->Encounter().trade;
        if (Pilot.Action || Trade.partner || Other.partner) return;
        if (Trade.result != DorbitFlight::TradeResult::Cancelled || Other.result != DorbitFlight::TradeResult::Cancelled)
            return Finish(TEXT("Expected cancellation for both pilots"));
        if (Step == EStep::Withdraw)
        {
            UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_INVITE_CANCELLED"));
            Tap(EKeys::Enter, EStep::Reopen);
        }
        else
        {
            UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_OFFER_CANCELLED"));
            Tap(EKeys::Enter, EStep::ReturnFlight);
        }
        break;
    }
    case EStep::Reopen:
        if (Menu.Visible()) return Finish(TEXT("Could not resume flight after invitation"));
        if (!Menu.bReleasing) Tap(EKeys::F8, EStep::Join);
        break;
    case EStep::Join:
        if (!Pilot.Trade.open) return Finish(TEXT("Could not reopen trading"));
        if (Pilot.Action || Pilot.Trade.selected != Partner->Snapshot().owner) return;
        Tap(EKeys::One, EStep::Draft);
        break;
    case EStep::Draft:
    {
        const auto& Other = Partner->Encounter().trade;
        if (Trade.partner != Partner->Snapshot().owner || Other.partner != Link->Snapshot().owner ||
            Trade.token != Other.token) return;
        if (Trade.joined && Other.joined) Tap(EKeys::Right, EStep::Offer);
        break;
    }
    case EStep::Offer:
        if (Pilot.Trade.offer.credits != 1) return Finish(TEXT("Expected a one-credit draft"));
        Tap(EKeys::One, EStep::Confirm);
        break;
    case EStep::Confirm:
        if (Pilot.Action || !Pilot.Trade.canConfirm(Trade)) return;
        Tap(EKeys::Two, EStep::Locked);
        break;
    case EStep::Locked:
        if (!Trade.confirmed || !Partner->Encounter().trade.otherConfirmed) return;
        if (Trade.own.credits != 1 || Partner->Encounter().trade.other.credits != 1)
            return Finish(TEXT("Confirmed offer did not reach partner"));
        if (!Pilot.Trade.open) return Finish(TEXT("Trade panel closed before withdrawal"));
        FScreenshotRequest::RequestScreenshot(TradeCapture, false, false);
        Step = EStep::Photograph;
        break;
    case EStep::Photograph:
        if (FScreenshotRequest::IsScreenshotRequested()) return;
        Tap(EKeys::F7, EStep::Cancel);
        break;
    case EStep::ReturnFlight:
        if (Menu.Visible()) return Finish(TEXT("Could not resume flight after withdrawal"));
        if (!Menu.bReleasing) Tap(EKeys::F6, EStep::FlightMenu);
        break;
    case EStep::FlightMenu:
        if (!Pilot.Menu.bOpen || !Pilot.Menu.bCanReturn) return Finish(TEXT("No station return option"));
        Tap(EKeys::Up, EStep::ResumeRow);
        break;
    case EStep::ResumeRow:
        if (Pilot.Menu.Row != FFlightMenu::Resume) return Finish(TEXT("Missing resume action"));
        Tap(EKeys::Up, EStep::ReturnRow);
        break;
    case EStep::ReturnRow:
        if (Pilot.Menu.Row != FFlightMenu::ReturnToStation) return Finish(TEXT("Missing station action"));
        Tap(EKeys::Enter, EStep::ReturnConfirm);
        break;
    case EStep::ReturnConfirm:
        if (!Pilot.Menu.bOpen || Pilot.Menu.ReturnUntil <= FPlatformTime::Seconds() ||
            Pilot.Action || Pilot.Drive.Ship.docked) return Finish(TEXT("Expected return confirmation"));
        // Funded trade pilots start airborne. A standard issued pilot
        // has already advanced one life by launching from the berth.
        if (Ship.life != (bTrade ? 0u : 1u)) return Finish(TEXT("Unexpected life before return"));
        Tap(EKeys::Enter, EStep::Berth);
        break;
    case EStep::Berth:
        if (Menu.bReleasing || Pilot.Action) return;
        if (!Link || !Link->Ready() || !Ship.docked || Ship.life != (bTrade ? 1u : 2u) ||
            Pilot.FirstFlight.Stage != FFirstFlight::EStage::Ready)
        {
            UE_LOG(LogMenuSession, Display, TEXT("Berth request=%u handled=%u result=%u stage=%d docked=%u life=%u"),
                Pilot.Request, Fight.handled, Fight.result, int32(Pilot.FirstFlight.Stage),
                Pilot.Drive.Ship.docked, Pilot.Drive.Ship.life);
            return Finish(TEXT("Station return did not restore preflight"));
        }
        Tap(EKeys::Gamepad_DPad_Up, EStep::TradeRow);
        break;
    case EStep::TradeRow:
        if (!Pilot.Menu.Pad.bActive || Pilot.FirstFlight.Row != 5 || Pilot.Trade.open)
            return Finish(TEXT("Missing controller trade row in preflight"));
        Tap(EKeys::Gamepad_FaceButton_Bottom, EStep::TradeOpened);
        break;
    case EStep::TradeOpened:
    case EStep::TradeKey:
        if (!Pilot.Trade.open || Menu.Visible() || !Pilot.Drive.Ship.docked || Pilot.bStation ||
            Pilot.FirstFlight.Stage != FFirstFlight::EStage::Ready || Trade.partner ||
            (Pilot.Action && Pilot.Action != uint32(TradeAction::List)))
            return Finish(TEXT("Preflight failed to open trade in isolation"));
        if (Pilot.Action) return;
        if (bTrade)
        {
            if (Pilot.Trade.selected != Partner->Snapshot().owner) return;
            Credits = Pilot.Combat.View.credits;
            Revision = Pilot.Combat.View.revision;
            OtherCredits = Partner->Encounter().credits;
            OtherRevision = Partner->Encounter().revision;
            if (!Credits || OtherCredits < 2) return Finish(TEXT("Expected funded disposable trade pilots"));
            Tap(EKeys::Gamepad_FaceButton_Bottom, EStep::PadInvite);
        }
        else if (Step == EStep::TradeOpened) Tap(EKeys::Gamepad_FaceButton_Right, EStep::TradeClosed);
        else Tap(EKeys::Escape, EStep::TradeBack);
        break;
    case EStep::TradeClosed:
    case EStep::TradeBack:
        if (Pilot.Trade.open || Menu.Visible() || !Pilot.Drive.Ship.docked || Pilot.bStation ||
            Pilot.FirstFlight.Stage != FFirstFlight::EStage::Ready || Pilot.FirstFlight.Row != 5 || Pilot.Action)
            return Finish(TEXT("Trade close did not return to the same preflight row"));
        if (Step == EStep::TradeClosed)
        {
            Tap(EKeys::F8, EStep::TradeKey);
            break;
        }
        UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_ACCEPTED"));
        Tap(EKeys::F7, EStep::OnlineMenu);
        break;
    case EStep::PadInvite:
    {
        const auto& Other = Partner->Encounter().trade;
        if (Pilot.Action || !Trade.joined || !Other.joined) return;
        if (!Trade.invitation || Other.invitation || !Matched())
            return Finish(TEXT("Expected a matching invitation from preflight"));
        UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_BERTH_JOINED"));
        Tap(EKeys::Gamepad_DPad_Right, EStep::PadOffer);
        break;
    }
    case EStep::PadOffer:
        if (Pilot.Trade.offer.credits != 1 || Trade.own.credits || !Matched())
            return Finish(TEXT("Expected one unsent credit"));
        Tap(EKeys::Gamepad_FaceButton_Bottom, EStep::PadReview);
        break;
    case EStep::PadReview:
        if (Pilot.Action || !Matched() || !Pilot.Trade.canConfirm(Trade)) return;
        if (Trade.own.credits != 1 || !Trade.other.empty()) return Finish(TEXT("Unexpected initial terms"));
        Reviewed = Trade.version;
        Tap(EKeys::Gamepad_FaceButton_Top, EStep::PadLocked);
        break;
    case EStep::PadLocked:
        if (Pilot.Action || !Matched() || !Trade.confirmed) return;
        if (Trade.version != Reviewed || Trade.otherConfirmed) return Finish(TEXT("Unexpected confirmation"));
        Step = EStep::PartnerEdit;
        break;
    case EStep::PartnerEdit:
        if (Trade.version == Reviewed || !Matched()) return;
        if (Trade.version != Reviewed + 1 || Trade.own.credits != 1 || Trade.other.credits != 2 ||
            Trade.confirmed || Trade.otherConfirmed)
            return Finish(TEXT("A partner edit must clear both confirmations"));
        // Wait for DrawTrade to present exactly these revised terms.
        if (!Pilot.Trade.canConfirm(Trade)) return;
        Reviewed = Trade.version;
        Tap(EKeys::Gamepad_FaceButton_Top, EStep::PadRelocked);
        break;
    case EStep::PadRelocked:
        if (Pilot.Action || !Matched() || !Trade.confirmed) return;
        if (Trade.version != Reviewed || Trade.otherConfirmed || Pilot.Trade.canConfirm(Trade))
            return Finish(TEXT("Unexpected revised confirmation"));
        UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_BERTH_RECONFIRMED"));
        FScreenshotRequest::RequestScreenshot(FPaths::GetPath(TradeCapture) / TEXT("TradePreflight.png"), false, false);
        Step = EStep::PadCapture;
        break;
    case EStep::PadCapture:
        if (FScreenshotRequest::IsScreenshotRequested()) return;
        Tap(EKeys::Gamepad_FaceButton_Right, EStep::PadCancel);
        break;
    case EStep::PadCancel:
    {
        const auto& Other = Partner->Encounter().trade;
        if (Pilot.Action || Trade.partner || Other.partner) return;
        if (Pilot.Trade.open || Trade.result != DorbitFlight::TradeResult::Cancelled ||
            Other.result != DorbitFlight::TradeResult::Cancelled)
            return Finish(TEXT("Controller withdrawal failed"));
        UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_BERTH_CANCELLED"));
        Step = EStep::PartnerInvite;
        break;
    }
    case EStep::PartnerInvite:
        if (!Matched()) return;
        if (Pilot.Trade.open || Trade.invitation || Trade.joined || !Partner->Encounter().trade.invitation)
            return Finish(TEXT("Missing inbound invitation in preflight"));
        Tap(EKeys::Gamepad_FaceButton_Bottom, EStep::PadReceive);
        break;
    case EStep::PadReceive:
        if (Pilot.Action) return;
        if (!Matched() || !Pilot.Trade.open || Trade.joined)
            return Finish(TEXT("Opening trade must not also accept"));
        Tap(EKeys::Gamepad_FaceButton_Bottom, EStep::PadAccept);
        break;
    case EStep::PadAccept:
        if (Pilot.Action || !Trade.joined || !Matched()) return;
        if (!Trade.own.empty() || !Trade.other.empty() || Trade.confirmed || Trade.otherConfirmed ||
            !Pilot.Trade.offer.empty() || Pilot.Trade.canConfirm(Trade))
            return Finish(TEXT("A fresh exchange inherited old terms"));
        UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_BERTH_ACCEPTED"));
        Step = EStep::PartnerTerms;
        break;
    case EStep::PartnerTerms:
        if (!Matched() || !Pilot.Trade.canConfirm(Trade)) return;
        if (Trade.other.credits != 2 || !Trade.own.empty()) return Finish(TEXT("Unexpected inbound offer"));
        Step = EStep::PartnerLock;
        break;
    case EStep::PartnerLock:
        if (!Matched() || !Trade.otherConfirmed) return;
        if (Trade.confirmed || !Pilot.Trade.canConfirm(Trade)) return Finish(TEXT("Unexpected reciprocal consent"));
        Partner->Leave();
        if (Partner->Socket || Partner->Ready()) return Finish(TEXT("Partner socket still open"));
        Partner.Reset();
        Step = EStep::PartnerGone;
        break;
    case EStep::PartnerGone:
        if (Trade.partner || Link->Pilots != 1) return;
        if (!Pilot.Trade.open || Trade.result != DorbitFlight::TradeResult::Disconnected ||
            Pilot.Trade.canConfirm(Trade) || !Pilot.Trade.offer.empty())
            return Finish(TEXT("Lost partner left a live offer"));
        UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_BERTH_PARTNER_LEFT"));
        Tap(EKeys::Gamepad_FaceButton_Right, EStep::PadBack);
        break;
    case EStep::PadBack:
        if (Pilot.Trade.open || Pilot.Action) return Finish(TEXT("Trade panel did not return to preflight"));
        Tap(EKeys::F7, EStep::OnlineMenu);
        break;
    case EStep::OnlineMenu:
        if (!At(Page::Home, 0) || !Link || !Link->Ready()) return Finish(TEXT("Online F7 failed"));
        Tap(EKeys::Down, EStep::Disconnect);
        break;
    case EStep::Disconnect:
        if (!At(Page::Home, 1) || !Link || !Link->Ready()) return Finish(TEXT("Expected disconnect option"));
        // Retain a reference so deleting the last shared pointer cannot mask
        // a missing explicit Leave() on the player's issued connection.
        Attempt = Link;
        Tap(EKeys::Enter, EStep::Recovery);
        break;
    case EStep::Recovery:
        if (bLost && Link) return; // Only the external operator stops the authority.
        if (bRejected ? (Pilot.Pulse != 3 || Pilot.Kite != 2 || Pilot.Rook != 5 ||
            Pilot.Batches != 100 || Pilot.ShipIndex != 1) : !DefaultEquipment())
            return Finish(TEXT("Unexpected guest selections after connection attempt"));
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
            if (!Attempt || Attempt->Socket || Attempt->Ready()) return Finish(TEXT("Issued connection still active"));
            Attempt.Reset();
            if (!Menu.Notice.StartsWith(TEXT("Disconnected."))) return Finish(TEXT("Missing disconnect notice"));
            UE_LOG(LogMenuSession, Display, TEXT("DORBIT_SESSION_DISCONNECTED"));
        }
        if (bRejoin && bHolding)
        {
            // Use the same connection form and proof checks on both passes.
            Step = EStep::Connect;
            break;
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
