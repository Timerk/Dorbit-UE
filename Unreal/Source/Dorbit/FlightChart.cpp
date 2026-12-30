#include "FlightChart.h"
#include "OrbitalHUD.h"
#include "InstrumentRules.h"

#include "FlightPilot.h"
#include "StationKit.h"
#include "FlightLink.h"
#include "CampaignGuide.h"
#include "GateNavigation.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "Engine/Font.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

#include "Engine/Texture2D.h"
#include "Expedition.h"

namespace FlightChart
{
using namespace DorbitFlight::Navigation;
namespace Routes = DorbitFlight::SectorRoutes;
namespace Field = DorbitFlight::Expedition;
namespace Rifts = DorbitFlight::GalaxyGates;
const FVector2D Sheet(1920., 1080.);
const FBox2D NetworkPanel({54.,205.}, {1866.,887.});
const FBox2D Plot({467.,205.}, {1866.,887.});
const FBox2D ChartArea({467.,255.}, Plot.Max);
const FBox2D ResetButton({1425.,66.}, {1572.,114.});
const FBox2D Back({1587.,66.}, {1866.,114.});
const FBox2D Tabs[] = {{{54.,148.},{244.,193.}}, {{244.,148.},{468.,193.}}, {{468.,148.},{724.,193.}}};
const FBox2D RangeButtons[] = {{{1.,2.},{32.,33.}},{{37.,2.},{68.,33.}}};
const FBox2D ListenButton({975.,900.},{1334.,989.});
const FBox2D Navigate({1350.,900.},{1866.,989.});
FBox2D PageButton(int32 I) { return {{65.,225.+I*80.},{439.,295.+I*80.}}; }
FBox2D RecordButton(int32 I) { return {{485.,460.+I*66.},{955.,517.+I*66.}}; }

FVector World(DorbitFlight::Vector V) { return {V.x, V.y, V.z}; }
DorbitFlight::Vector Local(FVector V) { return {V.X, V.Y, V.Z}; }
FString Number(int32 Value)
{
    FString Result = FString::FromInt(Value);
    for (int32 I = Result.Len() - 3; I > 0; I -= 3) Result.InsertAt(I, TEXT(','));
    return Result;
}
FString Distance(double Cm) { return Number(FMath::RoundToInt(Cm / 100.)) + TEXT(" m"); }
// The open arena occupies the sixth card. Keep its map ID separate from
// the five permanent destination indices consumed by ChooseGate().
constexpr int32 ArenaCard = Field::Count;
int32 CardIndex(uint32 Map) { return Rifts::find(Map) ? ArenaCard : Field::index(Map); }
const Rifts::Definition* ActiveArena(uint32 Map, const Rifts::View& Run)
{
    return Rifts::find(Rifts::find(Map) ? Map : Run.openMap());
}

using FPath = TArray<int32,TInlineAllocator<6>>;
FPath Path(int32 From, int32 To)
{
    FPath Result{From};
    if (From == To) return Result;
    if (From == ArenaCard) Result.Add(0);
    const int32 Target = To == ArenaCard ? 0 : To;
    while (Result.Last() != Target)
    {
        const auto* Hop = Routes::firstHop(Routes::Sectors[Result.Last()].id,Routes::Sectors[Target].id);
        if (!Hop) return Result;
        Result.Add(Field::index(Hop->destination));
    }
    if (To == ArenaCard) Result.Add(To);
    return Result;
}

int32 Objective(const DorbitFlight::EncounterView& View)
{
    const auto& Jobs = View.jobs.state;
    const auto* Story = View.campaign.state.current();
    const int32 Goal = Jobs.tracked >= 0 ? Jobs.destination() :
        Story ? DorbitFlight::Campaign::destination(*Story) : INDEX_NONE;
    return Goal >= 0 ? Field::index(Goal) : INDEX_NONE;
}
FString SectorName(int32 I) { return FString(UTF8_TO_TCHAR(Routes::Sectors[I].name)).Mid(5); }
FString Tier(int32 I)
{
    if (I == ArenaCard) return TEXT("Gate boss");
    return I ? FString::Printf(TEXT("Tier %d"), I) : FString(TEXT("Home"));
}
double Limit(uint32 Map) { return Rifts::find(Map) ? Rifts::ArenaRadius : DorbitFlight::MapOneRadius; }

// FlightNavigation's perspective, expressed in UE axes (forward, right, up).
struct FProjection
{
    const FFlightChart& Chart;
    double Edge, Radius;
    FVector Right, Down, Depth;
    FProjection(const FFlightChart& C, uint32 Map) : Chart(C), Edge(Limit(Map))
    {
        const double S = FMath::Sin(C.Tilt), T = FMath::Cos(C.Tilt);
        Radius = FMath::Min(Plot.GetSize().X*.4, (Plot.GetSize().Y*.5-16.)*(1.-T/3.4)/FMath::Max(.5,FMath::Abs(S)));
        Right = FVector(-FMath::Sin(C.Yaw), FMath::Cos(C.Yaw), 0.);
        const FVector Aft(-Right.Y, Right.X, 0.);
        Down = Aft*S - FVector::UpVector*T;
        Depth = Aft*T + FVector::UpVector*S;
    }
    FVector2D operator()(FVector Point) const
    {
        const FVector D = (Point-Chart.FrameCentre)/Edge;
        const double Lens = FMath::Max(.25, 1.-(D|Depth)/3.4);
        return Plot.GetCenter()+Chart.Pan+FVector2D(D|Right, D|Down)*(Radius*Chart.FrameZoom*Chart.Zoom/Lens);
    }
};
void ResetView(FFlightChart& Chart)
{
    Chart.Yaw = -.55;
    Chart.Tilt = FMath::Atan2(.55,.7);
    Chart.Zoom = 1.;
    Chart.Pan = FVector2D::ZeroVector;
}
void Fit(FFlightChart& Chart, const DorbitFlight::Ship& Ship)
{
    ResetView(Chart);
    Chart.FrameCentre = World(DorbitFlight::MapOneOrigin);
    Chart.FrameZoom = 1.;
    const FProjection Project(Chart, Ship.map);
    const auto Room = ChartArea.GetSize()-FVector2D(Plot.GetSize().X*.26,86.);
    // Include altitude stems. The perspective shifts on recentering.
    for (int32 Iter = 0; Iter < 8; ++Iter)
    {
        FBox2D Box(ForceInit);
        auto Include = [&](FVector P)
        {
            Box += Project(P);
            P.Z = 0.;
            Box += Project(P);
        };
        Include(World(Ship.position()));
        for (const auto& Pin : Chart.Pins) Include(Pin.Point);
        const auto Miss = Box.GetCenter()-ChartArea.GetCenter();
        Chart.FrameCentre += (Project.Right*Miss.X + Project.Down*Miss.Y)*(Project.Edge/(Project.Radius*Chart.FrameZoom));
        Chart.FrameZoom = FMath::Clamp(Chart.FrameZoom * FMath::Min(Room.X/FMath::Max(1.,Box.GetSize().X),
            Room.Y/FMath::Max(1.,Box.GetSize().Y)), 1., FMath::Max(1., Project.Edge/100000.));
    }
}
int32 Group(Kind Type)
{
    switch (Type)
    {
    case Kind::Place: return 0;
    case Kind::Hostile: return 2;
    case Kind::Pilot: return 3;
    case Kind::Salvage: return 4;
    default: return 1;
    }
}
bool IsSignal(const FChartPin& Pin)
{
    return Pin.Key.kind == Kind::Place && (Pin.Label.StartsWith(TEXT("Signal ")) || Pin.Label == TEXT("Memory search area"));
}
bool IsGate(const FChartPin& Pin)
{
    return Pin.Key.kind == Kind::Place && (Pin.Label.Contains(TEXT("Gate")) || Pin.Label.StartsWith(TEXT("Exit to")));
}
}

int32 AFlightPilot::IntroductionStep() const
{
    return FirstFlight.Stage == FFirstFlight::EStage::Flying && !bStation && !Drive.Ship.docked ?
        int32(Combat.View.campaign.state.step) : int32(DorbitFlight::Campaign::Count);
}

bool AFlightPilot::ShowRadar() const
{
    return !bHideHUD && !bTrial && !bStation && !Drive.Ship.docked && !Drive.Ship.rescue &&
        Deck.ShouldShow(FFlightDeck::Radar, IntroductionStep()) && !Deck.bOpen && !FirstFlight.InConsole() &&
        !Trade.open && !MainMenu.Visible() && !Menu.bOpen && (!Link || Link->Ready());
}

void AFlightPilot::ClearTracking()
{
    if (Waypoint != FFlightChart::Dynamic) return;
    Drive.CancelRoute();
    Waypoint = INDEX_NONE;
    Chart.Selection = {};
}

void AFlightPilot::RefreshChart()
{
    using namespace FlightChart;
    const auto& Ship = Drive.Ship;
    const auto Map = Ship.map;
    const auto& View = Combat.View;
    auto& Pins = Chart.Pins;
    Pins.Reset();
    if (Chart.bNetwork)
    {
        for (uint32 I = 0; I < Routes::Sectors.size(); ++I)
        {
            const auto& Node = Routes::Sectors[I];
            Pins.Add(FChartPin{{Kind::Sector, Map, I}, FVector::ZeroVector, UTF8_TO_TCHAR(Node.name)});
        }
        if (const auto* Arena = ActiveArena(Map, View.gate))
            Pins.Add(FChartPin{{Kind::Sector, Map, ArenaCard, Arena->map}, World(Arena->portal), UTF8_TO_TCHAR(Arena->arena)});
        return;
    }
    if (bCampaign)
    {
        const auto Goal = DorbitFlight::Campaign::marker(View, Ship);
        const auto& State = View.campaign.state;
        const auto* Mission = State.current();
        // Kill and salvage steps already have individual, life-bound pins.
        if (Mission && Goal.name && Goal.plot)
            Pins.Add(FChartPin{{Kind::Story, Map, uint32(State.step)}, World(Goal.position),
                FString(TEXT("Story   /   ")) + UTF8_TO_TCHAR(Goal.name), false,
                Mission->type == DorbitFlight::Campaign::Type::Deliver, Goal.approachRange(500.), Goal.moving});
        const auto& Jobs = View.jobs.state;
        const auto Job = DorbitFlight::RollCall::instruments(View.jobs, Ship);
        if (Job.marker && Jobs.tracked >= 0)
        {
            // Leave room to build speed before crossing a magnetic sling.
            const bool bSling = Jobs.tracked == DorbitFlight::RollCall::Run && !Job.plot;
            Pins.Add(FChartPin{{Kind::Job, Map, uint32(Jobs.tracked), uint32(Jobs.steps[Jobs.tracked])},
                World(Job.position), FString(TEXT("Roll Call   /   ")) + UTF8_TO_TCHAR(Job.marker),
                !Job.plot && !bSling, !Map && Jobs.ready(Jobs.tracked), bSling ? 9500. : 2000.});
        }
    }
    for (const int32 Id : LocalStops())
    {
        FString Label = WaypointName(Id);
        if (Label == TEXT("M2 Gate")) Label = TEXT("Gate to M2");
        if (Label.StartsWith(TEXT("Gate to M"))) Label = Label.Left(10);
        const auto Point = WaypointPosition(Id);
        const int32 I = Field::index(Map);
        if (bCampaign && I >= 0)
            for (int32 Slot = 0; Slot < Field::Hub; ++Slot)
                if (!(View.expedition.state.archive & Field::State::bit(I,Slot)) && Point.Equals(World(Field::location(Map,Slot))))
                    Label = FString::Printf(TEXT("Signal %02d"), Slot+1);
        Pins.Add(FChartPin{{Kind::Place, Map, uint32(Id)}, Point, Label});
    }
    contacts(Ship, View, Link ? &Link->Snapshot() : nullptr,
        Escort && Escort->enabled && Escort->flying() ? &Escort->ship : nullptr,
        [&](Key Id, DorbitFlight::Vector Point)
        {
            FString Name;
            if (Id.kind == Kind::Pilot)
                Name = Link ? FString::Printf(TEXT("Pilot %u"), Id.id) : FString(TEXT("Wingman"));
            else
            {
                const auto& Unit = View.contacts[Id.id - 1];
                const auto* Model = DorbitFlight::ContactCatalog[uint32(Unit.species)].model;
                const auto Parts = View.drops.parts[Id.id - 1];
                Name = Id.kind == Kind::Salvage ?
                    (Parts ? FString::Printf(TEXT("%s parts"), UTF8_TO_TCHAR(Rifts::DropView::names(Parts))) :
                        FString::Printf(TEXT("Cargo   /   %u"), Unit.loot)) :
                    FString::Printf(TEXT("%s   %02u%s"), UTF8_TO_TCHAR(Model), Id.id,
                        Unit.target == Ship.id ? TEXT("   /   THREAT") : TEXT(""));
            }
            Pins.Add(FChartPin{Id, World(Point), Name, false, false, Id.kind == Kind::Salvage ? 500. : ShipRange});
        });
    if (Chart.bOpen) Pins.StableSort([](const FChartPin& A, const FChartPin& B) { return Group(A.Key.kind) < Group(B.Key.kind); });
    if (Waypoint != FFlightChart::Dynamic) return;
    const int32 At = Chart.Index(Chart.Selection.Key);
    if (At == INDEX_NONE)
    {
        ClearTracking();
        return;
    }
    Chart.Selection = Pins[At];
    if (Drive.Destination == FFlightChart::Dynamic) Drive.Target = Local(Chart.Selection.Point);
}

// Called on an explicit approach request only, with no marker selected.
// A tracked job takes precedence over the campaign, as on the network chart.
void AFlightPilot::SuggestWaypoint()
{
    bSuggestedWaypoint = true;
    using namespace FlightChart;
    const auto Map = Drive.Ship.map;
    if (bCampaign && !Rifts::find(Map))
    {
        const int32 Target = Objective(Combat.View);
        if (Target != INDEX_NONE && Routes::Sectors[Target].id != Map)
        {
            DestinationIndex = Target;
            ChooseGate();
            return;
        }
        RefreshChart();
        const bool bTracked = Combat.View.jobs.state.tracked >= 0;
        const auto* Mission = Combat.View.campaign.state.current();
        const auto Wanted = objectiveKind(bTracked, Mission);
        const FChartPin* Nearest = nullptr;
        for (const auto& Pin : Chart.Pins)
        {
            if (Pin.Key.kind != Wanted) continue;
            if (Wanted == Kind::Hostile)
            {
                const auto& Unit = Combat.View.contacts[Pin.Key.id - 1];
                if (std::string_view(Mission->kind) != DorbitFlight::ContactCatalog[uint32(Unit.species)].model) continue;
            }
            if (!Nearest || FVector::DistSquared(Pin.Point, Drive.Position()) <
                FVector::DistSquared(Nearest->Point, Drive.Position())) Nearest = &Pin;
        }
        // Implicit guidance must not acquire a combat lock or stop fire.
        if (Nearest)
        {
            Chart.Selection = *Nearest;
            Waypoint = FFlightChart::Dynamic;
            return;
        }
        // A missing patrol or a manual search (bells, rescue pulses) is
        // not an instruction to leave the sector.
        if (Wanted != Kind::Story) return;
    }
    if (Map)
    {
        DestinationIndex = 0;
        ChooseGate();
    }
    else Waypoint = 0;
}

void AFlightPilot::SelectPin(const FChartPin& Pin)
{
    using namespace FlightChart;
    // The pilot may click an older chart frame as a patrol withdraws.
    if (Pin.Key.kind == Kind::Hostile && (Pin.Key.map != Drive.Ship.map ||
        !Combat.CanLock(Drive.Ship.map, Pin.Key.id) ||
        Combat.View.contacts[Pin.Key.id - 1].life != Pin.Key.life)) return;
    const bool bPortal = Pin.Key.kind == Kind::Sector && Pin.Key.id == ArenaCard;
    if (bPortal && (!Combat.View.gate.lives || Pin.Key.life != Combat.View.gate.openMap())) return;
    Drive.CancelRoute();
    DestinationIndex = INDEX_NONE;
    bSuggestedWaypoint = false;
    Drive.MarkedGate = bPortal && Drive.Ship.map ? Pin.Key.life : 0;
    Combat.bAuto = false;
    Combat.Selected = 0;
    if (bPortal && !Drive.Ship.map)
    {
        for (const int32 Id : LocalStops())
            if (WaypointPosition(Id).Equals(Pin.Point))
            {
                Waypoint = Id;
                break;
            }
    }
    else if (Pin.Key.kind == Kind::Sector)
    {
        DestinationIndex = bPortal ? 0 : int32(Pin.Key.id);
        ChooseGate();
    }
    else if (Pin.Key.kind == Kind::Place) Waypoint = int32(Pin.Key.id);
    else
    {
        Waypoint = FFlightChart::Dynamic;
        Chart.Selection = Pin;
        if (Pin.Key.kind == Kind::Hostile) Combat.Focus = Combat.Selected = Pin.Key.id;
    }
}

bool AFlightPilot::PollChart(APlayerController& PC)
{
    using namespace FlightChart;
    if (Chart.bRelease)
    {
        Chart.bRelease = FlightControlsHeld(PC);
        return true;
    }
    if (FirstFlight.InConsole() || Deck.bOpen || bStation || bTrial || bHideHUD || Drive.Ship.docked || Drive.Ship.rescue ||
        !Sector.IsValid() || (Link && !Link->Ready())) return false;

    using G = DorbitFlight::Gamepad;
    const auto& Pad = Menu.Pad;
    const auto Tap = [&](const FKey& Button)
    {
        return PC.WasInputKeyJustPressed(Button) || (Chart.bOpen && Pad.Navigate(Button));
    };
    int32 Width, Height;
    PC.GetViewportSize(Width, Height);
    const double Unit = FMath::Min(Width / 1920., Height / 1080.) * (Chart.bOpen ? 1.f : Deck.HudFactor() * Deck.Factor(FFlightDeck::Radar));
    FVector2D Pixel;
    const bool bMouse = !Pad.bActive && Unit > 0. && PC.GetMousePosition(Pixel.X, Pixel.Y);
    const FVector2D Mouse = bMouse ? Pixel / Unit : FVector2D(-1., -1.);
    const bool bLeft = Tap(EKeys::LeftMouseButton);
    const bool bAlt = PC.IsInputKeyDown(EKeys::LeftAlt) || PC.IsInputKeyDown(EKeys::RightAlt);
    const bool bMap = Pad.Hit(G::Map) || Tap(EKeys::F4) || (!bAlt && Tap(EKeys::M));
    const bool bJournal = (Pad.Hit(G::Discoveries) || (!bAlt && Tap(Chart.bOpen ? EKeys::N : Deck.Key(EKeys::N)))) && bCampaign;
    if (!Chart.bOpen)
    {
        const bool bRadar = ShowRadar();
        if (bRadar)
        {
            const int32 Step = int32(Tap(EKeys::Equals) || Tap(EKeys::Add)) -
                int32(Tap(EKeys::Hyphen) || Tap(EKeys::Subtract));
            Chart.RangeIndex = FMath::Clamp(Chart.RangeIndex + Step, 0, int32(UE_ARRAY_COUNT(Chart.Ranges)) - 1);
        }
        if (!bMap && !bJournal)
        {
            if (!bRadar || !bLeft || !bMouse || bSteering || Deck.bPicker) return false;
            const auto Radar = Chart.Radar(Deck, Width/Unit, Height/Unit);
            if (!Radar.IsInside(Mouse)) return false;
            const auto Shown = FlightSlots();
            const double BarScale = FMath::Min(Width / 1920., Height / 1080.) * Deck.BarFactor(Shown.Num());
            if (!Deck.Hidden[FFlightDeck::Bar] && Deck.BarHit(Shown, Pixel / BarScale,
                Width / BarScale, Height / BarScale)) return false;
            for (int32 I = 0; I < 2; ++I)
                if (RangeButtons[I].IsInside(Mouse-Radar.Min))
                {
                    Chart.RangeIndex = FMath::Clamp(Chart.RangeIndex + (I ? 1 : -1), 0, int32(UE_ARRAY_COUNT(Chart.Ranges))-1);
                    return true;
                }
        }
        Chart.bOpen = Chart.bRevealed = true;
        Chart.bJournal = bJournal;
        Chart.Ledger = FMath::Max(0, Field::index(Drive.Ship.map));
        Chart.Record = Field::Hub;
        Chart.Focus = Waypoint == FFlightChart::Dynamic ? Chart.Selection.Key : Key{Kind::Place, Drive.Ship.map, uint32(Waypoint)};
        RefreshChart();
        if (Chart.Index(Chart.Focus) < 0 && !Chart.Pins.IsEmpty()) Chart.Focus = Chart.Pins[0].Key;
        Fit(Chart, Drive.Ship);
        return true;
    }
    const auto Close = [&]()
    {
        Chart.Close();
        Chart.bRelease = FlightControlsHeld(PC);
    };
    const FVector2D CursorPos = bMouse ? Mouse - (FVector2D(Width, Height)/Unit - Sheet)*.5 : Mouse;
    // While the chart has focus, flight bindings may overlap Tab, N or Space.
    const bool bHide = Tap(EKeys::H);
    if (Tap(EKeys::Escape) || bMap || (bJournal && Chart.bJournal) || bHide ||
        (bLeft && Back.IsInside(CursorPos)))
    {
        if (bHide) bHideHUD = true;
        Close();
        return true;
    }
    int32 Page = bJournal ? 2 : Tap(EKeys::Tab) ? (Chart.bNetwork || Chart.bJournal ? 0 : 1) : INDEX_NONE;
    if (Pad.Tap(G::LB) || Pad.Tap(G::RB))
    {
        const int32 Count = bCampaign ? 3 : 2;
        Page = ((Chart.bJournal ? 2 : Chart.bNetwork ? 1 : 0) + Count + (Pad.Tap(G::LB) ? -1 : 1)) % Count;
    }
    if (bLeft)
        for (int32 I = 0; I < (bCampaign ? 3 : 2); ++I)
            if (Tabs[I].IsInside(CursorPos)) Page = I;
    if (Page >= 0)
    {
        Chart.bNetwork = Page == 1;
        Chart.bJournal = Page == 2;
        Chart.bPressed = Chart.bRotating = false;
        Chart.Hits.Reset();
        Chart.Stems.Reset();
        RefreshChart();
        Chart.Focus = Chart.bNetwork ? Key{} : Chart.Pins.IsEmpty() ? Key{} : Chart.Pins[0].Key;
        Chart.Hover = CursorPos;
        return true;
    }
    const int32 Wheel = int32(Tap(EKeys::MouseScrollUp)) - int32(Tap(EKeys::MouseScrollDown));
    const int32 Horizontal = int32(Tap(EKeys::Right)) - int32(Tap(EKeys::Left));
    const int32 Vertical = int32(Tap(EKeys::Down)) - int32(Tap(EKeys::Up));
    if (Chart.bJournal)
    {
        int32 PageIndex = (Chart.Ledger + Field::Count + Horizontal)%Field::Count;
        if (bLeft)
            for (int32 I = 0; I < Field::Count; ++I)
                if (PageButton(I).IsInside(CursorPos)) PageIndex = I;
        if (PageIndex != Chart.Ledger) Chart.Record = Field::Hub;
        Chart.Ledger = PageIndex;
        const auto& Log = Combat.View.expedition;
        const auto& State = Log.state;
        TArray<int32, TInlineAllocator<6>> Slots;
        for (int32 I = 0; I < Field::Hub; ++I)
            if (State.located(PageIndex,I)) Slots.Add(I);
        Slots.Add(Field::Hub);
        if (State.search(PageIndex) || State.recovered(PageIndex)) Slots.Add(Field::Search);
        const int32 N = Slots.Num();
        Chart.Record = Slots[(Slots.Find(Chart.Record)+N+Vertical-Wheel)%N];
        if (bLeft)
            for (int32 Slot : Slots)
                if (RecordButton(Slot == Field::Search ? 5 : Slot).IsInside(CursorPos)) Chart.Record = Slot;
        const int32 Recording = State.recording(PageIndex, Chart.Record);
        if (Recording >= 0 && (Tap(EKeys::Home) || Pad.Tap(G::X) || (bLeft && ListenButton.IsInside(CursorPos))))
        {
            Radio.Record(Combat.View, Routes::Sectors[PageIndex].id, Recording);
            return true;
        }
        if ((Tap(EKeys::Enter) || (bLeft && Navigate.IsInside(CursorPos))) && !Rifts::find(Drive.Ship.map) &&
            !(Chart.Record == Field::Search && State.recovered(PageIndex)))
        {
            const uint32 Map = Routes::Sectors[PageIndex].id;
            if (Map != Drive.Ship.map)
                SelectPin(FChartPin{{Kind::Sector,Drive.Ship.map,uint32(PageIndex)}, FVector::ZeroVector, SectorName(PageIndex)});
            else
            {
                const int32 Task = State.route(Map,Log.stages[Map]);
                const auto Point = World(Field::location(Map, Chart.Record == Field::Hub && Task >= 0 ? Task : Chart.Record));
                const auto* Target = Chart.Pins.FindByPredicate([&](const FChartPin& Pin)
                    { return Pin.Key.kind == Kind::Place && Pin.Point.Equals(Point); });
                if (!Target) return true;
                SelectPin(*Target);
            }
            Close();
        }
        return true;
    }
    if (Pad.bActive && !Chart.bNetwork)
    {
        const double Dt = GetWorld()->GetDeltaSeconds();
        Chart.Yaw += Pad.Look.X * 2. * Dt;
        Chart.Tilt = FMath::Clamp(Chart.Tilt - Pad.Look.Y * 2. * Dt, -1.4, 1.4);
        const int32 Zoom = int32(Pad.Down(G::RT)) - int32(Pad.Down(G::LT));
        if (Zoom) Chart.Zoom = FMath::Clamp(Chart.Zoom * FMath::Exp(Zoom * Dt * 1.5), .6 / Chart.FrameZoom, 3.);
    }
    if (!Chart.bNetwork && (Pad.Tap(G::R3) || Tap(EKeys::Home) || (bLeft && ResetButton.IsInside(CursorPos)))) ResetView(Chart);
    const bool bPlot = Plot.IsInside(CursorPos) && !Chart.bNetwork;
    if (bPlot && Wheel)
    {
        const double Previous = Chart.Zoom;
        Chart.Zoom = FMath::Clamp(Previous * (Wheel > 0 ? 1.2 : 1./1.2), .6/Chart.FrameZoom, 3.);
        const auto Pivot = CursorPos - Plot.GetCenter();
        Chart.Pan = Pivot - (Pivot - Chart.Pan) * (Chart.Zoom / Previous);
    }
    if (bMouse && !Chart.bPressed && CursorPos != Chart.Hover)
    {
        Chart.Hover = CursorPos;
        const auto Pointed = Chart.Hit(CursorPos);
        if (Chart.bNetwork || Chart.Index(Pointed) >= 0) Chart.Focus = Pointed;
    }
    const int32 Delta = Vertical + (Chart.bNetwork ? Horizontal : 0) - (bPlot ? 0 : Wheel);
    if (Delta && !Chart.Pins.IsEmpty())
    {
        const int32 N = Chart.Pins.Num();
        const int32 Start = Chart.Index(Chart.Focus) >= 0 ? Chart.Index(Chart.Focus) : CardIndex(Drive.Ship.map);
        Chart.Focus = Chart.Pins[(Start + 2*N + Delta) % N].Key;
    }
    Key Pick = (Tap(EKeys::Enter) || (Chart.bNetwork && Tap(EKeys::SpaceBar))) ? Chart.Focus : Key{};
    if ((bLeft || (bPlot && Tap(EKeys::RightMouseButton))) && bMouse)
    {
        Chart.bPressed = true;
        Chart.bRotating = false;
        Chart.Anchor = CursorPos;
        Chart.Pressed = bLeft ? Chart.Hit(CursorPos) : Key{};
    }
    if (Chart.bPressed)
    {
        const auto Motion = CursorPos - Chart.Anchor;
        if (bMouse && !Chart.bNetwork && Plot.IsInside(Chart.Anchor) && (Chart.bRotating || Motion.Size() >= 6.))
        {
            Chart.bRotating = true;
            Chart.Yaw += Motion.X * .008;
            Chart.Tilt = FMath::Clamp(Chart.Tilt + Motion.Y * .008, -1.4, 1.4);
            Chart.Anchor = CursorPos;
        }
        if (!PC.IsInputKeyDown(EKeys::LeftMouseButton) && !PC.IsInputKeyDown(EKeys::RightMouseButton))
        {
            if (!Chart.bRotating && bMouse && Chart.Hit(CursorPos) == Chart.Pressed) Pick = Chart.Pressed;
            Chart.bPressed = false;
        }
    }
    const int32 At = Chart.Index(Pick);
    if (At >= 0 && (!Chart.bNetwork || At != CardIndex(Drive.Ship.map)))
    {
        SelectPin(Chart.Pins[At]);
        Close();
    }
    return true;
}

namespace FlightChart
{
FLinearColor Shade(uint32 Rgb)
{
    return FLinearColor::FromSRGBColor(FColor(Rgb>>16, (Rgb>>8)&255, Rgb&255));
}
const auto Ink = Shade(0x091015), Panel = Shade(0x0c1217), Grid = Shade(0x34434b);
const auto White = Shade(0xe0e5ec), Silver = Shade(0x93a5b5), Amber = Shade(0xff880b);
const auto Coral = Shade(0xff8074), Mint = Shade(0x68e6c1), Ice = Shade(0x62e3ee);
const FLinearColor Gold = Shade(0xffcd63);
const FLinearColor GateTints[] = {Shade(0xc86bff),Shade(0xff8a3d),Shade(0x4fe3d2)};
const TCHAR* GateCodes[] = {TEXT("VG"),TEXT("KG"),TEXT("SG")};
FVector2D DirectionAt(double T) { return {FMath::Cos(T),FMath::Sin(T)}; }
bool Heavy(DorbitFlight::Species Type)
{
    using S = DorbitFlight::Species;
    return Type == S::Heavy || Type == S::Raider || Type == S::Warden || Type == S::Overlord || Type == S::Custodian ||
        Type == S::Mothership || Type == S::Siegebreaker || Type == S::Ascendant;
}
}

void AFlightHUD::DrawChart(AFlightPilot& Pilot, float Scale)
{
    using namespace FlightChart;
    auto& Chart = Pilot.Chart;
    const auto& Ship = Pilot.Drive.Ship;
    const auto Origin = Pilot.Drive.Position();
    const int32 Current = CardIndex(Ship.map);
    const auto& Run = Pilot.Combat.View.gate;
    const auto* Arena = ActiveArena(Ship.map,Run);
    const int32 GateIndex = Arena ? int32(Arena->map - Rifts::Vashar) : 0;
    const auto Code = [&](int32 I) -> FString
    {
        if (I == ArenaCard) return GateCodes[GateIndex];
        return FString::Printf(TEXT("M%d"),I+1);
    };
    const FLinearColor Tints[] = {Shade(0x73bcf2), Mint, Shade(0xf6b453), Shade(0xd98aea), Shade(0xb9f588), GateTints[GateIndex]};
    const FVector2D Screen(Canvas->SizeX / Scale, Canvas->SizeY / Scale);
    const auto Offset = Chart.bOpen ? (Screen - Sheet) * .5 : FVector2D::ZeroVector;
    const auto Pixel = [&](FVector2D At) { return (At+Offset)*Scale; };
    const auto Fill = [&](FVector2D At, FVector2D Size, FLinearColor Tint)
    {
        At = Pixel(At);
        DrawRect(Tint, At.X, At.Y, Size.X*Scale, Size.Y*Scale);
    };
    const auto Line = [&](FVector2D A, FVector2D B, FLinearColor Tint, float Weight = 1.f)
    {
        A = Pixel(A);
        B = Pixel(B);
        DrawLine(A.X,A.Y,B.X,B.Y,Tint,FMath::Max(1.f,Weight*Scale));
    };
    const auto Border = [&](FBox2D Rect, FLinearColor Tint, float Weight = 1.f)
    {
        const auto A = Rect.Min, B = Rect.Max;
        Line(A,{A.X,B.Y},Tint,Weight);
        Line(A,{B.X,A.Y},Tint,Weight);
        Line(B,{A.X,B.Y},Tint,Weight);
        Line(B,{B.X,A.Y},Tint,Weight);
    };
    const FCanvasTileItem Solid({}, FVector2D(1.), White);
    const auto Triangle = [&](FVector2D A, FVector2D B, FVector2D C, FLinearColor Tint)
    {
        FCanvasTriangleItem Item(Pixel(A),Pixel(B),Pixel(C),Solid.Texture);
        Item.BlendMode = SE_BLEND_Translucent;
        Item.SetColor(Tint);
        Canvas->DrawItem(Item);
    };
    const auto Circle = [&](FVector2D At, double R, FLinearColor Tint, double Width = 0.,
        double From = 0., double To = 2.*UE_DOUBLE_PI)
    {
        const int32 N = FMath::Max(8,FMath::CeilToInt((To-From)*(R < 24. ? 3. : 14.)));
        auto Last = At+DirectionAt(From)*R;
        for (int32 I=1; I<=N; ++I)
        {
            const auto Next = At+DirectionAt(From+(To-From)*I/N)*R;
            if (Width) Line(Last,Next,Tint,Width);
            else Triangle(At,Last,Next,Tint);
            Last = Next;
        }
    };
    const FStationKit ChartType{*this,*Canvas,InstrumentMask,LabelFont,KeyFont,ConsoleArt,Pilot.Console,Scale,Pilot.Menu.bReducedMotion};
    const auto Text = [&](const FString& Label, FVector2D At, FLinearColor Tint, double Width, double Size = 18.,
        double Align = 0., bool bBold = false)
    {
        if (Chart.bOpen)
            return ChartType.Text(Label,At.X+Offset.X,At.Y+Offset.Y,Tint,Size,Align,bBold && Size>=23. ? 1.5 : 0.,Width,bBold);
        UFont* Face = bBold ? (Size >= 23. ? SpeedFont.Get() : Size >= 19. ? GaugeFont.Get() : KeyFont.Get()) :
            (Size >= 19. ? MenuFont.Get() : LabelFont.Get());
        float W, H;
        Canvas->TextSize(Face, Label, W, H);
        const double Factor = FMath::Min(Size / (Face->LegacyFontSize*4./3.), Width / FMath::Max(1.f,W));
        At = Pixel(At-FVector2D(W*Align,H*.5)*Factor);
        FCanvasTextItem Item(At.RoundToVector(), FText::FromString(Label), Face, Tint);
        Item.Scale = FVector2D(Scale,Scale)*Factor;
        Canvas->DrawItem(Item);
        return W*Factor;
    };
    const auto Brackets = [&](FVector2D At, double R)
    {
        for (double X : {-R,R})
            for (double Y : {-R,R})
            {
                Line(At+FVector2D(X,Y), At+FVector2D(.5*X,Y), Amber, 2.5);
                Line(At+FVector2D(X,Y), At+FVector2D(X,.5*Y), Amber, 2.5);
            }
    };
    const auto Arrow = [&](FVector2D C, FVector2D V, FLinearColor Tint)
    {
        const FVector2D Side(-V.Y*.68,V.X*.68);
        for (double Sign : {-1.,1.}) Triangle(C+V,C-V*.74+Side*Sign,C-V*.4,Tint);
    };
    using RoleColor = FFlightMenu::ERole;
    const auto EnemyColor = Pilot.Menu.Tint(RoleColor::Hostile, Coral);
    const auto FriendColor = Pilot.Menu.Tint(RoleColor::Pilot, Ice);
    const auto Diamond = [&](FVector2D C, double R, bool bHeavy)
    {
        const FVector2D X(R,0.), Y(0.,R);
        for (double S : {-1.,1.})
        {
            Triangle(C+X*S,C-Y,C+Y,EnemyColor);
            if (bHeavy)
                for (double T : {-1.,1.}) Line(C+X*(S*1.45), C+Y*(T*1.45),EnemyColor,1.8f);
        }
    };
    const auto HasParts = [&Pilot](const FChartPin& Pin)
    {
        return Pin.Key.kind == Kind::Salvage && Pilot.Combat.View.drops.parts[Pin.Key.id - 1];
    };
    const auto TintFor = [&](const FChartPin& Pin)
    {
        switch (Pin.Key.kind)
        {
        case Kind::Hostile: return EnemyColor;
        case Kind::Salvage: return HasParts(Pin) ? Amber : Tints[3];
        case Kind::Place: return Pilot.Menu.Tint(RoleColor::Station, !Pin.Key.id || IsGate(Pin) ? Mint : Ice);
        case Kind::Pilot: return FriendColor;
        default: return Pilot.Menu.Tint(RoleColor::Goal, Amber);
        }
    };
    const auto Mark = [&](FVector2D At, const FChartPin& Pin, double R)
    {
        const auto Tint = TintFor(Pin);
        if (HasParts(Pin)) R += 2.;
        Circle(At,R+2.,Ink);
        if (Pin.Key.kind == Kind::Hostile)
            Diamond(At,R,Heavy(Pilot.Combat.View.contacts[Pin.Key.id-1].species));
        else if (IsGate(Pin))
        {
            Circle(At,R,Tint,2.4);
            if (R >= 14. && Pin.Label.StartsWith(TEXT("Gate to M"))) Text(Pin.Label.Right(2),At,White,25.,14.,.5,true);
        }
        else if (Pin.Key.kind == Kind::Pilot) Circle(At,R,Tint);
        else if (Pilot.Menu.bSymbols && (Pin.Key.kind == Kind::Story || Pin.Key.kind == Kind::Job))
        {
            for (double DX : {-R, R}) for (double DY : {-R, R})
                Line(At+FVector2D(DX,0.),At+FVector2D(0.,DY),Tint,2.f);
        }
        else if (Pin.Key.kind == Kind::Place && Pin.Key.id)
        {
            for (int32 I=0; I<6; ++I) Line(At+DirectionAt((I+.5)*UE_DOUBLE_PI/3.)*R,At+DirectionAt((I+1.5)*UE_DOUBLE_PI/3.)*R,Tint,2.);
            if (IsSignal(Pin)) Circle(At,R*.44,Tint);
        }
        else
        {
            Fill(At-FVector2D(.8*R),FVector2D(1.6*R),Tint);
            if (R > 10.) Border({At-FVector2D(R+1.),At+FVector2D(R+1.)},Tint,2.);
        }
    };
    const auto Selected = [&](const FChartPin& Pin)
    {
        return Pilot.Waypoint == FFlightChart::Dynamic ? Chart.Selection.Key == Pin.Key :
            Pin.Key.kind == Kind::Place && (int32(Pin.Key.id) == Pilot.Waypoint ||
                (Pilot.DestinationIndex >= 0 && Pilot.HasWaypoint() && Pin.Point.Equals(Pilot.WaypointPosition())));
    };
    const auto Button = [&](FBox2D Box, const FString& Caption, double Size = 16.)
    {
        Fill(Box.Min,Box.GetSize(),Shade(0x111a21).CopyWithNewOpacity(.88f));
        Border(Box,Shade(0x475967));
        Text(Caption,Box.GetCenter(),White,Box.GetSize().X-10.,Size,.5,true);
    };
    if (!Chart.bOpen)
    {
        constexpr double Unit = 1.2;
        const auto Corner = Chart.Radar(Pilot.Deck,Screen.X,Screen.Y).Min/Unit;
        Scale *= float(Unit);
        const FOrbitalHUD Art{*this,*Canvas,Scale,InstrumentMask,LabelFont,KeyFont,Pilot.Menu.bSolidText};
        const auto C = Corner+FVector2D(192.,107.5);
        const auto Rail = Corner+FVector2D(1.,2.);
        const int32 Metres = Chart.Ranges[Chart.RangeIndex];
        Art.Shade(Rail,{84.,210.},.78f);
        const auto Key = [&](FBox2D Box, const FString& Name)
        {
            Art.Plate(Box.Min,Box.GetSize(),6.,Art.Shadow,Art.Line);
            Art.Type(Name,Box.GetCenter(),Art.Ink,15.,.5,0.,Box.GetSize().X-6.,false);
        };
        for (int32 I=0; I<2; ++I)
            Key({Corner+RangeButtons[I].Min/Unit,Corner+RangeButtons[I].Max/Unit},I ? TEXT("+") : TEXT("-"));
        Art.Type(Code(Current)+TEXT("  RADAR"),Rail+FVector2D(2.,40.),Art.Muted,13.,0.,0.,82.,false);
        Art.Type(Distance(Metres*100.),Rail+FVector2D(2.,59.),Art.Ink,17.);
        Art.Stroke(Rail+FVector2D(2.,70.),Rail+FVector2D(82.,70.),Art.Line);
        const FString MapKey = Pilot.Menu.Pad.bActive ? Pilot.Menu.Pad.Label(DorbitFlight::Gamepad::Map) : TEXT("M");
        Key({Rail+FVector2D(0.,178.),Rail+FVector2D(84.,212.)},TEXT("Map [")+MapKey+TEXT("]"));
        Art.Mask(0,C,FVector2D(99.),Art.Shadow.CopyWithNewOpacity(.89f));
        Art.Arc(C,96.,0.,2*UE_DOUBLE_PI,Art.Muted,1.3);
        Art.Arc(C,100.,0.,2*UE_DOUBLE_PI,Art.Line);
        Circle(C,92.,Art.Amber.CopyWithNewOpacity(.075f),0.,-2.38,-.76);
        for (int32 I=0; I<4; ++I)
        {
            const double T = (I+.5)*UE_DOUBLE_PI*.5;
            Art.Arc(C,100.,T-.16,.32,Art.Amber,3.);
        }
        for (int32 I=0; I<24; ++I)
        {
            const auto V = DirectionAt(I*UE_DOUBLE_PI/12.);
            Art.Stroke(C+V*(I%6 ? 88. : 84.), C+V*91., Art.Line);
        }
        const auto GridTint = Art.Line.CopyWithNewOpacity(.58f);
        for (double R : {30.,61.}) Art.Arc(C,R,0.,2*UE_DOUBLE_PI,GridTint);
        Art.Stroke(C-FVector2D(90.,0.),C+FVector2D(90.,0.),GridTint);
        Art.Stroke(C-FVector2D(0.,90.),C+FVector2D(0.,90.),GridTint);
        for (double X : {-7.,7.}) Art.Stroke(C+FVector2D(X,-100.),C+FVector2D(0.,-106.),Art.Ink,2.);
        Triangle(C+FVector2D(-5.,103.),C+FVector2D(5.,103.),C+FVector2D(0.,96.),Art.Amber);
        const double Sweep = Pilot.Menu.bReducedMotion ? -1.4 : GetWorld()->GetTimeSeconds()*1.7;
        Circle(C,92.,Ice.CopyWithNewOpacity(.04f),0.,Sweep-.62,Sweep);
        Art.Stroke(C,C+DirectionAt(Sweep)*92.,Shade(0x39767c));
        int32 Counts[2]{};
        // Preserve the leader and the original ship-relative projection.
        // Lock, waypoint, then other contacts. Draw the lock brackets last.
        using FSpot = DorbitFlight::Instruments::Point;
        TArray<FSpot,TInlineAllocator<32>> Occupied;
        TArray<FVector2D,TInlineAllocator<2>> Locks;
        const double Span = Metres*100.;
        for (int32 Priority = 0; Priority < 3; ++Priority)
        {
            for (const auto& Pin : Chart.Pins)
            {
                const bool bLock = Pin.Key.kind == Kind::Hostile && Pin.Key.id == Pilot.Combat.Selected;
                if ((bLock ? 0 : Selected(Pin) ? 1 : 2) != Priority) continue;
                const bool bActive = Priority < 2;
                const auto V = bearing(Local(Pin.Point-Origin),Ship.yaw,Ship.pitch);
                const FVector2D Flat(V.x,V.y);
                const auto Direction = Flat.GetSafeNormal();
                if (V.squared() > Span*Span)
                {
                    if (bActive) Arrow(C+Direction*81.,Direction*9.,TintFor(Pin));
                    continue;
                }
                if (Pin.Key.kind == Kind::Hostile) ++Counts[0];
                if (Pin.Key.kind == Kind::Pilot) ++Counts[1];
                const auto Foot = Direction*(84.*FMath::Loge(1.+63.*Flat.Size()/Span)/FMath::Loge(64.));
                const auto Point = Foot-FVector2D(0.,FMath::Clamp(V.z/Span*84.,-28.,28.));
                const auto Anchor = Point.GetSafeNormal()*FMath::Min(Point.Size(),84.);
                const auto Spot = DorbitFlight::Instruments::separate({Anchor.X,Anchor.Y}, bActive,
                    Occupied.GetData(), Occupied.Num());
                Occupied.Add(Spot);
                const auto At = C + FVector2D(Spot.x,Spot.y);
                Line(C+Foot,At,TintFor(Pin)*.45f);
                if (FMath::Abs(V.z) > Span*.06)
                {
                    const double Side = V.z > 0. ? -1. : 1.;
                    for (double X : {-3.5,3.5})
                        Art.Stroke(At+FVector2D(X,Side*7.),At+FVector2D(0.,Side*10.),TintFor(Pin),1.35);
                }
                const auto Axis = (At-C).GetSafeNormal();
                const double Echo = FVector2D::DotProduct(Axis,DirectionAt(Sweep));
                if (!Pilot.Menu.bReducedMotion && Echo > .91)
                    Art.Mask(2,At,FVector2D(18.),TintFor(Pin).CopyWithNewOpacity((Echo-.91)*5.));
                if (bActive) Art.Mask(2,At,FVector2D(19.),Art.Amber.CopyWithNewOpacity(.45f));
                Mark(At,Pin,4.5);
                if (bActive) Locks.Add(At);
            }
        }
        for (const auto& At : Locks)
            for (double X : {-9.,9.}) for (double Y : {-9.,9.})
            {
                Art.Stroke(At+FVector2D(X,Y),At+FVector2D(X*.45,Y),Art.Amber,1.6);
                Art.Stroke(At+FVector2D(X,Y),At+FVector2D(X,Y*.45),Art.Amber,1.6);
            }
        Arrow(C,{0.,-11.},White);
        const auto Hazard = boundary(Ship, Pilot.Combat.View.exposure);
        if (Hazard.outside())
        {
            const auto Inward = bearing(Hazard.safe - Ship.position(), Ship.yaw, Ship.pitch);
            const FVector2D Flat(Inward.x, Inward.y);
            // A vertical bearing has no meaningful horizontal direction.
            if (Flat.SizeSquared() > Inward.squared() * .0001)
            {
                const auto Inbound = Flat.GetSafeNormal();
                Arrow(C+Inbound*81., Inbound*11., EnemyColor);
                Arrow(C+Inbound*81., Inbound*6., White);
            }
        }
        for (int32 I=0; I<2; ++I)
        {
            const auto At = Rail+FVector2D(8.,95.+I*43.);
            const auto Tint = I ? Art.Muted : EnemyColor;
            if (I) Art.Mask(0,At,FVector2D(3.5),Tint); else Diamond(At,4.,false);
            Art.Type(I ? TEXT("ALLIES") : TEXT("HOSTILES"),At+FVector2D(12.,0.),Tint,13.,0.,0.,64.,false);
            Art.Type(Number(Counts[I]),At+FVector2D(12.,21.),Tint,18.);
        }
        return;
    }

    Chart.Hits.Reset();
    Chart.Stems.Reset();
    const auto Plate = [&](int32 I, FBox2D Rect)
    {
        if (I < 0) return;
        auto& Held = Chart.Plates[I == ArenaCard ? ArenaCard + GateIndex : I];
        if (!Held.IsValid())
        {
            const auto Asset = Code(I);
            Held.Reset(LoadObject<UTexture2D>(nullptr,*FString::Printf(TEXT("/Game/Trial/Chart%s.Chart%s"),*Asset,*Asset)));
        }
        if (!Held.IsValid()) return;
        // The importer resizes plates to powers of two for mip generation.
        // Crop in the original 1600 x 900 artwork's coordinate system.
        const FVector2D Size(1600.,900.);
        const auto Area = Rect.GetSize();
        const auto UV = Area/Size/FMath::Max(Area.X/Size.X,Area.Y/Size.Y);
        const auto At = Pixel(Rect.Min);
        DrawTexture(Held.Get(),At.X,At.Y,Area.X*Scale,Area.Y*Scale,
            (1.-UV.X)*(I==4 ? .82 : .5),(1.-UV.Y)*.5,UV.X,UV.Y);
    };
    const auto Figure = [&](FString Label, FString Value, double Right, double Width, FLinearColor Tint = White)
    {
        Text(Label,{Right,928.},Silver,Width,14.,1.,true);
        Text(Value,{Right,953.},Tint,Width,23.,1.);
    };
    const auto Description = [&](double Left, FString Category, FString Title, FString Info, FLinearColor Tint, double Right)
    {
        Fill({Left,913.},{63.,63.},Tint.CopyWithNewOpacity(.1f));
        Border({{Left,913.},{Left+63.,976.}},Tint*.4f);
        Text(Category,{Left+83.,927.},Amber,630.,15.,0.,true);
        const auto W = Text(Title,{Left+83.,953.},White,355.,28.,0.,true);
        Text(Info,{Left+118.+W,956.},Silver,Right-Left-118.-W,18.);
    };
    const auto Hint = [&](double Left, double Width, FString KeyName, FString ActionName)
    {
        Button({{Left,998.},{Left+Width,1025.}},KeyName,14.);
        Text(ActionName,{Left+Width+10.,1012.},Silver,230.,16.);
    };
    const auto CardName = [&](int32 I)
    {
        return I == ArenaCard ? FString(UTF8_TO_TCHAR(Arena->arena)) : SectorName(I);
    };
    const FString Location = CardName(Current);
    const int32 Goal = Chart.bNetwork && Pilot.bCampaign ? Objective(Pilot.Combat.View) : INDEX_NONE;
    const int32 Page = Chart.bJournal ? 2 : Chart.bNetwork ? 1 : 0;
    const TCHAR* Titles[] = {TEXT("LOCAL SECTOR"),TEXT("CONNECTED MAPS"),TEXT("DISCOVERY JOURNAL")};
    Fill(-Offset,Screen,FLinearColor(0,0,0,.8f));
    Fill({28.,28.},{1864.,1024.},Panel);
    Border({{28.,28.},{1892.,1052.}},Grid,1.5);
    Text(Page ? Code(Current)+TEXT("   /   ")+Location.ToUpper() : TEXT("LOCAL SECTOR    /    ")+Code(Current),
        {54.,65.},Amber,960.,16.,0.,true);
    Text(Page ? FString(Titles[Page]) : Location.ToUpper(),{54.,96.},White,1030.,41.,0.,true);
    const double GaugeX = Page ? 1558. : 1396.;
    const auto& Log = Pilot.Combat.View.expedition;
    const auto& State = Log.state;
    const double Remaining = Limit(Ship.map)-FVector::Distance(Origin,World(DorbitFlight::MapOneOrigin));
    if (Goal >= 0)
    {
        const int32 Jumps = Path(Current,Goal).Num()-1;
        Text(TEXT("OBJECTIVE IN ")+Code(Goal),{GaugeX,73.},Silver,350.,15.,1.,true);
        Text(Jumps ? FString::Printf(TEXT("%d JUMP%s"),Jumps,Jumps == 1 ? TEXT("") : TEXT("S")) : FString(TEXT("HERE")),
            {GaugeX,98.},Gold,320.,26.,1.);
    }
    else
    {
        Text(Chart.bJournal ? TEXT("RECORDS") : Chart.bNetwork ? TEXT("YOU ARE IN") :
            Remaining >= 0 ? TEXT("TO THE FLIGHT LIMIT") : TEXT("OUTSIDE THE FLIGHT LIMIT"),{GaugeX,73.},Silver,350.,15.,1.,true);
        Text(Chart.bJournal ? FString::Printf(TEXT("%d / 20"),int32(FMath::CountBits(State.archive))) :
            Chart.bNetwork ? Code(Current) : Distance(FMath::Abs(Remaining)),{GaugeX,98.},Remaining < 0 && !Page ? Coral : White,320.,26.,1.);
    }
    const bool bPad = Pilot.Menu.Pad.bActive;
    if (!Page) Button(ResetButton,bPad ? TEXT("R3    RESET VIEW") : TEXT("RESET VIEW"));
    Button(Back,bPad ? TEXT("B    BACK TO FLIGHT") : TEXT("BACK TO FLIGHT      M    ESC"));
    if (bPad) Hint(770.,88.,TEXT("LB / RB"),TEXT("Change view"));
    else
    {
        Hint(730.,50.,TEXT("TAB"),Page ? TEXT("Local") : TEXT("Maps"));
        if (Pilot.bCampaign) Hint(880.,35.,TEXT("N"),Chart.bJournal ? TEXT("Close") : TEXT("Journal"));
        Hint(1040.,35.,TEXT("H"),Pilot.Deck.Key(EKeys::H) == EKeys::H ? FString(TEXT("Hide HUD")) :
            FString::Printf(TEXT("Hide HUD / %s restores"), *Pilot.Deck.Caption(EKeys::H)));
    }
    Line({54.,133.},{1866.,133.},Grid);
    Fill({54.,132.},{86.,4.},Amber);
    Line({54.,192.},{724.,192.},Grid);
    for (int32 I=0; I<(Pilot.bCampaign ? 3 : 2); ++I)
    {
        if (Page == I)
        {
            Fill(Tabs[I].Min,Tabs[I].GetSize(),Shade(0x261f16));
            Fill({Tabs[I].Min.X,190.},{Tabs[I].GetSize().X,3.},Amber);
        }
        Text(Titles[I],Tabs[I].GetCenter(), Page == I ? Amber : Silver, Tabs[I].GetSize().X-20.,18.,.5,true);
    }
    Fill(NetworkPanel.Min,NetworkPanel.GetSize(),Ink);
    Border(NetworkPanel,Grid);
    Border({{Page ? 54. : 467.,899.},{1866.,989.}},Grid);
    if (Chart.bJournal)
    {
        const int32 Index = Chart.Ledger;
        const auto Map = Routes::Sectors[Index].id;
        const auto& Site = Field::Sites[Index];
        const auto& Memory = Field::Memories[Index];
        const bool bRecovered = State.recovered(Index);
        const int32 Stage = Log.stages[Map];
        for (int32 I=0; I<Field::Count; ++I)
        {
            const auto Box = PageButton(I);
            if (I == Index) Fill(Box.Min,Box.GetSize(),Shade(0x302316));
            Text(Code(I)+TEXT("   /   ")+SectorName(I),Box.Min+FVector2D(15.,23.),I == Index ? Amber : White,330.,21.,0.,true);
            for (int32 J=0; J<Field::Hub; ++J)
                Fill(Box.Min+FVector2D(15.+84.*J,53.),{78.,4.},(State.archive & Field::State::bit(I,J)) ? Mint : Grid);
        }
        Plate(Index,{{467.,206.},{1865.,437.}});
        Fill({467.,206.},{1398.,231.},Ink.CopyWithNewOpacity(.62f));
        Text(Code(Index)+TEXT("   /   ")+SectorName(Index).ToUpper(),{507.,335.},Tints[Index],1000.,19.,0.,true);
        Text(UTF8_TO_TCHAR(Site.name),{507.,380.},White,1060.,41.,0.,true);
        for (int32 I=0; I<6; ++I)
        {
            if (I == 5 && !bRecovered && !State.search(Index)) continue;
            const auto Box = RecordButton(I);
            const bool bKnown = I < 4 && (State.archive & Field::State::bit(Index,I));
            const bool bLocated = I >= 4 || State.located(Index,I);
            const bool bLit = Chart.Record == (I == 5 ? Field::Search : I);
            const FString Title = I == 5 ? (bRecovered ? UTF8_TO_TCHAR(Memory.title) : TEXT("Trace a lost memory")) :
                I == 4 ? UTF8_TO_TCHAR(Site.name) : bKnown ? UTF8_TO_TCHAR(Site.signals[I].name) :
                bLocated ? TEXT("Unidentified signal") : TEXT("Unlocated");
            if (bLit) Fill(Box.Min,Box.GetSize(),Shade(0x302316));
            Text(I < 4 ? FString::Printf(TEXT("%02d     %s"),I+1,*Title) : Title,Box.Min+FVector2D(19.,28.),
                bLit ? Amber : bKnown ? Mint : bLocated ? White : Silver,430.,19.);
            Line({Box.Min.X,Box.Max.Y},Box.Max,Grid);
        }
        const bool bMemory = Chart.Record == Field::Search;
        const bool bHub = Chart.Record == Field::Hub;
        const int32 Recording = State.recording(Index, Chart.Record);
        const auto* Entry = !bMemory && Recording >= 0 ? &Site.signals[Recording] : nullptr;
        const FString Tag = Entry ? FString::Printf(TEXT("FIELD LOG    /    %s"), UTF8_TO_TCHAR(Entry->contact)).ToUpper() :
            FString(bHub ? TEXT("RECLAMATION") : bMemory ? TEXT("RETURN ADDRESS") : TEXT("UNRESOLVED"));
        Text(Tag,{1010.,508.},Amber,720.,17.,0.,true);
        Text(bHub ? UTF8_TO_TCHAR(Field::Status[Stage]) : bMemory ? (bRecovered ? UTF8_TO_TCHAR(Memory.title) : TEXT("Trace a lost memory")) :
            Entry ? UTF8_TO_TCHAR(Entry->name) : TEXT("Unidentified signal"),{1010.,553.},White,760.,31.,0.,true);
        FString Summary;
        if (bMemory) Summary = UTF8_TO_TCHAR(bRecovered ? Memory.log : Memory.hint);
        else if (bHub) Summary = Stage == 3 ? TEXT("Stay within 42 m of the beacon at 15 m/s or less for three seconds to recalibrate it.") :
            TEXT("Survey all four signals to open field assignments once the facility is online.");
        else if (Entry) Summary = UTF8_TO_TCHAR(Entry->report);
        else
        {
            Summary = TEXT("Stay within 42 m for three seconds. ");
            Summary += Chart.Record == 2 ? TEXT("Hold fire and slow to 3 m/s or less.") :
                Chart.Record == 0 ? TEXT("Slow to 15 m/s or less.") :
                TEXT("Face the source within 20 degrees and slow to 15 m/s or less.");
            Summary += Log.stages[0] == 2 ? TEXT(" Receiver range 1,050 m.") : TEXT(" Receiver range 680 m.");
        }
        if (Recording >= 0)
        {
            Text(bMemory ? FString(TEXT("MEMORY RECOVERED")) :
                FString::Printf(TEXT("ARCHIVED    /    M%d    /    RECORD %02d"), Index + 1, Recording + 1),
                {1010.,827.},Mint,730.,17.,0.,true);
            if (Pilot.Menu.bMuted || !Pilot.Radio.Level)
                Text(Pilot.Menu.bMuted ? TEXT("Audio muted    /    Settings") : TEXT("Radio off    /    Campaign journal"),
                    ListenButton.GetCenter(),Silver,345.,16.,.5,true);
            else
                Button(ListenButton, FString::Printf(TEXT("%s    %s"), bPad ? TEXT("X") : TEXT("HOME"),
                    Pilot.Radio.IsReplayingRecord(Map, Recording) ? TEXT("STOP") : TEXT("LISTEN")));
        }
        int32 First = 0;
        for (double Y = 612.; First < Summary.Len(); Y += 32.)
        {
            int32 End = FMath::Min(First+68,Summary.Len());
            if (End < Summary.Len())
                while (End > First && Summary[End] != TEXT(' ')) --End;
            if (End == First) End = First+68;
            Text(Summary.Mid(First,End-First),{1010.,Y},Silver,785.,19.);
            First = End+1;
        }
        Text(FString::Printf(TEXT("Engineering discount    %d%%"),State.discount()),{81.,944.},Mint,560.,20.);
        Button(Navigate,Current == ArenaCard ? FString(TEXT("Return from the gate arena first")) :
            bMemory && bRecovered ? FString(TEXT("Memory recovered")) :
            Current != Index ? TEXT("Plot course to ")+Code(Index) : FString(TEXT("Set waypoint")));
        Hint(54.,88.,bPad ? TEXT("D-PAD") : TEXT("ARROWS"),TEXT("Choose a sector or record"));
        Hint(405.,68.,bPad ? TEXT("A") : TEXT("ENTER"),TEXT("Plot"));
        return;
    }
    if (Chart.bNetwork)
    {
        for (double X=78.; X<1865.; X+=48.) Line({X,206.},{X,886.},Shade(0x11181d));
        for (double Y=229.; Y<886.; Y+=48.) Line({55.,Y},{1865.,Y},Shade(0x11181d));
        FBox2D Cards[] = {{{76.,343.},{447.,749.}},{{541.,343.},{913.,749.}},{{1007.,219.},{1379.,510.}},
            {{1007.,582.},{1379.,873.}},{{1472.,343.},{1844.,749.}},{{76.,582.},{447.,873.}}};
        static_assert(UE_ARRAY_COUNT(Cards) == Routes::Sectors.size()+1);
        const int32 CardCount = Chart.Pins.Num();
        if (Arena) Cards[0] = FBox2D({76.,219.},{447.,510.});
        const int32 Focus = Chart.Index(Chart.Focus);
        const int32 Preview = Focus >= 0 ? Focus : Goal >= 0 ? Goal : Current;
        const auto Route = Path(Current,Preview);
        struct FPort { FVector2D At; int32 To; };
        TArray<FPort,TInlineAllocator<12>> Ports;
        for (int32 I=0; I<Field::Count; ++I)
            for (int32 J=I+1; J<CardCount; ++J)
            {
                if (J == ArenaCard ? I != 0 : !Routes::link(Routes::Sectors[I].id,Routes::Sectors[J].id)) continue;
                const int32 A = Route.Find(I), B = Route.Find(J);
                const bool bActive = A >= 0 && B >= 0 && FMath::Abs(A-B) == 1;
                const auto Tint = bActive ? Amber : Shade(0x5d7d8e);
                const auto L = Cards[I], R = Cards[J];
                FVector2D P(L.Max.X,L.GetCenter().Y), Q(R.Min.X,R.GetCenter().Y);
                const double Rail = .5*(P.X+Q.X);
                if (L.Min.X == R.Min.X)
                {
                    P = {L.GetCenter().X,L.Max.Y};
                    Q = {R.GetCenter().X,R.Min.Y};
                }
                else if (P.Y != Q.Y)
                {
                    if (L.GetSize().Y > R.GetSize().Y) P.Y += FMath::Sign(Q.Y-P.Y)*22.;
                    else Q.Y -= FMath::Sign(Q.Y-P.Y)*22.;
                }
                Ports.Add({P,J});
                Ports.Add({Q,I});
                const float Weight = bActive ? 5.f : 3.f;
                if (P.X != Q.X && P.Y != Q.Y)
                {
                    const double Bend = FMath::Sign(Q.Y-P.Y)*19.;
                    Line(P,{Rail-19.,P.Y},Tint,Weight);
                    Line({Rail-19.,P.Y},{Rail,P.Y+Bend},Tint,Weight);
                    Line(Q,{Rail+19.,Q.Y},Tint,Weight);
                    Line({Rail+19.,Q.Y},{Rail,Q.Y-Bend},Tint,Weight);
                    P = {Rail,P.Y+Bend};
                    Q = {Rail,Q.Y-Bend};
                }
                Line(P,Q,Tint,Weight);
                if (bActive) Arrow((P+Q)*.5,(Q-P).GetSafeNormal()*(B>A ? 13. : -13.),Amber);
            }
        FString Enemies;
        for (int32 I=0; I<CardCount; ++I)
        {
            const auto Card = Cards[I];
            const auto Corner = Card.Min;
            const double X = Corner.X+17., Y = Card.Max.Y;
            const bool bHere = Current == I;
            const auto Tint = I == Focus ? Amber : bHere ? White : Tints[I]*.42f;
            if (bHere || I == Focus) Border(Card.ExpandBy(4.),Tint*.22f,5.);
            Plate(I,Card);
            for (int32 J=0; J<80; ++J)
            {
                const double Step = Card.GetSize().Y/100.;
                Fill({Corner.X,Y-(J+1)*Step},{Card.GetSize().X,Step},Ink.CopyWithNewOpacity(.95f*(1.f-J/80.f)));
            }
            Border(Card,Tint,bHere || I == Focus ? 2.f : 1.f);
            Fill({Corner.X,Y-5.},{bHere ? Card.GetSize().X : 87.,5.},Tints[I]);
            Text(Code(I),{X,Corner.Y+32.},Tints[I],110.,34.,0.,true);
            double BadgeTop = Corner.Y+12.;
            const auto Badge = [&](const TCHAR* Caption, FLinearColor Color, double Width)
            {
                const FVector2D At(Card.Max.X-Width-11.,BadgeTop);
                const FVector2D Size(Width,31.);
                Fill(At,Size,Ink.CopyWithNewOpacity(.91f));
                Border({At,At+Size},Color);
                if (Color == White) Arrow(At+FVector2D(16.,15.),{0.,-8.},White);
                else if (Color == Gold) Fill(At+FVector2D(11.,10.),{10.,10.},Gold);
                else Circle(At+FVector2D(16.,15.),6.,Amber,2.);
                Text(Caption,At+FVector2D(33.,15.),Color,Size.X-39.,14.,0.,true);
                BadgeTop += 38.;
            };
            if (bHere) Badge(TEXT("YOU ARE HERE"),White,157.);
            if (I == Goal) Badge(TEXT("OBJECTIVE"),Gold,129.);
            if (Route.Num()>1 && Route[1] == I) Badge(TEXT("NEXT GATE"),Amber,129.);
            Text(Tier(I).ToUpper(),{X,Y-88.},I ? Coral : Silver,300.,16.,0.,true);
            Text(CardName(I),{X,Y-60.},White,320.,28.,0.,true);
            const uint32 Map = I == ArenaCard ? Arena->map : Routes::Sectors[I].id;
            const int32 Slots = I == ArenaCard ? Arena->size() : DorbitFlight::ContactCount;
            double Next = X+8.;
            for (int32 J=0; J<Slots; ++J)
            {
                const auto Entry = DorbitFlight::rosterSlot(Map,J);
                int32 Count = 0;
                for (int32 K=0; K<Slots; ++K)
                    if (Entry.species == DorbitFlight::rosterSlot(Map,K).species)
                    {
                        if (K<J) { Count = 0; break; }
                        ++Count;
                    }
                if (!Count) continue;
                const FString Model = UTF8_TO_TCHAR(Entry.stats().model);
                Diamond({Next,Y-28.},7.,Heavy(Entry.species));
                Next += 34.+Text(Model,{Next+16.,Y-28.},White,82.,17.);
                if (I == Preview)
                {
                    if (!Enemies.IsEmpty()) Enemies += TEXT(", ");
                    Enemies += Model;
                    if (Count > 1) Enemies += FString::Printf(TEXT(" ×%d"),Count);
                }
            }
            Chart.Hits.Add({Card,Chart.Pins[I].Key});
        }
        for (const auto& Port : Ports)
        {
            Circle(Port.At,16.,Ink);
            Circle(Port.At,10.,Tints[Port.To],3.);
        }
        Circle({109.,944.},11.,Tints[Preview],3.);
        const TCHAR* Status = Preview == Current ? TEXT("YOU ARE HERE") : Preview == Goal ? TEXT("OBJECTIVE") :
            Preview == ArenaCard ? TEXT("GALAXY GATE") : TEXT("SECTOR");
        const TCHAR* Services = Preview == ArenaCard ? TEXT(". The only way out leads back to Outpost 01.") :
            Preview ? TEXT(". No station.") : TEXT(". Repairs, fitting and quest deliveries.");
        Description(78.,FString(Status)+TEXT("   /   ")+Code(Preview),CardName(Preview),Enemies+Services,Tints[Preview],1360.);
        Figure(Preview == ArenaCard ? TEXT("ROSTER") : TEXT("HOSTILES"),
            Number(Preview == ArenaCard ? Arena->size() : DorbitFlight::ContactCount),1528.,108.);
        if (Preview) Figure(TEXT("THREAT"),Tier(Preview),1650.,112.,Coral);
        if (Route.Num()>1)
        {
            Figure(TEXT("NEXT GATE"),Code(Route[1]),1765.,96.,Amber);
            Figure(TEXT("JUMPS"),Number(Route.Num()-1),1842.,70.);
        }
        Hint(54.,56.,bPad ? TEXT("A") : TEXT("CLICK"),TEXT("Plot the next gate"));
        Hint(282.,78.,bPad ? TEXT("D-PAD") : TEXT("ARROWS"),TEXT("Choose a sector"));
        Hint(516.,58.,bPad ? TEXT("A") : TEXT("ENTER"),TEXT("Plot"));
        const bool bSealed = Current == ArenaCard && Run.phase == Rifts::Phase::Fighting;
        Text(bSealed ? TEXT("Exit sealed until the wave ends") : TEXT("Fly within 50 m of a gate to jump"),
            {1865.,1012.},bSealed ? Amber : Silver,470.,16.,1.);
        return;
    }

    Plate(Current,Plot);
    Fill(Plot.Min,Plot.GetSize(),Ink.CopyWithNewOpacity(.97f));
    Fill({54.,205.},{398.,784.},Shade(0x0d151a));
    Border({{54.,205.},{452.,989.}},Grid);
    const int32 Count = Chart.Pins.Num();
    const int32 Focus = Chart.Index(Chart.Focus);
    const bool bInArena = Current == ArenaCard;
    const int32 Rows = bInArena ? 6 : Chart.Rows;
    const int32 Start = FMath::Max(0,Focus)/Rows*Rows;
    const int32 End = FMath::Min(Count,Start+Rows);
    const TCHAR* Groups[] = {TEXT("PLACES"),TEXT("OBJECTIVE"),TEXT("HOSTILES"),TEXT("PILOTS"),TEXT("SALVAGE")};
    int32 Totals[UE_ARRAY_COUNT(Groups)]{};
    for (int32 I=Start; I<End; ++I) ++Totals[Group(Chart.Pins[I].Key.kind)];
    int32 Headings = 0;
    for (int32 N : Totals) Headings += N > 0;
    const double RowHeight = FMath::Min(54.,((bInArena ? 317. : 743.)-Headings*36.)/FMath::Max(End-Start,1));
    double Top = 213.;
    for (int32 I=Start; I<End; ++I)
    {
        const auto& Pin = Chart.Pins[I];
        const int32 G = Group(Pin.Key.kind);
        if (I == Start || Group(Chart.Pins[I-1].Key.kind) != G)
        {
            Text(Groups[G],{69.,Top+18.},Silver,120.,15.,0.,true);
            Line({185.,Top+18.},{409.,Top+18.},Grid);
            Text(Number(Totals[G]),{438.,Top+18.},Silver,26.,15.,1.,true);
            Top += 36.;
        }
        const double Y = Top+RowHeight*.5;
        if (I == Focus || Selected(Pin))
        {
            Fill({68.,Top},{370.,RowHeight},Shade(0x2a2116));
            Fill({68.,Top},{5.,RowHeight},Amber);
        }
        Mark({96.,Y},Pin,9.);
        Text(Pin.Label,{119.,Y},White,209.,18.);
        Text(Distance(FVector::Distance(Origin,Pin.Point)),{425.,Y},I == Focus ? Amber : Silver,92.,17.,1.,true);
        Chart.Hits.Add({{{68.,Top},{438.,Top+RowHeight}},Pin.Key});
        Top += RowHeight;
        Line({68.,Top},{438.,Top},Grid);
    }
    if (Count > Rows)
        Text(FString::Printf(TEXT("Scroll    /    %d - %d of %d"),Start+1,End,Count),{70.,bInArena ? 545. : 969.},Silver,350.,15.);
    if (bInArena)
    {
        const auto& Models = Rifts::Enemies[GateIndex];
        const auto Stat = [&](double Y, const TCHAR* Label, const FString& Value, FLinearColor Color)
        {
            Text(Label,{69.,Y},Silver,101.,16.);
            Text(Value,{436.,Y},Color,251.,17.,1.,true);
        };
        Text(TEXT("GATE RUN"),{69.,573.},Silver,115.,15.,0.,true);
        Line({176.,573.},{438.,573.},Grid);
        Stat(599.,TEXT("Boss"),UTF8_TO_TCHAR(Models[2].model),Coral);
        Stat(624.,TEXT("Lives"),Number(Run.lives),White);
        Stat(649.,TEXT("Reward"),Number(Arena->reward.credits)+TEXT(" CR"),Amber);
        Text(TEXT("WAVES"),{69.,679.},Silver,98.,15.,0.,true);
        Line({150.,679.},{371.,679.},Grid);
        Text(FString::Printf(TEXT("%u / %u"),Run.wave,Arena->waves),{438.,679.},White,62.,16.,1.,true);
        const double Pitch = 251./Arena->waves;
        const uint32 Cleared = Run.phase == Rifts::Phase::Fighting ? Run.wave-1 : Run.wave;
        for (uint32 Wave=1; Wave<=Arena->waves; ++Wave)
        {
            const auto Composition = Arena->counts(Wave,1);
            const uint32 Units[] = {Composition.runners,Composition.guards,Composition.boss};
            const bool bActive = Run.phase == Rifts::Phase::Fighting && Wave == Run.wave;
            const double Y = 696.+(Wave-.5)*Pitch;
            if (bActive)
            {
                Fill({68.,Y-Pitch*.5},{370.,Pitch},Shade(0x302316));
                Fill({68.,Y-Pitch*.5},{4.,Pitch},Amber);
            }
            Text(Number(Wave),{80.,Y},bActive ? Amber : Silver,21.,16.,0.,true);
            if (Wave <= Cleared)
            {
                Line({102.,Y},{106.,Y+4.},Mint,2.);
                Line({106.,Y+4.},{114.,Y-5.},Mint,2.);
            }
            else Diamond({108.,Y},6.,Composition.boss != 0);
            FString Roster;
            for (int32 J=0; J<3; ++J)
            {
                if (!Units[J]) continue;
                if (!Roster.IsEmpty()) Roster += TEXT(", ");
                Roster += UTF8_TO_TCHAR(Models[J].model);
                if (Units[J]>1) Roster += FString::Printf(TEXT(" ×%u"),Units[J]);
            }
            Text(Roster,{126.,Y},Wave <= Cleared ? Silver : White,310.,16.);
            Line({68.,Y+Pitch*.5},{438.,Y+Pitch*.5},Grid);
        }
        Text(TEXT("Counts for one pilot. More pilots draw larger waves."),{69.,967.},Silver,369.,15.);
    }
    const FProjection Project(Chart,Ship.map);
    const auto Base = World(DorbitFlight::MapOneOrigin);
    const auto Here = Project(Origin);
    const auto Inside = ChartArea.ExpandBy(-19.);
    const auto OnCircle = [&](FVector Centre, double R, double T)
    {
        return Centre+FVector(-FMath::Sin(T+Chart.Yaw),FMath::Cos(T+Chart.Yaw),0.)*R;
    };
    double Step = 5000.;
    for (double R : {10000.,25000.,50000.,100000.})
        if (R*3. <= Project.Edge/(Chart.FrameZoom*Chart.Zoom)) Step = R;
    for (int32 Ring=0; Ring<=4; ++Ring)
    {
        const auto Centre = Ring ? Origin : Base;
        const double R = Ring ? Step*Ring : Project.Edge;
        auto Previous = Project(OnCircle(Centre,R,0.));
        for (int32 I=1; I<=144; ++I)
        {
            const double T = I*UE_DOUBLE_PI/72.;
            const auto WorldPoint = OnCircle(Centre,R,T);
            const auto Next = Project(WorldPoint);
            if (ChartArea.IsInside(Next) && ChartArea.IsInside(Previous) &&
                (!Ring || FVector::Distance(WorldPoint,Base) <= Project.Edge))
            {
                if (!Ring)
                {
                    Line(Previous,Next,Shade(0x372515),7.f);
                    const auto Tick = Project(OnCircle(Centre,R*(I%12 ? .98 : .96),T));
                    if (I%4 == 0 && ChartArea.IsInside(Tick)) Line(Next,Tick,Shade(0x925420));
                }
                Line(Previous,Next,Ring ? Shade(0x4c5d66) : Amber,Ring ? 1.f : 2.f);
            }
            Previous = Next;
        }
    }

    // Reserve all icon positions before placing any names. Both the label and
    // displaced symbol retain the original contact key for click selection.
    struct FMarker { FVector2D At; int32 Index; };
    TArray<FMarker,TInlineAllocator<48>> Markers;
    TArray<FBox2D,TInlineAllocator<96>> Taken;
    const auto Free = [&](const FBox2D& Area)
    {
        return ChartArea.IsInside(Area.Min) && ChartArea.IsInside(Area.Max) &&
            !Taken.ContainsByPredicate([&](const FBox2D& Other) { return Other.Intersect(Area); });
    };
    const auto Reserve = [&](FVector2D Point, int32 I)
    {
        Markers.Add({Point,I});
        Taken.Emplace(Point-FVector2D(17.),Point+FVector2D(17.));
    };
    if (Inside.IsInside(Here)) Reserve(Here,INDEX_NONE);
    for (int32 I=0; I<Count; ++I)
    {
        const auto& Pin = Chart.Pins[I];
        const auto Spot = Project(Pin.Point);
        if (!Inside.IsInside(Spot)) continue;
        const auto Foot = Project(FVector(Pin.Point.X,Pin.Point.Y,0.));
        const auto Tint = TintFor(Pin);
        if (ChartArea.IsInside(Foot))
        {
            Line(Foot,Spot,Tint*.38f,1.4f);
            Circle(Foot,2.7,Tint);
            Chart.Stems.Add({Foot,Spot,Pin.Key});
        }
        if (Selected(Pin) && Inside.IsInside(Here)) Line(Here,Spot,Amber,2.);
        auto At = Spot;
        for (int32 Attempt=1; Attempt<=96 && !Free({At-FVector2D(17.),At+FVector2D(17.)}); ++Attempt)
            At = Spot+DirectionAt(Attempt*2.4)*(22.*FMath::Sqrt(double(Attempt)));
        if (!Free({At-FVector2D(17.),At+FVector2D(17.)})) continue;
        Reserve(At,I);
        if (At != Spot)
        {
            Circle(Spot,2.8,Tint);
            Line(Spot,At,Tint*.55f,1.4f);
        }
        Chart.Hits.Add({{At-FVector2D(16.),At+FVector2D(16.)},Pin.Key});
    }
    for (const auto& Item : Markers)
    {
        const auto* Pin = Item.Index >= 0 ? &Chart.Pins[Item.Index] : nullptr;
        const auto At = Item.At;
        const auto Tint = Pin ? TintFor(*Pin) : White;
        const bool bActive = Pin && (Selected(*Pin) || Pin->Key == Chart.Focus);
        const FString Caption = Pin ? Pin->Label : FString(TEXT("YOU"));
        float W,H;
        Canvas->TextSize(LabelFont.Get(),Caption,W,H);
        const FVector2D Half(FMath::Min(116.,W*.5625+8.),15.);
        for (int32 Choice=0; Choice<26; ++Choice)
        {
            const int32 Rank = (Choice+2)/4;
            const double Sign = Choice%2 ? -1. : 1.;
            const auto Middle = At+FVector2D(Sign*(Half.X+25.), Rank*(Choice%4 < 2 ? -33. : 33.));
            const FBox2D Box(Middle-Half,Middle+Half);
            if (!Free(Box)) continue;
            Taken.Add(Box);
            if (Choice > 1) Line(At,Middle-FVector2D(Sign*Half.X,0.),Tint*.5f);
            Fill(Box.Min,Box.GetSize(),bActive ? Shade(0x3a2712) : Ink);
            if (bActive) Border(Box,Amber);
            Text(Caption,Middle,bActive ? White : Tint,Half.X*2.-9.,18.,.5);
            if (Pin) Chart.Hits.Add({Box,Pin->Key});
            break;
        }
    }
    for (const auto& Item : Markers)
    {
        if (Item.Index == INDEX_NONE)
        {
            const auto Forward = FRotator(Ship.pitch,Ship.yaw,0.).Vector();
            const auto Heading = (Project(Origin+Forward*20000.)-Here).GetSafeNormal();
            Arrow(Here,Heading*17.,White);
            continue;
        }
        const auto& Pin = Chart.Pins[Item.Index];
        Mark(Item.At,Pin,IsGate(Pin) ? 16. : !Pin.Key.id && Pin.Key.kind == Kind::Place ? 12. : 10.);
        if (Selected(Pin) || Item.Index == Focus) Brackets(Item.At,18.);
    }
    bool bOuter = true;
    for (int32 Ring=4; Ring>=0; --Ring)
    {
        const double R = Ring ? Step*Ring : Project.Edge;
        FString Label = Ring ? Distance(R) : FString(TEXT("FLIGHT LIMIT"));
        if (Ring && R >= 100000.)
            Label = FMath::Fmod(R,100000.) == 0. ? FString::Printf(TEXT("%.0f km"),R/100000.) :
                FString::Printf(TEXT("%.1f km"),R/100000.);
        if (Ring && bOuter) Label += TEXT(" FROM YOU");
        const FVector2D Half(Label.Len()*4.6+6.,11.);
        for (int32 Choice=0; Choice<24; ++Choice)
        {
            const double T = FMath::DegreesToRadians(38.+Choice*105.);
            const auto P = OnCircle(Ring ? Origin : Base,R,T);
            if (Ring && FVector::Distance(P,Base) > Project.Edge) continue;
            const auto Centre = Project(P);
            const FBox2D Box(Centre-Half,Centre+Half);
            if (!Free(Box)) continue;
            Taken.Add(Box);
            Fill(Box.Min,Box.GetSize(),Ink);
            Text(Label,Centre,Ring ? Silver : Amber,2.*Half.X-5.,15.,.5,!Ring);
            bOuter = false;
            break;
        }
    }
    Fill(Plot.Min,{Plot.GetSize().X,50.},Ink);
    Border(Plot,Grid);
    Line(ChartArea.Min,{Plot.Max.X,ChartArea.Min.Y},Grid);
    Arrow({493.,230.},{0.,-9.},White);
    Text(TEXT("YOU"),{512.,230.},Silver,46.,15.);
    Brackets({575.,230.},8.);
    Text(TEXT("WAYPOINT"),{593.,230.},Silver,90.,15.);
    double Legend = 706.;
    const auto Symbol = [&](FString Label, const FChartPin& Pin)
    {
        Mark({Legend,230.},Pin,7.);
        Legend += 43.+Text(Label,{Legend+17.,230.},Silver,116.,15.);
    };
    bool Shown[9]{};
    for (const auto& Pin : Chart.Pins)
    {
        const int32 Icon = Pin.Key.kind == Kind::Hostile ? (Heavy(Pilot.Combat.View.contacts[Pin.Key.id-1].species) ? 3 : 2) :
            Pin.Key.kind == Kind::Pilot ? 4 : Pin.Key.kind == Kind::Salvage ? 5 : Pin.Key.kind != Kind::Place ? 6 :
            IsSignal(Pin) ? 7 : IsGate(Pin) ? 1 : !Pin.Key.id ? 0 : 8;
        const TCHAR* Kinds[] = {TEXT("OUTPOST"),TEXT("GATE"),TEXT("HOSTILE"),TEXT("HEAVY"),TEXT("PILOT"),
            TEXT("CARGO"),TEXT("OBJECTIVE"),TEXT("UNSURVEYED"),TEXT("FIELD SITE")};
        if (!Shown[Icon] && Legend < 1600.) Symbol(Kinds[Icon],Pin);
        Shown[Icon] = true;
    }
    Text(FString::Printf(TEXT("ZOOM  %.0f%%"),Chart.Zoom*100.),{1850.,230.},Silver,125.,15.,1.);
    if (Focus >= 0)
    {
        const auto& Pin = Chart.Pins[Focus];
        const auto D = Pin.Point-Origin;
        FString Category, Info;
        double Right = 1635.;
        if (Pin.Key.kind == Kind::Hostile)
        {
            const auto& UnitData = Pilot.Combat.View.contacts[Pin.Key.id-1];
            const auto& Model = DorbitFlight::ContactCatalog[uint32(UnitData.species)];
            Category = Heavy(UnitData.species) ? TEXT("HEAVY HOSTILE") : TEXT("HOSTILE");
            Info = TEXT("Attacks pilots within ")+Distance(Model.detection)+TEXT(".");
            Figure(TEXT("BOUNTY"),Number(Model.reward)+TEXT(" CR"),1840.,151.,Amber);
            Figure(TEXT("SHIELD"),Number(int32(Model.shield)),1670.,100.);
            Figure(TEXT("HULL"),Number(int32(Model.hull)),1555.,105.);
            Right = 1210.;
        }
        else if (HasParts(Pin))
        {
            Category = TEXT("GATE PARTS");
            Info = TEXT("Fly within 12 m. Parts fit even with a full cargo hold.");
        }
        else if (IsGate(Pin))
        {
            Category = bInArena ? TEXT("ARENA EXIT") : TEXT("GATE");
            Info = bInArena && Run.phase == Rifts::Phase::Fighting ? TEXT("Exit sealed until the wave ends.") :
                FString::Printf(TEXT("Fly within 50 m and press %s to jump."),
                    *(bPad ? Pilot.Menu.Pad.Label(DorbitFlight::Gamepad::Jump) : Pilot.Deck.Caption(EKeys::J)));
        }
        else if (Pin.Key.kind == Kind::Place && !Pin.Key.id)
        {
            Category = TEXT("OUTPOST");
            Info = TEXT("Repairs, fitting and quest deliveries within 120 m.");
        }
        else if (IsSignal(Pin))
        {
            Category = TEXT("UNSURVEYED SITE");
            Info = TEXT("Stay within 42 m for three seconds to archive a signal.");
        }
        else
        {
            Category = Pin.Key.kind == Kind::Place ? TEXT("FIELD SITE") : Groups[Group(Pin.Key.kind)];
            Info = Pin.bManual ? TEXT("Manual approach required.") : FString::Printf(TEXT("Set a waypoint and press %s to approach."),
                *(bPad ? Pilot.Menu.Pad.Label(DorbitFlight::Gamepad::Autopilot) : Pilot.Deck.Caption(EKeys::P)));
        }
        const double Edge = Right+206.;
        Figure(TEXT("HEIGHT"),FMath::Abs(D.Z)<50. ? FString(TEXT("LEVEL")) : FString::Printf(TEXT("%+.0f m"),D.Z/100.),Edge,95.);
        Figure(TEXT("DISTANCE"),Distance(D.Size()),Edge-105.,112.);
        Description(490.,(Selected(Pin) ? TEXT("WAYPOINT   /   ") : TEXT(""))+Category,Pin.Label,Info,TintFor(Pin),Right-22.);
        Mark({522.,944.},Pin,12.);
    }
    Hint(54.,56.,bPad ? TEXT("A") : TEXT("CLICK"),TEXT("Set waypoint"));
    Hint(247.,54.,bPad ? TEXT("RS") : TEXT("DRAG"),TEXT("Rotate"));
    Hint(390.,65.,bPad ? TEXT("LT / RT") : TEXT("WHEEL"),TEXT("Zoom"));
}
