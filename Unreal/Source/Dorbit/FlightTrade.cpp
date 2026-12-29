#include "FlightPilot.h"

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
    const float X = (Canvas->SizeX - 1330.f * Scale) * .5f;
    const float Y = (Canvas->SizeY - 800.f * Scale) * .5f;
    const FLinearColor White(.87f, .95f, 1.f), Muted(.56f, .72f, .81f);
    const FLinearColor Ice(.20f, .81f, .96f), Amber(1.f, .54f, .17f);
    const auto Line = [&](const FString& Text, float Left, float Top, FLinearColor Color, bool bBold = false)
    {
        DrawText(Text, Color, X + Left * Scale, Y + Top * Scale,
            bBold ? KeyFont.Get() : LabelFont.Get(), Scale * 1.18f);
    };
    DrawRect(FLinearColor(0, 0, 0, .48f), 0, 0, Canvas->SizeX, Canvas->SizeY);
    DrawRect(FLinearColor(.006f, .022f, .035f, .98f), X, Y, 1330 * Scale, 800 * Scale);
    DrawRect(Ice, X, Y, 1330 * Scale, 3 * Scale);
    Line(FString::Printf(TEXT("PILOT TRADE    /    Pilot %u    /    Wallet   %u CR"),
        Pilot.Link->Snapshot().owner, Pilot.Combat.View.credits), 40, 30, Ice, true);
    const bool bPad = Pilot.Menu.Pad.bActive;
    Line(bPad ? TEXT("B    Request cancel / close") : TEXT("Esc    Request cancel / close"), 1030, 30, White);
    Line(Pilot.Action ? TEXT("Waiting for server...") : TradeMessage(View.result), 40, 744, Amber, true);
    if (!View.partner)
    {
        Line(TEXT("AVAILABLE PILOTS    /    All sectors"), 40, 110, White, true);
        int32 Index = 0;
        for (auto Id : View.candidates)
        {
            if (!Id) break;
            const bool bSelected = Draft.selected == Id;
            Line(FString::Printf(TEXT("%s    Pilot %u"), bSelected ? TEXT(">") : TEXT(" "), Id),
                40, 168.f + Index++ * 46.f, bSelected ? Amber : White, bSelected);
        }
        if (!Index) Line(TEXT("Waiting for another available pilot."), 40, 168, Muted);
        Line(bPad ? TEXT("D-pad    Select pilot       A    Invite") : TEXT("Up / Down    Select pilot            1    Invite"), 40, 645, Ice, true);
        Line(TEXT("Trade up to 12 stored items and credits each. Either pilot can give a gift."), 40, 690, Muted);
        return;
    }
    Line(FString::Printf(TEXT("Partner   Pilot %u    /    Expires in %u s"), View.partner, View.seconds),
        40, 84, White, true);
    if (!View.joined)
    {
        Line(View.invitation ? TEXT("Invitation sent. Waiting for your partner.") :
            bPad ? TEXT("A    Accept this invitation to start negotiating") : TEXT("1    Accept this invitation to start negotiating"), 40, 182, Amber, true);
        Line(TEXT("No exchange until both pilots confirm the same offers."), 40, 244, Muted);
        return;
    }
    ShipStock Stock;
    Stock.load(ownerProfile(Pilot.Combat.View));
    Line(TEXT("STORAGE    /    Up or Down"), 40, 150, Ice, true);
    const auto Rows = TradeRows(Pilot.Combat.View, Draft.offer);
    const auto First = FMath::Clamp(Rows.IndexOfByKey(Draft.model) - 5, 0, Rows.Num() - 12);
    for (uint32 Row = 0; Row < 12; ++Row)
    {
        const auto Model = Rows[First + Row];
        const bool bSelected = Model == Draft.model;
        const auto Available = Model ? tradeAvailable(Stock, Pilot.Combat.View.engineering, Model) : Pilot.Combat.View.credits;
        Line(FString::Printf(TEXT("%s   %s    %u"), bSelected ? TEXT(">") : TEXT(" "), *TradeName(Model), Available),
            40, 202.f + Row * 33.f, bSelected ? Amber : Available ? White : Muted, bSelected);
    }
    const bool bDirty = !(Draft.offer == View.own);
    const auto Column = [&](float Left, const TradeOffer& Offer, const TCHAR* Title, bool bConfirmed, bool bUnsent)
    {
        Line(FString::Printf(TEXT("%s   /   %s"), Title, bUnsent ? TEXT("UNSENT") :
            bConfirmed ? TEXT("CONFIRMED") : TEXT("REVIEW")), Left, 150, bUnsent ? Amber : Ice, true);
        Line(FString::Printf(TEXT("%u CR    +    %u / 12 items"), Offer.credits, Offer.size()), Left, 202, White, true);
        int32 Row = 0;
        for (unsigned Model = 1; Model < EndTrade; ++Model)
            if (const auto Count = Offer.count(Model))
                Line(FString::Printf(TEXT("%u   x   %s"), Count, *TradeName(Model)), Left, 246.f + Row++ * 29.f, White);
    };
    Column(465, Draft.offer, TEXT("YOU GIVE"), View.confirmed != 0, bDirty);
    Column(885, View.other, TEXT("YOU GET"), View.otherConfirmed != 0, false);
    Pilot.Trade.presented(View);
    if (View.confirmed)
        Line(TEXT("Your offer is locked. Waiting for your partner. Esc requests cancellation."), 40, 650, Amber, true);
    else
    {
        Line(bPad ? TEXT("D-pad    Adjust     |     LB 100   RB 100,000   RT all     |     LT clear    X revert") : TEXT("Left / Right    Adjust     |     Credits    Shift 100   Ctrl 100,000   End all     |     Home clear    3 revert"),
            40, 634, Muted);
        if (bPad)
            Line(Draft.canConfirm(View) ? TEXT("A    Send offer           Y    Confirm both offers and trade when your partner confirms") :
                TEXT("A    Send offer           Review both saved offers before confirming"), 40, 687, Ice, true);
        else Line(Draft.canConfirm(View) ? TEXT("1    Send offer           2    Confirm both offers and trade when your partner confirms") :
            TEXT("1    Send offer           Review both saved offers before confirming"), 40, 687, Ice, true);
    }
}
