#include "FlightPilot.h"
#include "FlightPanels.h"

#include "FlightLink.h"
#include "PilotAccount.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

namespace
{
FString TradeName(uint32 Model)
{
    using namespace DorbitFlight;
    if (!Model) return TEXT("Credits");
    const auto Controller = tradeController(Model);
    if (Controller != Utilities::NoCopy) return UTF8_TO_TCHAR(Utilities::Controllers[Controller].name);
    if (const auto Grade = tradeGrade(Model))
    {
        const auto Id = tradeModel(Model);
        return FString::Printf(TEXT("%s +%u %s"), UTF8_TO_TCHAR(Engineering::name(Id)), Engineering::level(Grade),
            UTF8_TO_TCHAR(Engineering::path(Id, Grade > Engineering::MaxLevel)));
    }
    if (Model <= TradeGenerators) return UTF8_TO_TCHAR(LaserCatalog[Model - 1].name);
    if (Model <= TradeRacks) return UTF8_TO_TCHAR(GeneratorCatalog[Model - TradeGenerators - 1].name);
    if (Model > TradeUtilities) return UTF8_TO_TCHAR(Utilities::Catalog[Model - TradeUtilities - 1].name);
    const TCHAR* Other[] = {TEXT("Rook I"), TEXT("Rook II"), TEXT("Mender I"), TEXT("Mender II"), TEXT("Watchdog")};
    return Other[Model - TradeRacks - 1];
}

// Keep factory models in catalogue order. Append only owned specializations.
TArray<uint32> TradeRows(const DorbitFlight::EncounterView& View, const DorbitFlight::TradeOffer& Draft)
{
    using namespace DorbitFlight;
    TArray<uint32> Rows;
    for (unsigned Code = 0; Code <= TradeModels; ++Code) Rows.Add(Code);
    for (unsigned Code = FirstUpgrade; Code < EndUpgrade; ++Code)
        if (View.engineering.stored[tradeModel(Code) - 1][tradeGrade(Code) - 1] || Draft.count(Code)) Rows.Add(Code);
    for (unsigned Code = EndUpgrade; Code < EndTrade; ++Code)
        if (View.controllers[Code - EndUpgrade] || Draft.count(Code)) Rows.Add(Code);
    return Rows;
}
}

const TCHAR* AFlightHUD::TradeMessage(DorbitFlight::TradeResult Result)
{
    using R = DorbitFlight::TradeResult;
    switch (Result)
    {
    case R::Completed: return TEXT("Trade complete. Both inventories and wallets saved.");
    case R::Cancelled: return TEXT("Trade cancelled. No exchange.");
    case R::Disconnected: return TEXT("Partner disconnected. No exchange.");
    case R::Expired: return TEXT("Invitation or offer expired.");
    case R::LostShip: return TEXT("Ship unavailable. Wait for rescue.");
    case R::Changed: return TEXT("Inventory or wallet changed. Start again.");
    case R::Busy: return TEXT("Pilot already trading.");
    case R::Stale: return TEXT("Terms changed. Review both offers again.");
    case R::Waiting: return TEXT("Wait for the other pilot to join.");
    case R::Empty: return TEXT("Offer an item or credits first.");
    case R::NotStored: return TEXT("Remove fitted equipment before trading.");
    case R::Unaffordable: return TEXT("Insufficient credits. Reduce your offer.");
    case R::Limit: return TEXT("The exchange would exceed a pilot's limits.");
    case R::Inactive: return TEXT("This trade has ended.");
    case R::Invalid: return TEXT("Invalid request. Check the selected pilot and equipment.");
    default: return TEXT("");
    }
}

void AFlightPilot::SendTrade(DorbitFlight::TradeAction Command)
{
    using A = DorbitFlight::TradeAction;
    const auto& View = Combat.View.trade;
    Action = uint32(Command);
    Request = Combat.View.handled + 1;
    OrderedBatches = Command == A::Offer ? Trade.offer.batches() : 1;
    Transaction = 0;
    TradePayload = {};
    if (Command == A::Invite) TradePayload[0] = Trade.selected;
    else if (Command != A::List)
    {
        Transaction = View.version;
        TradePayload = (Command == A::Offer ? Trade.offer : DorbitFlight::TradeOffer{}).encode(View.token);
    }
}

bool AFlightPilot::TradeInput(APlayerController& PC, bool bMainMenu)
{
    using namespace DorbitFlight;
    using A = TradeAction;
    const auto& View = Combat.View.trade;
    using G = Gamepad;
    const auto& Pad = Menu.Pad;
    const bool bToggle = !bMainMenu && (Pad.bTrade || PC.WasInputKeyJustPressed(EKeys::F8));
    const bool bClose = Trade.open && (bMainMenu || bToggle || Pad.Navigate(EKeys::Escape) || PC.WasInputKeyJustPressed(EKeys::Escape));
    if (bClose)
    {
        Trade.close(View, Action == uint32(A::Invite) ? Request : 0);
    }
    else if (!Trade.open && bToggle && !Action && !Weapon && !Combat.View.rescue)
    {
        bHideHUD = false;
        Trade.open = true;
        Trade.offer = View.own;
        SendTrade(A::List);
        return true;
    }
    // A close can precede the invite acknowledgement. Only withdraw the
    // matching invitation, even if a replacement arrived on the same socket.
    if (Action || Weapon) return Trade.open || tradeAction(Action);
    if (Trade.withdraw(View))
    {
        SendTrade(A::Cancel);
        return true;
    }
    if (!Trade.open) return bClose; // Consume Esc without also closing the underlying services.
    if (Combat.View.rescue) return true;
    const bool bUp = Pad.Vertical < 0 || PC.WasInputKeyJustPressed(EKeys::Up);
    const bool bDown = Pad.Vertical > 0 || PC.WasInputKeyJustPressed(EKeys::Down);
    const bool bSend = Pad.Tap(G::A) || PC.WasInputKeyJustPressed(EKeys::One);
    if (!View.partner)
    {
        const auto& List = View.candidates;
        const auto End = std::find(List.begin(), List.end(), 0u);
        if (End == List.begin()) return true;
        const auto At = std::find(List.begin(), End, Trade.selected);
        if (At == End) Trade.selected = List.front();
        else if (bUp) Trade.selected = *(At == List.begin() ? End - 1 : At - 1);
        else if (bDown) Trade.selected = *(At + 1 == End ? List.begin() : At + 1);
        else if (bSend) SendTrade(A::Invite);
        return true;
    }
    if (!View.joined)
    {
        if (bSend && !View.invitation) SendTrade(A::Join);
        return true;
    }
    if (View.confirmed) return true;
    if (bUp || bDown)
    {
        const auto Rows = TradeRows(Combat.View, Trade.offer);
        const auto Row = FMath::Max(0, Rows.IndexOfByKey(Trade.model));
        Trade.model = Rows[(Row + (bDown ? 1 : Rows.Num() - 1)) % Rows.Num()];
    }
    const bool bLess = Pad.Horizontal < 0 || PC.WasInputKeyJustPressed(EKeys::Left);
    const bool bMore = Pad.Horizontal > 0 || PC.WasInputKeyJustPressed(EKeys::Right);
    if (Pad.Tap(G::LT) || PC.WasInputKeyJustPressed(EKeys::Home)) Trade.offer = {};
    if (Pad.Tap(G::X) || PC.WasInputKeyJustPressed(EKeys::Three)) Trade.offer = View.own;
    if (!Trade.model)
    {
        auto& Amount = Trade.offer.credits;
        const bool bShift = Pad.Down(G::LB) || PC.IsInputKeyDown(EKeys::LeftShift) || PC.IsInputKeyDown(EKeys::RightShift);
        const bool bCtrl = Pad.Down(G::RB) || PC.IsInputKeyDown(EKeys::LeftControl) || PC.IsInputKeyDown(EKeys::RightControl);
        const uint32 Step = bCtrl ? 100000u : bShift ? 100u : 1u;
        if (bLess) Amount -= FMath::Min(Amount, Step);
        if (bMore) Amount = FMath::Min(Amount + Step, Combat.View.credits);
        if (Pad.Tap(G::RT) || PC.WasInputKeyJustPressed(EKeys::End)) Amount = Combat.View.credits;
    }
    else if (bLess || bMore)
    {
        ShipStock Stock;
        Stock.load(ownerProfile(Combat.View));
        Trade.adjust(bMore, tradeAvailable(Stock, Combat.View.engineering, Trade.model));
    }
    if (bSend) SendTrade(A::Offer);
    else if ((Pad.Tap(G::Y) || PC.WasInputKeyJustPressed(EKeys::Two)) && Trade.canConfirm(View)) SendTrade(A::Confirm);
    return true;
}

void AFlightHUD::DrawTrade(AFlightPilot& Pilot, float Scale)
{
    using namespace DorbitFlight;
    const auto& Draft = Pilot.Trade;
    const auto& View = Pilot.Combat.View.trade;
    auto& Fx=Pilot.Deck.Panels;
    const bool Pad=Pilot.Menu.Pad.bActive;
    FStationKit K{*this,*Canvas,InstrumentMask,LabelFont,KeyFont,ConsoleArt,Fx,Scale,Pilot.Menu.bReducedMotion};
    const int PanelId=!View.partner ? FFlightDeck::CrewPanel :
        View.joined ? FFlightDeck::TradePanel : FFlightDeck::InvitePanel;
    FFlightPanels Motion(Fx,K,*GetOwningPlayerController(),PanelId,Pad);
    const auto PilotId=Pilot.Link ? Pilot.Link->Snapshot().owner : Pilot.Drive.Ship.id;
    K.Title(FString::Printf(TEXT("PILOT %u"),PilotId),TEXT("Pilot trade"));
    K.Hint({1534,150,338,44},Pad ? TEXT("B") : TEXT("ESC"),TEXT("REQUEST CANCEL / CLOSE"));
    if (View.partner)
        K.Text(FString::Printf(TEXT("Pilot %u    /    %u s remaining"),View.partner,View.seconds),1160,171,K.Ink,23);
    const bool Waiting=Pilot.Action || Pilot.Weapon;
    K.Text(Waiting ? TEXT("Waiting for server...") : TradeMessage(View.result),312,1044,K.Amber,22);
    const Station::Rect Bounds{312,222,1560,795};
    const FString SendKey=Pad ? TEXT("A") : TEXT("1");
    if (!View.joined)
    {
        K.Glass({312,222,750,795});
        K.Glass({1078,222,794,795});
        K.Section(View.partner ? TEXT("PARTNER") : TEXT("AVAILABLE PILOTS"),344,269,1027);
        int Index=0;
        const auto PilotTile=[&](uint32 Id,bool Selected)
        {
            const Station::Rect R{344,307.+65.*Index,682,57};
            K.Tile(R,Selected);
            Motion.Track(R,Selected,Index==1 || View.partner);
            K.Text(FString::Printf(TEXT("Pilot %u"),Id),R.x+20,R.y+28,Selected ? K.Amber : K.Ink,24);
            K.Text(Selected ? TEXT("SELECTED") : TEXT("AVAILABLE"),R.x+R.w-20,R.y+28,Selected ? K.Amber : K.Muted,18,1,2);
            ++Index;
        };
        if (View.partner) PilotTile(View.partner,true);
        else for (const auto Id : View.candidates)
        {
            if (!Id) break;
            PilotTile(Id,Draft.selected==Id);
        }
        if (!Index) K.Text(TEXT("Waiting for another available pilot."),344,339,K.Muted,24);
        if (!View.partner && Index) K.Hint({344,966,620,40},Pad ? TEXT("D-PAD") : TEXT("UP / DOWN"),TEXT("SELECT PILOT"));
        K.Section(TEXT("EXCHANGE"),1110,269,1836);
        K.Image(TEXT("wallet"),{1427,376,96,96},K.Amber);
        K.Text(View.partner ? TEXT("Trade invitation") : TEXT("All sectors"),1475,539,K.Ink,36,.5,2,670,true);
        K.Text(TEXT("Each pilot can offer credits and up to 12 stored items."),1475,611,K.Ink,23,.5);
        K.Text(TEXT("Gifts are allowed. Both pilots must confirm the same offers."),1475,653,K.Muted,22,.5);
        const bool Enabled=Index && !Waiting && !View.invitation && (View.partner || Draft.selected);
        K.Text(!Index ? TEXT("No pilots available") : View.invitation ? TEXT("Invitation sent. Waiting for your partner.") :
            View.partner ? TEXT("Accept to review offers.") : TEXT("Invite the selected pilot."),1475,837,K.Muted,22,.5);
        K.Button({1110,886,726,87},View.invitation ? TEXT("Invitation sent") :
            View.partner ? TEXT("Accept invitation") : TEXT("Invite pilot"),true,Enabled,Enabled ? SendKey : FString());
        Motion.Finish(Bounds);
        return;
    }
    ShipStock Stock;
    Stock.load(ownerProfile(Pilot.Combat.View));
    K.Glass({312,222,538,795});
    K.Section(TEXT("STORAGE"),340,265,821);
    const auto Rows=TradeRows(Pilot.Combat.View,Draft.offer);
    const auto First=FMath::Clamp(Rows.IndexOfByKey(Draft.model)-5,0,Rows.Num()-12);
    const auto Icon=[&](uint32 Model,double X,double Y,double Size)
    {
        const Station::Rect R{X,Y,Size,Size};
        if (!Model) K.Image(TEXT("wallet"),R,K.Amber);
        else if (Model<=TradeRacks)
        {
            const bool Laser=Model<=TradeGenerators;
            K.Gear(Laser ? Model-1 : Model-TradeGenerators-1,Laser,R);
        }
        else K.Image(TEXT("cargo"),R,K.Muted);
    };
    for (int I=0;I<12;++I)
    {
        const auto Model=Rows[First+I];
        const bool Selected=Model==Draft.model;
        const auto Available=Model ? tradeAvailable(Stock,Pilot.Combat.View.engineering,Model) : Pilot.Combat.View.credits;
        const Station::Rect R{340,296.+52*I,482,47};
        K.Tile(R,Selected && !View.confirmed);
        if (!View.confirmed) Motion.Track(R,Selected,I==2);
        Icon(Model,351,R.y+5,37);
        K.Text(TradeName(Model),402,R.y+23,Available ? K.Ink : K.Muted,21,0,0,258);
        K.Text(K.Number(Available),800,R.y+23,Selected ? K.Amber : Available ? K.Ink : K.Muted,21,1,0,134,true);
    }
    if (View.confirmed) K.Text(TEXT("Storage locked for this exchange"),340,964,K.Muted,21);
    else
    {
        K.Hint({340,945,474,36},Pad ? TEXT("D-PAD") : TEXT("ARROWS"),TEXT("SELECT / ADJUST"));
        K.Text(Pad ? TEXT("LB  100     RB  100,000     RT  All") : TEXT("Shift  100      Ctrl  100,000      End  All"),340,994,K.Muted,19);
    }
    const bool Dirty=!(Draft.offer==View.own);
    const auto Column=[&](double X,const TradeOffer& Offer,const TCHAR* Title,bool Confirmed,bool Unsent)
    {
        K.Glass({X,222,495,608});
        K.Section(Title,X+26,265,X+294);
        K.Text(Unsent ? TEXT("UNSENT") : Confirmed ? TEXT("CONFIRMED") : TEXT("REVIEW"),
            X+470,265,Unsent ? K.Amber : Confirmed ? K.Ready : K.Muted,18,1,2);
        K.Text(K.Credits(Offer.credits),X+26,315,K.Ink,28,0,1,310,true);
        K.Text(FString::Printf(TEXT("%u / 12 items"),Offer.size()),X+468,315,K.Muted,20,1);
        K.Box({X+26,345,443,1},K.LineColor);
        int Row=0;
        for (unsigned Model=1; Model<EndTrade; ++Model)
            if (const auto Count=Offer.count(Model))
            {
                const double Y=370.+37.*Row++;
                Icon(Model,X+27,Y-16,32);
                K.Text(TradeName(Model),X+72,Y,K.Ink,21,0,0,315);
                K.Text(K.Number(Count),X+466,Y,K.Ink,22,1);
            }
        if (!Row) K.Text(TEXT("No items offered"),X+26,386,K.Muted,21);
    };
    Column(866,Draft.offer,TEXT("YOU GIVE"),View.confirmed!=0,Dirty);
    Column(1377,View.other,TEXT("YOU GET"),View.otherConfirmed!=0,false);
    Pilot.Trade.presented(View);
    const bool CanConfirm=Draft.canConfirm(View) && !Waiting;
    K.Glass({866,846,1006,171});
    K.Text(View.confirmed ? TEXT("Offer locked. Waiting for the other pilot. Request cancellation to leave.") :
        Dirty ? TEXT("Send your changes before confirming.") :
        CanConfirm ? TEXT("Confirm both offers. The exchange completes when both pilots confirm.") :
        TEXT("Review both saved offers before confirming."),893,882,K.Ink,21,0,0,950);
    if (!View.confirmed)
        K.Text(Pad ? TEXT("LT   Clear       X   Revert") : TEXT("Home   Clear       3   Revert"),893,959,K.Muted,20);
    const bool CanSend=!Waiting && !View.confirmed;
    K.Button({1180,918,310,76},TEXT("Send offer"),!CanConfirm && CanSend,CanSend,CanSend ? SendKey : FString());
    K.Button({1504,918,336,76},View.confirmed ? TEXT("Locked") : TEXT("Confirm"),CanConfirm,CanConfirm,
        !CanConfirm ? TEXT("") : Pad ? TEXT("Y") : TEXT("2"));
    Motion.Finish(Bounds);
}
