#include "FlightPilot.h"
#include "StationKit.h"
#include "CampaignGuide.h"
#include "RollCallHUD.h"
#include "EngineeringHUD.h"
#include "CampaignCockpitCheck.h"
#include "GateNavigation.h"
#include "PilotAccount.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "InputCoreTypes.h"

namespace StationTables
{
FString ForecastTime(int Seconds)
{
    if (Seconds < 0) return TEXT("-");
    if (!Seconds) return TEXT("now");
    if (Seconds < 60) return FString::Printf(TEXT("%ds"), Seconds);
    return FString::Printf(TEXT("%dh %02dm"), Seconds / 3600, Seconds / 60 % 60);
}
}

const TCHAR* AFlightHUD::StationReply(const AFlightPilot& P) const
{
    const auto& Fight = P.Combat.View;
    const auto& Drive = P.Drive;
    const auto& Assault = Fight.assault;
    using DorbitFlight::StationResult;
    const TCHAR* Message = TEXT("Request declined");
    switch (StationResult(Fight.result))
    {
    case StationResult::Ok: Message = TEXT("Confirmed"); break;
    case StationResult::ShipOwned: Message = TEXT("You already own this ship"); break;
    case StationResult::ShipMissing: Message = TEXT("Buy this hull before switching"); break;
    case StationResult::ShipActive: Message = TEXT("Already flying this ship"); break;
    case StationResult::Duplicate: Message = TEXT("Already processed"); break;
    case StationResult::Busy: Message = TEXT("Please try again"); break;
    case StationResult::OutOfRange: Message = TEXT("Approach within 50 m of the gate"); break;
    case StationResult::Stabilizing: Message = TEXT("Wait two seconds between jumps"); break;
    case StationResult::RelayOffline: Message = TEXT("Commission the local facility in the campaign"); break;
    case StationResult::RelayJammed: Message = !Drive.Ship.map && Assault.jam ?
        TEXT("Relay jammed. Repair the three emitters") : TEXT("Relay jammed. Hold within 42 m of the local beacon"); break;
    case StationResult::RelayRange: Message = TEXT("Approach within 65 m of the facility or local beacon"); break;
    case StationResult::OutOfService: Message = TEXT("Move closer, stop and wait 5 s after a hit"); break;
    case StationResult::NoStoredLaser: Message = TEXT("No laser in storage"); break;
    case StationResult::SlotsFull: Message = TEXT("No open laser slot"); break;
    case StationResult::InsufficientCredits: Message = TEXT("Insufficient credits"); break;
    case StationResult::CatchingUp: Message = TEXT("Foundry catching up, try again shortly"); break;
    case StationResult::SkillMax: Message = TEXT("Skill complete"); break;
    case StationResult::SkillLocked: Message = TEXT("Complete the preceding skill first"); break;
    case StationResult::ResearchCap: Message = TEXT("30 levels spent. Reset to specialize differently."); break;
    case StationResult::NeedPoint: Message = TEXT("Complete a hunt to earn research points"); break;
    case StationResult::CopyChanged: Message = TEXT("Item or level changed. Review the copy."); break;
    case StationResult::PathLocked: Message = TEXT("This copy already has a specialization"); break;
    case StationResult::GradeMax: Message = TEXT("Maximum equipment level reached"); break;
    case StationResult::NeedSurveys: Message = TEXT("Survey three hidden sites to unlock +6 and above"); break;
    case StationResult::NeedStock: Message = TEXT("Insufficient Foundry materials"); break;
    case StationResult::NoSkills: Message = TEXT("Nothing researched yet"); break;
    case StationResult::InTransit: Message = TEXT("Wait for the shipment to arrive"); break;
    case StationResult::NoShipment: Message = TEXT("No active shipment"); break;
    case StationResult::NoTransport: Message = TEXT("Transport must be enabled and powered"); break;
    case StationResult::NoManifest: Message = TEXT("Select resources to send"); break;
    case StationResult::NoSpace: Message = TEXT("Not enough free cargo space"); break;
    case StationResult::QueueFull: Message = TEXT("Collector robot queue full"); break;
    case StationResult::NeedCargo: Message = TEXT("Not enough of this resource in cargo"); break;
    case StationResult::IncompatibleBoost: Message = TEXT("Select a compatible resource"); break;
    case StationResult::ConfirmBoost: Message = TEXT("Hold Shift with the group key to discard the current reserve"); break;
    case StationResult::ReserveFull: Message = TEXT("Boost reserve limit reached"); break;
    case StationResult::NoRecipe: Message = TEXT("This resource cannot be refined aboard ship"); break;
    case StationResult::NeedIngredients: Message = TEXT("Not enough ingredients in cargo"); break;
    case StationResult::RewardLaser: Message = TEXT("Tern V is a gate reward"); break;
    case StationResult::UnavailableGenerator: Message = TEXT("Unavailable in the shop"); break;
    case StationResult::SlotOccupied: Message = TEXT("Store the installed item first"); break;
    case StationResult::NoGenerator: Message = TEXT("None of this model in storage"); break;
    case StationResult::EmptySlot: Message = TEXT("That slot is empty"); break;
    case StationResult::MissingExtra: Message = TEXT("Equipment unavailable. Check your fitting."); break;
    case StationResult::ExtraFitted: Message = TEXT("Already fitted"); break;
    case StationResult::RobotStarted: Message = TEXT("Manual repair requested"); break;
    case StationResult::RobotStopped: Message = TEXT("Manual repair stopped"); break;
    case StationResult::Repaired: Message = TEXT("Hull is already repaired"); break;
    case StationResult::CombatLock: Message = TEXT("Wait five seconds outside combat"); break;
    case StationResult::HoldFull: Message = TEXT("Sell excess cargo before reducing hold capacity"); break;
    case StationResult::FixedModule: Message = TEXT("Fixed module"); break;
    case StationResult::Building: Message = TEXT("Upgrade in progress"); break;
    case StationResult::MaxLevel: Message = TEXT("Maximum module level"); break;
    case StationResult::NeedBasic: Message = TEXT("Upgrade Basic first"); break;
    case StationResult::NeedOre: Message = TEXT("Insufficient raw ore"); break;
    case StationResult::NoJob: Message = TEXT("No active upgrade"); break;
    case StationResult::Unbuilt: Message = TEXT("Build this module first"); break;
    case StationResult::RackFitted: Message = TEXT("Already fitted"); break;
    case StationResult::MissingRack: Message = TEXT("No launcher of this model in storage"); break;
    case StationResult::HuntActive: Message = TEXT("Hunt already active"); break;
    case StationResult::NoHunt: Message = TEXT("No active hunt for that target"); break;
    case StationResult::HuntsFull: Message = TEXT("Complete or abandon one of your three hunts first"); break;
    case StationResult::HuntChanged: Message = TEXT("Hunt changed. Check the board for the current run."); break;
    case StationResult::Docked: Message = TEXT("Launch before requesting repairs"); break;
    case StationResult::Empty: Message = TEXT("Cargo hold empty"); break;
    case StationResult::StoryChanged: Message = TEXT("Campaign objective changed. Check L for orders."); break;
    case StationResult::JobChanged: Message = TEXT("Check Roll Call for the current job status."); break;
    case StationResult::RewardFull: Message = TEXT("Make room for both credits and research points before deciding."); break;
    case StationResult::SignalActive: Message = TEXT("Operation already active"); break;
    case StationResult::SignalDone: Message = TEXT("Operation complete. Assemble the gate to repeat it."); break;
    case StationResult::GateBusy: Message = Assault.phase != DorbitFlight::Assault::Phase::Idle ?
        TEXT("Wait for the Outpost assault to end") : TEXT("Another gate run is still active"); break;
    case StationResult::NeedParts: Message = TEXT("Collect more gate parts"); break;
    case StationResult::GateClosed: Message = TEXT("This gate is closed"); break;
    case StationResult::NoLives: Message = TEXT("No lives left in this run"); break;
    case StationResult::Sealed: Message = TEXT("Clear the wave to unlock the exit"); break;
    case StationResult::WalletFull: Message = TEXT("Credit limit reached"); break;
    case StationResult::AmmoFull: Message = TEXT("Ammunition limit reached"); break;
    case StationResult::Dead: Message = TEXT("Wait for rescue"); break;
    default: break;
    }
    return P.Action ? TEXT("Sending request") : Message;
}

// Keep unconverted services on the same coordinate system as their row hit targets.
void AFlightHUD::DrawStationTables(AFlightPilot* Pilot,FStationKit& Kit)
{
    using StationTables::ForecastTime;
    using RoleColor = FFlightMenu::ERole;
    using G = DorbitFlight::Gamepad;
    namespace Galaxy = DorbitFlight::GalaxyGates;
    const auto& Drive = Pilot->Drive;
    const auto& Fight = Pilot->Combat.View;
    const auto& Options = Pilot->Menu;
    const auto& Deck = Pilot->Deck;
    const auto& Pad = Options.Pad;
    const auto& GateRun = Fight.gate;
    const auto* Arena = Galaxy::find(Drive.Ship.map);
    const bool bExitSealed = Arena && GateRun.phase == Galaxy::Phase::Fighting;
    const auto& ActiveHull = DorbitFlight::ShipCatalog[Fight.yard.active];
    constexpr uint32 BoostResources[] = {DorbitFlight::FoundryBalance::Emberglass, DorbitFlight::FoundryBalance::Jadesteel,
        DorbitFlight::FoundryBalance::Sunsteel, DorbitFlight::FoundryBalance::Violetite};
    const float Left = 54.f;
    const auto White = Kit.Ink, Ice = Kit.Ready, Amber = Kit.Amber, Muted = Kit.Muted;
    Station::Rect Bounds;
    const auto FlightPanel = [&](float X,float Y,float W,float H)
    {
        Bounds=Station::table(X,Y,W,H);
        Kit.Glass(Bounds);
    };
    const auto Label = [&](const FString& Text,float X,float Y,FLinearColor Color,UFont* Font,float Align=0.f,
                           bool = false,float Width=0.f,bool = false)
    {
        const auto R = Station::table(X,Y);
        const double Room = Align ? R.x-Bounds.x-12 : Bounds.x+Bounds.w-R.x-12;
        Kit.Text(Text,R.x,R.y,Color,17,Align,0,Width ? FMath::Min(Width*.859,Room) : Room,Font == KeyFont);
    };
    const auto Stroke = [&](FVector2D A,FVector2D B,FLinearColor Color,float Thickness)
    {
        const auto Start = Station::table(A.X,A.Y), End = Station::table(B.X,B.Y);
        Kit.Line(Start.x,Start.y,End.x,End.y,Color,Thickness);
    };
    const auto KeyText = [&](FKey K)
    {
        if (Pad.bActive)
        {
            if (K == EKeys::RightMouseButton) return FString(TEXT("RS"));
            if (K == EKeys::LeftShift) return Pad.Label(G::Boost);
            if (K == EKeys::Tab) return Pad.Label(G::Cycle);
            if (K == EKeys::P) return Pad.Label(G::Autopilot);
            if (K == EKeys::M) return Pad.Label(G::Map);
            if (K == EKeys::J) return Pad.Label(G::Jump);
            if (K == EKeys::R) return Pad.Label(G::RepairHull);
            if (K == EKeys::SpaceBar) return Pad.Label(G::Fire);
            if (K == EKeys::F) return Pad.Label(G::Rocket);
            if (K == EKeys::G) return Pad.Label(G::Launcher);
            if (K == EKeys::Q) return Pad.Label(G::Descend);
            if (K == EKeys::E) return Pad.Label(G::Rise);
            if (K == EKeys::X) return Pad.Label(G::Evade);
            if (K == EKeys::V) return Pad.Label(G::Cruise);
            if (K == EKeys::Y) return Pad.Label(G::Cycle);
            if (K == EKeys::W || K == EKeys::S || K == EKeys::A || K == EKeys::D) return FString(TEXT("LS"));
        }
        return Pilot->bStation ? K.GetDisplayName().ToString() : Deck.Caption(K);
    };
    const auto FlightHint = [&](FKey K) { return Pad.bActive ? KeyText(K) : Deck.Caption(K); };
    const auto RelayKey = [&]() { return Pad.bActive ? Pad.Label(G::Relay) : Deck.Caption(EKeys::J); };
    static const TCHAR* const Tiers[] = {TEXT("I"), TEXT("II"), TEXT("III"), TEXT("IV")};
    const TCHAR* const RookName = Pilot->Rook == 4 ? TEXT("S") : TEXT("H");
    const auto Loaded = Fight.launcherType == Pilot->Rook ? Fight.loaded : 0u;
    const auto Available = Fight.rockets[Pilot->Rook] - FMath::Min(Loaded, Fight.rockets[Pilot->Rook]);
    const auto Inventory = Pilot->bStation ? DorbitFlight::ownerProfile(Fight) : DorbitFlight::StationProfile{};
    DorbitFlight::ShipStock StoredGear;
    if (Pilot->bStation) StoredGear.load(Inventory);
    const auto DrawController = [&](uint32 Extra, float X, float Y)
    {
        const auto Index = StoredGear.selectController(Extra, Pilot->StoredController);
        if (Index == DorbitFlight::Utilities::NoCopy) return;
        const auto& Copy = DorbitFlight::Utilities::Controllers[Index];
        Kit.Text(FString::Printf(TEXT("To fit    %s    x %u    /    Home or pad X    Next stored copy"),
            UTF8_TO_TCHAR(Copy.name), StoredGear.controllers[Index]), Station::table(X,Y).x, Station::table(X,Y).y, Amber, 16., 0., 0., 1124.);
    };
    namespace Hunts = DorbitFlight::Hunts;
    const auto* ActiveGate = Galaxy::find(GateRun.map);
    if (Pilot->bStation && Pilot->Panel == EServicePanel::Engineering)
    {
        FlightPanel(Left - 18, 142, 1360, 642);
        Pilot->DisplayedUpgrade = DorbitFlight::Engineering::quote(Inventory,Pilot->Workshop,Fight.life);
        DorbitFlight::Engineering::DrawEngineering(Inventory, Pilot->Workshop, Left, LabelFont, KeyFont, Label);
    }
    else if (Pilot->bStation && Pilot->Panel == EServicePanel::Galaxy)
    {
        const float X = Left, Y = 166.f, Detail = X + 345.f;
        const auto Index = Pilot->GateIndex;
        const auto& Gate = Galaxy::Catalog[Index];
        const auto& Signal = Gate.signal;
        const auto& Stock = GateRun.progress.gates[Index];
        const auto& Reward = Gate.reward;
        FlightPanel(X - 18, Y - 24, 1120, 350);
        Label(TEXT("GALAXY GATES    /    Up and Down to select    /    Tab for services"), X, Y, Ice, KeyFont);
        for (uint32 I = 0; I < 3; ++I)
        {
            const auto& Option = Galaxy::Catalog[I];
            const auto Color = I == Index ? Amber : White;
            const float Row = Y + 45 + I * 36;
            Label(FString::Printf(TEXT("%s %s"), I == Index ? TEXT(">") : TEXT(" "),
                UTF8_TO_TCHAR(Option.name)), X, Row, Color, KeyFont);
            Label(FString::Printf(TEXT("%u / %u parts"), GateRun.progress.gates[I].parts, Option.cost),
                X + 290, Row, Color, LabelFont, 1.f);
        }
        Label(FString::Printf(TEXT("%s    /    %s"), UTF8_TO_TCHAR(Signal.title),
            UTF8_TO_TCHAR(Galaxy::locationName(Signal.map))), Detail, Y + 45, Ice, KeyFont);
        Label(Stock.signal == Galaxy::SignalState::Done ? FString(TEXT("Complete    /    Assemble to reset the operation")) :
            FString::Printf(TEXT("%s    /    Recover %u of %u parts from local kills"),
                Stock.signal == Galaxy::SignalState::Active ? TEXT("Active") : TEXT("1    Accept operation"),
                Stock.progress, Signal.required), Detail, Y + 75, White, LabelFont);
        Label(FString::Printf(TEXT("Operation    +%u parts    +%u CR    +%u RP"), Signal.cache,
            Signal.credits, Signal.research), Detail, Y + 105, Muted, LabelFont);
        Label(FString::Printf(TEXT("2    Assemble for %u parts    /    %s    /    %u waves    /    3 lives"),
            Gate.cost, UTF8_TO_TCHAR(Gate.arena), Gate.waves), Detail, Y + 152, Amber, KeyFont);
        Label(FString::Printf(TEXT("Victory    +%u CR    +%u RP    +%u Pulse IV    /    %u%% %s"),
            Reward.credits, Reward.research, Reward.pulseIV, Reward.percent,
            Reward.item == Galaxy::Item::TernV ? TEXT("Tern V") : TEXT("Ward IV")), Detail, Y + 182, White, LabelFont);
        static constexpr const TCHAR* Briefings[] = {
            TEXT("Dr. Imani Sato    /    Track the signal on M2. Recover the gate segments from patrol wrecks."),
            TEXT("Chief Engineer Tomas Brell    /    The siege manifest points to M3. Bring back heavy gate segments."),
            TEXT("Commander Rhea Vance    /    We decoded the M4 relay. Intercept the patrols and recover their cores.")
        };
        Label(Briefings[Index], X, Y + 216, White, LabelFont);
        Label(TEXT("Active operation    /    Help kill a patrol on that map to guarantee a matching part in its loot."),
            X, Y + 241, Muted, LabelFont);
        Label(TEXT("Amber diamond    /    Fly within 12 m. Parts fit even with a full hold, up to 999 per gate."),
            X, Y + 266, Muted, LabelFont);
        FString Guide;
        if (bExitSealed) Guide = TEXT("Exit sealed    /    Clear the wave first");
        else if (Arena) Guide = FString::Printf(TEXT("3    Mark exit to M1    /    %s to approach    /    %s within 50 m"),
            *FlightHint(EKeys::P), *FlightHint(EKeys::J));
        else if (ActiveGate && !GateRun.openMap()) Guide = TEXT("Victory    /    Wait for the arena to close");
        else if (ActiveGate && !GateRun.lives) Guide = TEXT("No lives left    /    Your crew can finish the run");
        else if (ActiveGate)
            Guide = FString::Printf(TEXT("3    %s %s on M1    /    %s to approach    /    %s within 50 m"),
                Drive.Ship.docked ? TEXT("Launch and mark") : TEXT("Mark"), UTF8_TO_TCHAR(ActiveGate->name),
                *FlightHint(EKeys::P), *FlightHint(EKeys::J));
        else if (Fight.drops.closed == Galaxy::DropView::Exhausted)
            Guide = TEXT("Last gate lost    /    All entrants ran out of lives. Assemble a new gate to try again.");
        else if (Fight.drops.closed == Galaxy::DropView::Abandoned)
            Guide = TEXT("Last gate closed    /    Arena empty for two minutes. Assemble a new gate to try again.");
        else Guide = TEXT("Gates open on M1 and close after two empty minutes. Spent parts are lost.");
        Label(Guide, X, Y + 294, Ice, KeyFont);
    }
    else if (Pilot->bStation && Pilot->Panel == EServicePanel::Hunts)
    {
        const int32 Selected = Pilot->HuntBoard.selected;
        const int32 Active = Hunts::count(Fight);
        FlightPanel(Left - 18, 142, 1050, 625);
        Label(FString::Printf(TEXT("HUNT BOARD    /    %d of 3 active    /    %u research points"),
            Active, Fight.points), Left, 172, Ice, KeyFont);
        Label(TEXT("Up / Down    Select        Right    Next active        Tab    Services        B    Close"),
            Left, 204, Muted, LabelFont);
        Label(TEXT("TARGET"), Left + 24, 246, Muted, LabelFont);
        Label(TEXT("SECTOR"), Left + 200, 246, Muted, LabelFont);
        Label(TEXT("KILLS"), Left + 440, 246, Muted, LabelFont);
        Label(TEXT("REWARD"), Left + 580, 246, Muted, LabelFont);
        Label(TEXT("STATUS"), Left + 844, 246, Muted, LabelFont);
        for (int32 I = 0; I < Hunts::Count; ++I)
        {
            const auto& Offer = Hunts::Offers[I];
            const auto* Run = Hunts::find(Fight, Offer.species);
            const auto Color = I == Selected ? Ice : Run ? White : Muted;
            const float Row = 278.f + 31.f * I;
            if (I == Selected)
            {
                Kit.Box(Station::table(Left-6,Row-15,1026,30), Kit.Selected);
                Label(TEXT(">"), Left, Row, Color, KeyFont);
            }
            Label(UTF8_TO_TCHAR(Offer.target().model), Left + 24, Row, Color, KeyFont);
            Label(UTF8_TO_TCHAR(DorbitFlight::SectorRoutes::find(Offer.map)->name), Left + 200, Row, Color, LabelFont);
            Label(FString::Printf(TEXT("%u / %u"), Run ? Run->progress : 0u, Run ? Run->required : Offer.required),
                Left + 440, Row, Color, LabelFont);
            Label(FString::Printf(TEXT("%u CR    +%u RP"), Run ? Run->reward : Offer.reward,
                Run ? Run->research : Offer.research), Left + 580, Row, Color, LabelFont);
            Label(!Run ? TEXT("Available") : Run->ready() ? TEXT("Wallet full") : TEXT("Active"),
                Left + 844, Row, Run && Run->ready() ? Amber : Color, LabelFont);
        }
        const auto& Pick = Hunts::Offers[Selected];
        const auto* Current = Hunts::find(Fight, Pick.species);
        Label(FString::Printf(TEXT("%s    /    %.0f damage per shot    /    %.0f m range    /    %d CR shared bounty"),
            UTF8_TO_TCHAR(Pick.target().model), Pick.target().damage, Pick.target().range * .01, Pick.target().reward),
            Left, 670, White, LabelFont);
        Label(Current && Current->ready() ? TEXT("Payment pending. Make room in your wallet or press 6 to forfeit the reward.") :
            Current ? TEXT("6    Abandon this hunt and lose its progress") :
            Active == Hunts::Limit ? TEXT("Complete or abandon a hunt to free a slot.") : TEXT("5    Accept this hunt"),
            Left, 706, Ice, KeyFont);
        Label(TEXT("Damage the target to earn full hunt progress. Rewards pay automatically. Abandoning is free."),
            Left, 738, Muted, LabelFont);
    }
    else if (Pilot->bStation && Pilot->Panel == EServicePanel::Boosts)
    {
        const float X = Left, Y = 166.f;
        const uint32 Selected = BoostResources[Pilot->BoostIndex], Amount = Pilot->BoostAmount;
        const bool bEnough = Amount <= Fight.hold[Selected];
        static const TCHAR* const Groups[] = {TEXT("Lasers"), TEXT("Rockets"), TEXT("Shields"), TEXT("Engines")};
        FlightPanel(X - 18, Y - 24, 1280, 310);
        Label(TEXT("RESOURCE BOOSTS    /    Up or Down to select cargo    /    Tab for shipyard"), X, Y, Ice, KeyFont);
        for (uint32 I = 0; I < 4; ++I)
        {
            const uint32 Resource = BoostResources[I];
            Label(FString::Printf(TEXT("%s %s    %u held"), Resource == Selected ? TEXT(">") : TEXT(" "),
                UTF8_TO_TCHAR(DorbitFlight::FoundryResourceNames[Resource]), Fight.hold[Resource]),
                X + 300.f * I, Y + 34, Resource == Selected ? Amber : White, LabelFont);
        }
        Label(FString::Printf(TEXT("Spend %u    /    Left or Right for 1, Shift for 10    /    Home for one, End for all%s"),
            Amount, bEnough ? TEXT("") : TEXT("    /    Not enough cargo")), X, Y + 62, bEnough ? Ice : Amber, LabelFont);
        for (uint32 I = 0; I < DorbitFlight::BoostCount; ++I)
        {
            const auto& Current = Fight.boosts.groups[I];
            const uint32 Percent = DorbitFlight::boostPercent(I, Selected);
            const bool bReplace = Current.remaining && Current.resource != Selected;
            const uint64 Total = (bReplace ? 0u : Current.remaining) + uint64(Amount) * DorbitFlight::boostUnits(I);
            const TCHAR* Unit = I < DorbitFlight::ShieldBoost ? TEXT("shots") : TEXT("s");
            const float Row = Y + 100 + I * 29.f;
            Label(FString::Printf(TEXT("%u  %s"), I + 1, Groups[I]), X, Row, Percent ? White : Muted, KeyFont);
            Label(Current.remaining ? FString::Printf(TEXT("%s  +%u%%    %u %s"),
                UTF8_TO_TCHAR(DorbitFlight::FoundryResourceNames[Current.resource]),
                DorbitFlight::boostPercent(I, Current.resource), Current.remaining, Unit) : FString(TEXT("No reserve")),
                X + 172, Row, Current.remaining ? White : Muted, LabelFont);
            if (!Percent || Total > DorbitFlight::ProfileLimit)
                Label(Percent ? TEXT("Reserve limit reached") : TEXT("Incompatible"), X + 640, Row, Muted, LabelFont);
            else
                Label(FString::Printf(TEXT("%s    +%u%%    %u %s total"),
                    bReplace ? TEXT("Shift + key to replace") : TEXT("Apply"), Percent, uint32(Total), Unit),
                    X + 640, Row, bReplace ? Amber : bEnough ? Ice : Muted, LabelFont);
        }
        Label(TEXT("Replacement discards the old reserve. Timers run while online, including at the station."),
            X, Y + 224, Amber, LabelFont);
        if (bEnough)
            Label(FString::Printf(TEXT("After applying one boost    /    %u %s left in hold"),
                Fight.hold[Selected] - Amount, UTF8_TO_TCHAR(DorbitFlight::FoundryResourceNames[Selected])),
                X, Y + 253, Ice, LabelFont);
    }
    else if (Pilot->bStation && Pilot->Panel == EServicePanel::Cargo)
    {
        const float X = Left, Y = 166.f;
        const uint32 Selected = Pilot->CargoIndex, Amount = Pilot->CargoAmount;
        const uint32 Held = Fight.hold[Selected], Price = DorbitFlight::SalePrices[Selected];
        const auto Recipe = DorbitFlight::shipRecipe(Selected);
        const DorbitFlight::RefiningPlan Plan(Fight.hold, Selected, Amount);
        FlightPanel(X - 18, Y - 24, 1200, 302);
        Label(TEXT("CARGO    /    Up or Down to select    /    Left or Right for 1, Shift for 10    /    Tab for boosts"),
            X, Y, Ice, KeyFont);
        FString Ingredients;
        for (uint32 I = 0; I < 8; ++I)
        {
            const FString Name = UTF8_TO_TCHAR(DorbitFlight::FoundryResourceNames[I]);
            if (Recipe[I]) Ingredients += FString::Printf(TEXT("    %u %s"), Recipe[I] * Amount, *Name);
            const float Col = X + (I / 4) * 584.f, Row = Y + 34 + (I % 4) * 26.f;
            const FLinearColor Color = I == Selected ? Amber : White;
            Label(FString::Printf(TEXT("%s %s"), I == Selected ? TEXT(">") : TEXT(" "), *Name), Col, Row, Color, LabelFont);
            Label(FString::Printf(TEXT("%u held    %u CR each"), Fight.hold[I], DorbitFlight::SalePrices[I]),
                Col + 132, Row, Color, LabelFont);
            if (Plan.consumed[I] || Plan.intermediates[I])
                Label(FString::Printf(TEXT("Use %u    Make %u"), Plan.consumed[I], Plan.intermediates[I]),
                    Col + 344, Row, Plan.consumed[I] > Fight.hold[I] ? Amber : Ice, LabelFont);
        }
        Label(FString::Printf(TEXT("1  Sell %u    +%u CR"), Amount, Amount * Price), X, Y + 149,
            Amount <= Held ? White : Muted, KeyFont);
        Label(FString::Printf(TEXT("2  Sell all %s    +%u CR"), UTF8_TO_TCHAR(DorbitFlight::FoundryResourceNames[Selected]),
            Held * Price), X + 365, Y + 149, Held ? White : Muted, KeyFont);
        if (!Ingredients.IsEmpty())
            Label(FString::Printf(TEXT("3  Refine %u    /    Requires%s    /    Can make %u"), Amount, *Ingredients,
                DorbitFlight::maximumRefinable(Fight.hold, Selected)), X, Y + 183, Plan.possible ? Ice : Amber, KeyFont);
        else
            Label(TEXT("Select Emberglass, Jadesteel or Sunsteel to refine aboard ship."), X, Y + 183, Muted, LabelFont);
        Label(TEXT("Home  One    /    End  Quantity held    /    Shift+End  Maximum to refine    /    Missing alloys use raw cargo"),
            X, Y + 218, Muted, LabelFont);
    }
    else if (Pilot->bStation && Pilot->Panel == EServicePanel::Shipping)
    {
        const float X = Left, Y = 166.f;
        const auto& Order = Fight.shipment;
        const auto& Lab = Fight.foundry;
        const uint32 Units = uint32(DorbitFlight::cargoUnits(Pilot->Manifest));
        const bool bPower = Lab.power().admitted[DorbitFlight::FoundryBalance::Transport];
        FlightPanel(X - 18, Y - 24, 1200, 302);
        Label(TEXT("SHIPPING    /    Up or Down to select    /    Left or Right for 1, Shift for 10    /    Tab for cargo"),
            X, Y, Ice, KeyFont);
        for (uint32 I = 0; I < 8; ++I)
        {
            const bool bSelected = I == Pilot->ResourceIndex;
            Label(FString::Printf(TEXT("%s %s    Stock %u    Send %u    In transit %u    Hold %u"),
                bSelected ? TEXT(">") : TEXT(" "), UTF8_TO_TCHAR(DorbitFlight::FoundryResourceNames[I]),
                Lab.stock[I], Pilot->Manifest[I], Order.manifest[I], Fight.hold[I]),
                X + (I / 4) * 584.f, Y + 38 + (I % 4) * 28.f, bSelected ? Amber : White, LabelFont);
        }
        Label(FString::Printf(TEXT("Transport %s%s    /    %u units    /    %u s trip    /    To %s in %u s"),
            bPower ? TEXT("online") : TEXT("offline"), Fight.premium ? TEXT(" (Premium)") : TEXT(""),
            Units, Units ? DorbitFlight::Shipment::duration(Units, Fight.premium != 0) : 0u,
            UTF8_TO_TCHAR(DorbitFlight::ShipCatalog[Order.sequence ? Fight.yard.recipient : Fight.yard.active].name),
            Order.sequence ? Order.arrival - Lab.lastUtc : 0u), X, Y + 158, Ice, LabelFont);
        Label(TEXT("Home clears all    /    End fills with selected ore    /    Express and finish each cost 125,000 CR"),
            X, Y + 191, Muted, LabelFont);
        Label(TEXT("1  Send    /    Shift+2  Express    /    Shift+3  Finish current delivery"), X, Y + 224, Ice, KeyFont);
    }
    else if (Pilot->bStation && Pilot->Panel == EServicePanel::Extras && Pilot->bUtilities)
    {
        namespace U = DorbitFlight::Utilities;
        const auto& Fit = Fight.utilities.hulls[Fight.yard.active];
        const float X = Left, Y = 166.f;
        FlightPanel(X - 18, Y - 24, 1160, 382);
        Label(FString::Printf(TEXT("UTILITIES    /    %u of %u slots    /    Up and Down select    /    Left or Right for repairs"),
            U::count(Fit.occupied(Fight.kit.model, Fight.kit.controller)), Fit.capacity(ActiveHull.extras)), X, Y, Ice, KeyFont);
        for (uint32 I = 0; I < U::Catalog.size(); ++I)
        {
            const auto& Spec = U::Catalog[I];
            const uint32 Bit = 1u << I;
            const bool bSelected = I == Pilot->UtilityIndex;
            const float Row = Y + 40 + I * 30;
            const auto Color = bSelected ? Amber : White;
            Label(FString::Printf(TEXT("%s %s"), bSelected ? TEXT(">") : TEXT(" "), UTF8_TO_TCHAR(Spec.name)),
                X, Row, Color, LabelFont);
            Label(FString::Printf(TEXT("%u CR    /    %u owned    %u stored"), Spec.price, Fight.utilities.owned[I],
                StoredGear.extras[3 + I]), X + 220, Row, Color, LabelFont);
            Label(!(Fit.fitted & Bit) ? TEXT("UNFITTED") : I < 2 ? TEXT("FITTED") :
                (Fit.enabled & Bit) ? TEXT("ON") : TEXT("OFF"), X + 650, Row, Color, LabelFont);
            if (Fit.expanded & Bit) Label(TEXT("Junction slot"), X + 795, Row, Ice, LabelFont);
        }
        Label(TEXT("1  Buy (Shift for duplicates)    /    2  Fit    /    3  Store    /    4  Toggle selected controller"),
            X, Y + 174, Ice, LabelFont);
        Label(TEXT("Stowaway doubles cargo space. Junction adds two slots and occupies one."),
            X, Y + 207, White, LabelFont);
        const auto Added = U::count(Fit.expanded);
        const TCHAR* Storage = Added == 0 ? TEXT("New controllers start off. Select a fitted controller and press 4 to enable it.") :
            Added == 1 ? TEXT("Storing Junction also moves the item in its extra slot to storage.") :
            TEXT("Storing Junction also moves both items in its extra slots to storage.");
        Label(Storage, X, Y + 234, White, LabelFont);
        Label(FString::Printf(TEXT("Quartermaster    /    5  Cycle Pulse %s    /    Below 1,000 buy 10,000 for %u CR"),
            Tiers[Fit.pulse], U::refillPrice(Fit.pulse)), X, Y + 261, White, LabelFont);
        Label(TEXT("Regulator spends one strongest ore per empty boost, shields before engines."),
            X, Y + 288, White, LabelFont);
        if (Pilot->UtilityIndex >= 2) DrawController(Pilot->UtilityIndex + 3, X, Y + 319);
    }
    else if (Pilot->bStation && Pilot->Panel == EServicePanel::Extras)
    {
        const auto& RepairKit = Fight.kit;
        const float X = Left, Y = 166.f;
        FlightPanel(X - 18, Y - 24, 1160, 310);
        DrawController(2, X, Y + 244);
        Label(FString::Printf(TEXT("REPAIRS    /    %u slots    /    Shift buys duplicates    /    Left or Right for utilities"),
            Fight.utilities.hulls[Fight.yard.active].capacity(ActiveHull.extras)), X, Y, Ice, KeyFont);
        const TCHAR* Names[] = {TEXT("Mender I"), TEXT("Mender II"), TEXT("Watchdog")};
        for (uint32 I = 0; I < 3; ++I)
        {
            const bool bFitted = I < 2 ? RepairKit.model == I + 1 : RepairKit.controller != 0;
            Label(FString::Printf(TEXT("%u  Buy %s    %u CR    /    %u owned    %u stored    /    %u  Fit    %s"),
                I + 1, Names[I], RepairKit.Price[I], RepairKit.owned[I], StoredGear.extras[I], I + 4, bFitted ? TEXT("FITTED") : TEXT("")),
                X, Y + 40 + I * 30, bFitted ? Ice : White, LabelFont);
        }
        Label(FString::Printf(TEXT("7  Store robot    /    8  Store Watchdog    /    9  Automation   %s"),
            !RepairKit.controller ? TEXT("unfitted") : RepairKit.enabled ? TEXT("on") : TEXT("off")), X, Y + 144, Ice, LabelFont);
        Label(FlightHint(EKeys::R) + TEXT(" in flight beyond 120 m starts or stops repair. Firing and damage interrupt it."), X, Y + 178, White, LabelFont);
        Label(RepairKit.model ? FString::Printf(TEXT("Full repair with current fitting    %.1f s"),
            RepairKit.seconds(Fight.skills.bonus(DorbitFlight::Skill::Repairs))) : TEXT("Fit a Mender to repair. Watchdog needs a robot."),
            X, Y + 210, Muted, LabelFont);
    }
    else if (Pilot->bStation && Pilot->Panel == EServicePanel::Research)
    {
        const auto& Tree = Fight.skills;
        const auto Index = Pilot->SkillIndex;
        const auto& Spec = DorbitFlight::SkillCatalog[Index];
        const uint32 Level = Tree.levels[Index];
        const float X = Left, Y = 166.f;
        FlightPanel(X - 18, Y - 24, 1250, 276);
        Label(FString::Printf(TEXT("RESEARCH    /    %u RP available    /    %u of 30 spent    /    Up or Down to select    /    Tab for extras"),
            Fight.points, Tree.spent()), X, Y, Ice, KeyFont);
        for (uint32 I = 0; I < 11; ++I)
        {
            const auto& Entry = DorbitFlight::SkillCatalog[I];
            const uint32 Row = I < 5 ? I : I < 8 ? I - 5 : I - 8;
            const uint32 Column = I < 5 ? 0 : I < 8 ? 1 : 2;
            const float ColumnX = X + Column * 380.f;
            if (!Row)
                Label(Column == 0 ? TEXT("Defense") : Column == 1 ? TEXT("Economy") : TEXT("Offense"),
                    ColumnX, Y + 30, Ice, LabelFont);
            Label(FString::Printf(TEXT("%s %s    %u/5"), I == Index ? TEXT(">") : TEXT(" "),
                UTF8_TO_TCHAR(Entry.name), uint32(Tree.levels[I])), ColumnX, Y + 53.f + Row * 22.f,
                I == Index ? Amber : White, LabelFont);
        }
        const auto& Stock = Fight.foundry.stock;
        if (Level < 5)
        {
            const auto Cost = DorbitFlight::ResearchCosts[Level];
            Label(FString::Printf(TEXT("1    Next total +%u %s     /     1 RP     Emberglass %u/%u    Jadesteel %u/%u    Sunsteel %u/%u    Violetite %u/%u"),
                Spec.values[Level+1], UTF8_TO_TCHAR(Spec.effect), Stock[3], Cost.alloy, Stock[4], Cost.alloy,
                Stock[6], Cost.sun, Stock[7], Cost.violet), X, Y + 176.f, Ice, LabelFont);
        }
        else Label(FString::Printf(TEXT("Complete    +%u %s"), Spec.values[Level], UTF8_TO_TCHAR(Spec.effect)), X, Y + 176.f, Ice, LabelFont);
        Label(FString::Printf(TEXT("Shift + 2    Reset all skills for %u CR    /    Points refunded, materials spent"), Tree.price()),
            X, Y + 210.f, Muted, LabelFont);
    }
    else if (Pilot->bStation && Pilot->Panel == EServicePanel::Foundry && Pilot->bCollectors)
    {
        using namespace DorbitFlight;
        const auto& Lab = Fight.foundry;
        const auto Rates = Lab.rates();
        const float X = Left, Y = 166.f;
        FlightPanel(X - 18, Y - 24, 1380, 268);
        Label(TEXT("FOUNDRY    /    COLLECTOR ROBOTS    /    Up or Down to select     /     7 to return"), X, Y, Ice, KeyFont);
        Label(TEXT("Collector"), X, Y + 34, Muted, LabelFont);
        Label(TEXT("Active"), X + 230, Y + 34, Muted, LabelFont);
        Label(TEXT("Bonus"), X + 366, Y + 34, Muted, LabelFont);
        Label(TEXT("Per hour"), X + 488, Y + 34, Muted, LabelFont);
        Label(TEXT("Next expiry"), X + 650, Y + 34, Muted, LabelFont);
        Label(TEXT("Credit queued"), X + 864, Y + 34, Muted, LabelFont);
        Label(TEXT("Advanced queued"), X + 1090, Y + 34, Muted, LabelFont);
        for (uint32 I = 0; I < Lab.robots.size(); ++I)
        {
            const auto& Fleet = Lab.robots[I];
            const bool bSelected = I == Pilot->CollectorIndex;
            const auto Color = bSelected ? Amber : White;
            const float Row = Y + 59 + 25 * I;
            Label(FString::Printf(TEXT("%s %s"), bSelected ? TEXT(">") : TEXT(" "),
                UTF8_TO_TCHAR(FoundryResourceNames[I])), X, Row, Color, LabelFont);
            Label(FString::Printf(TEXT("%u / %u"), uint32(Fleet.count), CollectorRobots::Slots), X + 230, Row, Color, LabelFont);
            Label(FString::Printf(TEXT("+%u%%"), Fleet.bonusPercent()), X + 366, Row, Color, LabelFont);
            Label(FString::Printf(TEXT("%.1f"), Rates[FoundryBalance::CinderCollector + I] / 10.), X + 488, Row, Color, LabelFont);
            Label(Fleet.count ? ForecastTime(int(Fleet.expires(0) - Lab.lastUtc)) : FString(TEXT("-")),
                X + 650, Row, Color, LabelFont);
            Label(FString::Printf(TEXT("%u"), Fleet.credit), X + 864, Row, Color, LabelFont);
            Label(FString::Printf(TEXT("%u"), Fleet.advanced), X + 1090, Row, Color, LabelFont);
        }
        Label(TEXT("Active for 48 h, even without power. Queued robots start when a slot opens. Advanced robots go first."),
            X, Y + 141, Muted, LabelFont);
        const uint32 Count = Pilot->RobotCount;
        Label(FString::Printf(TEXT("Order    %u     /     Left or Right to adjust     /     Shift for 100     /     Home for 1     /     End for 12"),
            Count), X, Y + 177, White, LabelFont);
        Label(FString::Printf(TEXT("1    Buy Credit (+1%% each)    %llu CR          2    Buy Advanced (+4%% each)    %llu CR"),
            uint64(Count) * CollectorRobots::CreditPrice, uint64(Count) * CollectorRobots::AdvancedPrice), X, Y + 208, Ice, KeyFont);
    }
    else if (Pilot->bStation && Pilot->Panel == EServicePanel::Foundry && Pilot->bForecast)
    {
        using namespace DorbitFlight;
        using namespace DorbitFlight::FoundryBalance;
        const auto& Lab = Fight.foundry;
        if (FMemory::Memcmp(&Lab, &ForecastSource, sizeof(Lab)))
        {
            ForecastSource = Lab;
            bForecastReady = Forecast.calculate(Lab);
        }
        const float X = Left, Y = 166.f, Detail = X + 762.f;
        FlightPanel(X - 18, Y - 24, 1570, 268);
        Label(TEXT("FOUNDRY    /    NEXT 24 HOURS    /    Up or Down for resource    /    Left or Right for hour    /    6 to return"),
            X, Y, Ice, KeyFont);
        if (!bForecastReady)
            Label(TEXT("No production estimate available"), X, Y + 40, Muted, LabelFont);
        else
        {
            const uint32 Ore = Pilot->ForecastOre, Hour = Pilot->ForecastHour;
            const auto& Selected = Forecast.rows[Ore];
            Label(TEXT("Resource"), X, Y + 34, Muted, KeyFont);
            Label(TEXT("Now"), X + 222, Y + 34, Muted, KeyFont, 1.f);
            Label(TEXT("Made"), X + 332, Y + 34, Muted, KeyFont, 1.f);
            Label(TEXT("Used"), X + 442, Y + 34, Muted, KeyFont, 1.f);
            Label(TEXT("After 24h"), X + 564, Y + 34, Muted, KeyFont, 1.f);
            Label(TEXT("Capacity"), X + 695, Y + 34, Muted, KeyFont, 1.f);
            for (uint32 I = 0; I < Forecast.rows.size(); ++I)
            {
                const auto& Row = Forecast.rows[I];
                const float LineY = Y + 59 + 24.f * I;
                const auto Color = I == Ore ? Amber : White;
                Label(FString::Printf(TEXT("%s %s"), I == Ore ? TEXT(">") : TEXT(" "), UTF8_TO_TCHAR(FoundryResourceNames[I])),
                    X, LineY, Color, LabelFont);
                const auto Number = [&](uint32 Value, float Column)
                {
                    Label(FString::Printf(TEXT("%u"), Value), X + Column, LineY, Color, LabelFont, 1.f);
                };
                Number(Row.hourly[0], 222);
                Number(Row.made, 332);
                Number(Row.used, 442);
                Number(Row.hourly.back(), 564);
                Number(Forecast.finalCapacity[I], 695);
            }

            const float ChartX = Detail + 10, Step = 30.f, FloorY = Y + 123;
            const auto Peak = *std::max_element(Selected.hourly.begin(), Selected.hourly.end());
            const auto PointAt = [&](uint32 HIndex)
            {
                return FVector2D(ChartX + HIndex * Step, FloorY - 62.f * Selected.hourly[HIndex] / FMath::Max(1u, Peak));
            };
            Label(FString::Printf(TEXT("%s    /    +%u h    %u in stock    /    Peak %u"), UTF8_TO_TCHAR(FoundryResourceNames[Ore]),
                Hour, Selected.hourly[Hour], Peak), Detail, Y + 34, Amber, KeyFont);
            Stroke({ChartX, FloorY}, {ChartX + Forecast.Hours * Step, FloorY}, Muted, 1.f);
            for (uint32 I = 0; I <= Forecast.Hours; ++I)
            {
                if (!(I % 6)) Label(FString::Printf(TEXT("%uh"), I), ChartX + I * Step, FloorY + 13, Muted, LabelFont, .5f);
                if (I) Stroke(PointAt(I - 1), PointAt(I), Ice, 2.f);
            }
            const auto Focus = PointAt(Hour);
            Stroke({Focus.X, FloorY - 66}, {Focus.X, FloorY}, Amber, 1.f);
            Kit.Box(Station::table(Focus.X-3,Focus.Y-3,6,6),Amber);
            Label(FString::Printf(TEXT("First full   %s      Below batch   %s      Empty   %s"), *ForecastTime(Selected.full),
                *ForecastTime(Selected.low), *ForecastTime(Selected.empty)), Detail, Y + 162, White, LabelFont);
            TArray<FString> Inputs, Outputs;
            for (uint32 I = 0; I < Forecast.rows.size(); ++I)
            {
                if (const auto Amount = Forecast.Recipes[Ore][I])
                    Inputs.Add(FString::Printf(TEXT("%u %s"), Amount, I == Chalksalt ? TEXT("catalyst") : UTF8_TO_TCHAR(FoundryResourceNames[I])));
                if (Forecast.Recipes[I][Ore]) Outputs.Add(UTF8_TO_TCHAR(FoundryResourceNames[I]));
            }
            FString Recipe = Inputs.IsEmpty() ? (Ore == Chalksalt ? TEXT("Stored only") : TEXT("Direct collection")) :
                FString::Join(Inputs, TEXT(" + "));
            if (!Outputs.IsEmpty()) Recipe += TEXT("    /    Feeds ") + FString::Join(Outputs, TEXT(" and "));
            if (Ore == Chalksalt || Ore == Sunsteel)
                Recipe += FString::Printf(TEXT("    /    Catalyst used   %u virtual, %u stored"), Forecast.virtualUsed, Forecast.rows[Chalksalt].used);
            Label(Recipe, Detail, Y + 191, White, LabelFont);
            const auto Advice = Forecast.advice(Lab, Ore);
            Label(UTF8_TO_TCHAR(Advice.c_str()), Detail, Y + 221, Ice, KeyFont);
        }
    }
    else if (Pilot->bStation && Pilot->Panel == EServicePanel::Foundry)
    {
        const auto& Lab = Fight.foundry;
        const auto Grid = Lab.power();
        const auto Caps = Lab.capacities();
        const auto Index = Pilot->ModuleIndex;
        const auto Cost = Lab.cost(Index);
        const float X = Left, Y = 166.f;
        FlightPanel(X - 18, Y - 24, 1330, 276);
        Label(FString::Printf(TEXT("FOUNDRY    /    Power %u of %u    /    Demand %u    /    Up or Down to select    /    Tab for research"),
            Grid.used, Grid.capacity, Grid.demand), X, Y, Ice, KeyFont);
        for (uint32 I = 0; I < 12; ++I)
        {
            const FString Name(UTF8_TO_TCHAR(DorbitFlight::FoundryModuleNames[I]));
            const FString Mode = Lab.finish[I] ? FString::Printf(TEXT("%u s"), Lab.finish[I] - Lab.lastUtc) :
                !Lab.enabled[I] ? TEXT("Off") : !Grid.admitted[I] ? TEXT("No power") : TEXT("On");
            Label(FString::Printf(TEXT("%s %s    L%u    %s"), I == Index ? TEXT(">") : TEXT(" "),
                *Name, uint32(Lab.level[I]), *Mode), X + (I / 6) * 396.f, Y + 32.f + (I % 6) * 23.f,
                I == Index ? Amber : White, LabelFont);
        }
        for (uint32 I = 0; I < 8; ++I)
        {
            Label(FString::Printf(TEXT("%s    %u / %u"), UTF8_TO_TCHAR(DorbitFlight::FoundryResourceNames[I]),
                Lab.stock[I], Caps[I]), X + 840.f, Y + 32.f + I * 23.f, White, LabelFont);
        }
        if (Lab.finish[Index])
            Label(FString::Printf(TEXT("3    Finish now for %u CR      5    Cancel and forfeit payment"),
                Lab.rushCost(Index)), X, Y + 180.f, Ice, LabelFont);
        else if (Cost.seconds)
            Label(FString::Printf(TEXT("1    Upgrade    %u CR + %u of each raw ore, %u s      2    Instant    %u CR + ore"),
                Cost.credits, Cost.ore, Cost.seconds, Cost.credits * 2), X, Y + 180.f, Ice, LabelFont);
        else Label(TEXT("No further upgrades"), X, Y + 180.f, Muted, LabelFont);
        Label(TEXT("4    Toggle power     /     6    24h forecast     /     7    Collector robots"), X, Y + 212.f, Ice, LabelFont);
    }
    else if (Pilot->bStation && Pilot->Panel == EServicePanel::Armory)
    {
        const float X = Left, Y = 166.f;
        const uint32 Batches = Pilot->Batches;
        FlightPanel(X - 18, Y - 24, 730, 310);
        Label(TEXT("ARMORY    /    Tab for Foundry    /    B to close"), X, Y, Ice, KeyFont);
        const uint32 PulsePrices[] = {10, 50, 100, 0};
        Label(Pilot->Pulse == 3 ? FString(TEXT("T    Pulse IV    /    Reward only")) :
            FString::Printf(TEXT("1    T    Pulse %s    x%u    %u CR"), Tiers[Pilot->Pulse], Batches * 100, PulsePrices[Pilot->Pulse] * Batches),
            X, Y + 36, White, LabelFont);
        Label(FString::Printf(TEXT("2    K    Kite %s    x%u    %u CR    /    %u held"), Tiers[Pilot->Kite], Batches * 100,
            DorbitFlight::RocketCatalog[Pilot->Kite].price * Batches, Fight.rockets[Pilot->Kite]), X, Y + 66, White, LabelFont);
        Label(FString::Printf(TEXT("3    O    Rook %s    x%u    %u CR    /    %u free"), RookName, Batches * 100,
            DorbitFlight::RocketCatalog[Pilot->Rook].price * Batches, Available), X, Y + 96, White, LabelFont);
        Label(FString::Printf(TEXT("4    Rook I launcher    500,000 CR    /    %u owned    %u stored"), Fight.racks[0], StoredGear.racks[0]), X, Y + 126, White, LabelFont);
        Label(FString::Printf(TEXT("5    Rook II launcher    1,500,000 CR    /    %u owned    %u stored"), Fight.racks[1], StoredGear.racks[1]), X, Y + 156, White, LabelFont);
        Label(FString::Printf(TEXT("6  Fit Rook I    7  Fit Rook II    8  Store    /    Fitted    %s"),
            Fight.capacity == 3 ? TEXT("Rook I") : Fight.capacity == 5 ? TEXT("Rook II") : TEXT("None")), X, Y + 186, White, LabelFont);
        Label(TEXT("Arrows change quantity    /    Home resets    /    End selects maximum"), X, Y + 212, Muted, LabelFont);
        if (Fight.racks[0] || Fight.racks[1])
            Label(TEXT("Hold Shift to buy another launcher of a type you own."), X, Y + 236, Amber, LabelFont);
    }
    else if (Pilot->bStation && Pilot->Panel == EServicePanel::Services)
    {
        const float X = Left, Y = 166.f;
        FlightPanel(X - 18, Y - 24, 520, 348);
        Label(TEXT("OUTPOST 01    /    Tab for armory    /    B to close"), X, Y, Ice, KeyFont);
        Label(FString::Printf(TEXT("1    Sell cargo    +%u CR"), Fight.sale), X, Y + 36, White, LabelFont);
        Label(TEXT("2    Buy Tern I laser    10,000 CR"), X, Y + 66, White, LabelFont);
        Label(FString::Printf(TEXT("3    Fit Tern I    %u in storage"), Fight.stored), X, Y + 96, White, LabelFont);
        Label(TEXT("4    Buy 100 Pulse I rounds    10 CR"), X, Y + 126, White, LabelFont);
        Label(DorbitFlight::Hunts::find(Fight, DorbitFlight::Species::Sentinel) ? TEXT("6    Abandon Sentinel hunt") :
            TEXT("5    Hunt 2 Sentinels    +4,500 CR and 2 RP"), X, Y + 156, White, LabelFont);
        Label(FString::Printf(TEXT("7    Shipyard    /    Research points    %u"), Fight.points), X, Y + 186, Ice, LabelFont);
        Label(TEXT("8  Hunts    /    9  Gates    /    0  Engineering"), X, Y + 216, Ice, LabelFont);
        Label(TEXT("Dock or fit within 120 m, at 8 m/s or less, 5 s after a hit."), X, Y + 246, Muted, LabelFont);
        if (Pilot->bCampaign) Label(TEXT("L    Campaign     /     PgUp    Roll Call"), X, Y + 270, Ice, KeyFont);
        if (Pilot->Link) Label(TEXT("F8    Trade with a pilot"), X, Y + 296, Ice, KeyFont);
    }
    if (Pilot->bCampaign && (!Arena || Pilot->bStation))
    {
        namespace Story = DorbitFlight::Campaign;
        const auto State = Fight.campaign.state;
        const auto* Current = State.current();
        const auto Goal = Story::marker(Fight, Drive.Ship);
        const auto Gold = Options.Tint(RoleColor::Goal, Amber);
        const auto Wrap = [&](const FString& Text, float Width) -> const TArray<FString>&
        {
            const FString Key = FString::FromInt(int32(Width)) + TEXT("/") + Text;
            if (const auto* Cached = CampaignLines.Find(Key)) return *Cached;
            if (CampaignLines.Num() >= 24) CampaignLines.Reset();
            TArray<FString> Rows, Paragraphs;
            Text.ParseIntoArrayLines(Paragraphs);
            for (const FString& Paragraph : Paragraphs)
            {
                TArray<FString> Words;
                Paragraph.ParseIntoArrayWS(Words);
                FString Row;
                for (const FString& Word : Words)
                {
                    const FString Candidate = Row.IsEmpty() ? Word : Row + TEXT(" ") + Word;
                    float LineWidth = 0.f, Height = 0.f;
                    Canvas->TextSize(LabelFont, Candidate, LineWidth, Height);
                    if (!Row.IsEmpty() && LineWidth > Width)
                    {
                        Rows.Add(Row);
                        Row = Word;
                    }
                    else Row = Candidate;
                }
                Rows.Add(Row);
            }
            return CampaignLines.Add(Key, MoveTemp(Rows));
        };
        const auto Lines = [&](const FString& Text, float X, float Y, float Width, FLinearColor Color)
        {
            for (const FString& Row : Wrap(Text, Width*.78f))
            {
                Label(Row, X, Y, Color, LabelFont,0.f,false,Width);
                Y += 24.f;
            }
            return Y;
        };
        const auto Objective = Story::objective(State, Fight.campaign.scanning * DorbitFlight::TickSeconds);
        const auto FlightKey = [&](FKey Key)
        {
            const FString Text = Pad.bActive ? KeyText(Key) : Deck.Caption(Key);
            return std::string(TCHAR_TO_UTF8(*Text));
        };
        const auto Guide = Current ? Story::instructions(*Current, int32(Drive.Ship.map),
            {FlightKey(EKeys::W), FlightKey(EKeys::A), FlightKey(EKeys::D), FlightKey(EKeys::SpaceBar),
                FlightKey(EKeys::RightMouseButton), FlightKey(EKeys::LeftShift), FlightKey(EKeys::Tab),
                FlightKey(EKeys::P), FlightKey(EKeys::J), std::string(TCHAR_TO_UTF8(*RelayKey())),
                FlightKey(EKeys::M), Pad.bActive}) : std::string();
        namespace Side = DorbitFlight::RollCall;
        const auto& Jobs = Fight.jobs.state;
        if (Pilot->bStation && Pilot->Panel == EServicePanel::RollCall)
        {
            FlightPanel(Left - 18, 142, 1400, 658);
            Side::DrawBoard(Jobs, Pilot->JobBoard, Left, LabelFont, KeyFont, Label, Lines);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Journal)
        {
            const int32 Entry = FMath::Clamp(Pilot->JournalPage, 0, FMath::Min(int32(State.step), Story::Count - 1));
            const bool bActive = Entry == State.step && Current;
            const auto& Mission = Story::Steps[Entry];
            const auto& Chapter = Story::Chapters[Story::chapter(Entry)];
            const float X = Left, Y = 166.f;
            FlightPanel(X - 18, Y - 24, 778, 658);
            Label(TEXT("CAMPAIGN    /    Up and Down for radio log    /    End for latest    /    L to close"),
                X, Y, Ice, KeyFont);
            Label(FString::Printf(TEXT("%s    /    %s    /    %02d of 64"),
                UTF8_TO_TCHAR(Chapter.label), UTF8_TO_TCHAR(Chapter.title), Entry + 1), X, Y + 40, Muted, LabelFont);
            Label(FString::Printf(TEXT("%s    /    %s"), UTF8_TO_TCHAR(Mission.title),
                UTF8_TO_TCHAR(Mission.contact.name)), X, Y + 72, Gold, KeyFont);
#if !UE_BUILD_SHIPPING
            if (Pilot->CockpitCheck)
            {
                Pilot->CockpitCheck->Journal = Entry;
                Pilot->CockpitCheck->bActivePage = bActive;
            }
#endif
            float Row = Lines(UTF8_TO_TCHAR(Mission.briefing), X, Y + 112, 730, White);
            if (bActive)
            {
                Row = Lines(UTF8_TO_TCHAR(Objective.c_str()), X, Row + 16, 730, Gold);
                Row = Lines(UTF8_TO_TCHAR(Guide.c_str()), X, Row + 8, 730, White);
                if (Goal.plot) Row = Lines(TEXT("Close the journal and press Z in flight to plot this route."),
                    X, Row + 8, 730, Ice);
            }
            else
            {
                const auto Debrief = Story::debrief(Mission, State);
                Row = Lines(UTF8_TO_TCHAR(Debrief.c_str()), X, Row + 16, 730, Ice);
#if !UE_BUILD_SHIPPING
                if (Pilot->CockpitCheck && State.complete() && Entry == Story::Count - 1)
                    Pilot->CockpitCheck->EndingText = UTF8_TO_TCHAR(Debrief.c_str());
#endif
            }
            const auto Reward = Story::rewardText(Mission.reward);
            Lines(UTF8_TO_TCHAR(Reward.c_str()), X, Row + 16, 730, Muted);
            if (bActive && Mission.type == Story::Type::Deliver)
                Label(FString::Printf(TEXT("1    Deliver 5 Cinderite    /    %u in hold"), Fight.hold[0]),
                    X, Y + 410, Gold, KeyFont);
            if (bActive && State.canSkip())
            {
                const auto Remaining = Story::rewardText(Story::remaining(State));
                Label(Pilot->ConfirmChapter == Story::chapter(Entry) ?
                    TEXT("Shift + 2    Confirm skip    /    L to cancel") : TEXT("2    Review chapter skip"),
                    X, Y + 458, Gold, KeyFont);
                Lines(FString::Printf(TEXT("Skip the rest of %s and receive %s, subject to storage limits."),
                    UTF8_TO_TCHAR(Chapter.title), UTF8_TO_TCHAR(Remaining.c_str())), X, Y + 488, 730, Muted);
            }
            if (State.complete() && Entry == Story::Count - 1)
                Label(State.channel == Story::Channel::Private ? TEXT("STORY COMPLETE    /    Private call") :
                    TEXT("STORY COMPLETE    /    Public broadcast"), X, Y + 494, Gold, KeyFont);
            namespace Field = DorbitFlight::Expedition;
            const auto& Log = Fight.expedition;
            const auto Map = Drive.Ship.map;
            const int32 SectorSlot = Field::index(Map);
            const int32 Target = Log.state.route(Map, Log.stages[Map]);
            Label(State.beaconLit() ? TEXT("Your approach beacon is online") : TEXT("Your approach beacon is offline"),
                X, Y + 584, Ice, LabelFont);
            const float Board = X + 828;
            FlightPanel(Board - 18, Y - 24, 584, 658);
            Label(TEXT("RECLAMATION    /    Shared facilities"), Board, Y, Ice, KeyFont);
            for (int32 I = 0; I < Field::Count; ++I)
            {
                const auto Stage = Log.stages[DorbitFlight::SectorRoutes::Sectors[I].id];
                Label(FString::Printf(TEXT("M%d    %s"), I + 1, UTF8_TO_TCHAR(Field::Sites[I].name)),
                    Board, Y + 50 + 34 * I, I == SectorSlot ? Gold : White, LabelFont);
                Label(UTF8_TO_TCHAR(Field::Status[Stage]), Board + 540, Y + 50 + 34 * I,
                    Stage == 2 ? Ice : Stage == 0 ? Muted : Amber, LabelFont, 1.f);
            }
            if (Arena)
                Label(TEXT("Return to a sector to resume surveying."), Board, Y + 250, Muted, LabelFont);
            else
            {
                Label(FString::Printf(TEXT("Local survey    /    Alt+%s select    /    %s plot in flight"),
                    *Deck.Caption(EKeys::N), *FlightHint(EKeys::P)), Board, Y + 250, Ice, KeyFont);
                for (int32 I = 0; I < Field::Hub; ++I)
                {
                    const bool bKnown = (Log.state.archive & Field::State::bit(SectorSlot, I)) != 0;
                    const auto* Title = Log.state.located(SectorSlot, I) ? Field::name(Map, I) : "Unknown signal";
                    Label(UTF8_TO_TCHAR(Title), Board, Y + 290 + 32 * I, bKnown ? Ice : White, LabelFont);
                    Label(bKnown ? TEXT("Archived") : TEXT("Pending"), Board + 540, Y + 290 + 32 * I, Muted, LabelFont, 1.f);
                }
                if (Target >= 0)
                    Label(FString::Printf(TEXT("%s    /    %s"), Target == Field::Beacon ? TEXT("Repair") : TEXT("Next stop"),
                        UTF8_TO_TCHAR(Field::name(Map, Target))), Board, Y + 440, Gold, KeyFont);
                const auto& Memory = Field::Memories[SectorSlot];
                if (Log.state.recovered(SectorSlot))
                {
                    Label(UTF8_TO_TCHAR(Memory.title), Board, Y + 474, Gold, KeyFont);
                    Label(FString::Printf(TEXT("Engineering    -%d%%"), Log.state.discount()),
                        Board + 540, Y + 474, Ice, LabelFont, 1.f);
                    Lines(UTF8_TO_TCHAR(Memory.log), Board, Y + 506, 540, White);
                }
                else if (Log.state.search(SectorSlot))
                {
                    Label(FString::Printf(TEXT("Lost memory    /    Alt+%s select search area    /    %s plot in flight"),
                        *Deck.Caption(EKeys::N), *FlightHint(EKeys::P)), Board, Y + 474, Gold, KeyFont);
                    Lines(UTF8_TO_TCHAR(Memory.hint), Board, Y + 508, 540, White);
                    Label(TEXT("Pass within 20 m of the gold fragments."), Board, Y + 590, Muted, LabelFont);
                }
                else
                {
                    Lines(TEXT("Hold within 42 m for 3 seconds to scan. Two archives reveal a memory search area. Survey four signals for repeat circuits at an online facility."), Board, Y + 482, 540, Muted);
                    Label(FString::Printf(TEXT("In flight    /    %s to jump within 65 m of either online endpoint"), *RelayKey()), Board, Y + 596, Ice, LabelFont);
                }
            }
        }
    }
}
