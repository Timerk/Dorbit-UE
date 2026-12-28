#include "FlightChart.h"

#include "FlightPilot.h"
#include "FlightLink.h"
#include "CampaignGuide.h"
#include "GateNavigation.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

namespace FlightChart
{
using namespace DorbitFlight::Navigation;
const FVector2D Sheet(1920., 1080.);
const FBox2D MapPanel({60., 140.}, {1338., 904.});
// Keep the range and height footer out of both the orbit and zoom pivot.
const FBox2D Plot(MapPanel.Min, MapPanel.Max - FVector2D(0., 52.));
const FVector2D Centre = Plot.GetCenter();
const FBox2D Switch({1380., 51.}, {1858., 116.});

FVector World(DorbitFlight::Vector V) { return {V.x, V.y, V.z}; }
DorbitFlight::Vector Local(FVector V) { return {V.X, V.Y, V.Z}; }
FString Distance(double Cm)
{
    return Cm >= 100000. ? FString::Printf(TEXT("%.2f km"), Cm / 100000.) :
        FString::Printf(TEXT("%.0f m"), Cm / 100.);
}
}

bool AFlightPilot::ShowRadar() const
{
    return !bHideHUD && !bTrial && !bStation && !Drive.Ship.docked && !Drive.Ship.rescue &&
        !Deck.Hidden[FFlightDeck::Radar] && !Deck.bOpen && !FirstFlight.InConsole() &&
        !Trade.open && !MainMenu.Visible() && !Menu.bOpen && (!Link || Link->Ready()) &&
        (!bCampaign || Combat.View.campaign.state.step >= 1 || Chart.bRevealed);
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
    namespace Routes = DorbitFlight::SectorRoutes;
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
        return;
    }
    if (bCampaign)
    {
        const auto Goal = DorbitFlight::Campaign::marker(View, Ship);
        const auto& State = View.campaign.state;
        const auto* Mission = State.current();
        // Kill and salvage steps already have individual, life-bound pins.
        if (Mission && Goal.name && (Goal.plot || Mission->site.speed || Mission->site.drift))
            Pins.Add(FChartPin{{Kind::Story, Map, uint32(State.step)}, World(Goal.position),
                FString(TEXT("Story   /   ")) + UTF8_TO_TCHAR(Goal.name), !Goal.plot,
                Mission->type == DorbitFlight::Campaign::Type::Deliver, FMath::Min(500., Goal.radius * .6)});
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
        Pins.Add(FChartPin{{Kind::Place, Map, uint32(Id)}, WaypointPosition(Id), WaypointName(Id)});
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
                Name = Id.kind == Kind::Salvage ? FString::Printf(TEXT("Cargo   /   %u"), Unit.loot) :
                    FString::Printf(TEXT("%s   %02u%s"), UTF8_TO_TCHAR(Model), Id.id,
                        Unit.target == Ship.id ? TEXT("   /   THREAT") : TEXT(""));
            }
            Pins.Add(FChartPin{Id, World(Point), Name, false, false, Id.kind == Kind::Salvage ? 500. : 2000.});
        });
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

void AFlightPilot::SelectPin(const FChartPin& Pin)
{
    using namespace FlightChart;
    // The pilot may click an older chart frame as a patrol withdraws.
    if (Pin.Key.kind == Kind::Hostile && (Pin.Key.map != Drive.Ship.map ||
        !Combat.CanLock(Drive.Ship.map, Pin.Key.id) ||
        Combat.View.contacts[Pin.Key.id - 1].life != Pin.Key.life)) return;
    Drive.CancelRoute();
    DestinationIndex = INDEX_NONE;
    Combat.bAuto = false;
    Combat.Selected = 0;
    if (Pin.Key.kind == Kind::Sector)
    {
        DestinationIndex = int32(Pin.Key.id);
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

    const auto Tap = [&](const FKey& Button) { return PC.WasInputKeyJustPressed(Button); };
    int32 Width, Height;
    PC.GetViewportSize(Width, Height);
    const double Unit = FMath::Min(Width / 1920., Height / 1080.);
    FVector2D Pixel;
    const bool bMouse = Unit > 0. && PC.GetMousePosition(Pixel.X, Pixel.Y);
    const FVector2D Mouse = bMouse ? Pixel / Unit : FVector2D(-1., -1.);
    const bool bLeft = Tap(EKeys::LeftMouseButton);
    if (!Chart.bOpen)
    {
        const bool bRadar = ShowRadar();
        if (bRadar)
        {
            const int32 Step = int32(Tap(EKeys::Equals) || Tap(EKeys::Add)) -
                int32(Tap(EKeys::Hyphen) || Tap(EKeys::Subtract));
            Chart.RangeIndex = FMath::Clamp(Chart.RangeIndex + Step, 0, int32(UE_ARRAY_COUNT(Chart.Ranges)) - 1);
        }
        if (!Tap(EKeys::F4))
        {
            if (!bRadar || !bLeft || !bMouse || bSteering ||
                !Chart.Radar(Deck, Width / Unit, Height / Unit).IsInside(Mouse)) return false;
            // Quickslots draw above the scope when a pilot overlaps the two.
            bool bSlot = false;
            Deck.Pressed(PC, FlightSlots(), true, bSlot);
            if (bSlot) return false;
        }
        Chart.bOpen = Chart.bRevealed = true;
        Chart.Focus = Waypoint == FFlightChart::Dynamic ? Chart.Selection.Key : Key{Kind::Place, Drive.Ship.map, uint32(Waypoint)};
        RefreshChart();
        if (Chart.Index(Chart.Focus) < 0 && !Chart.Pins.IsEmpty()) Chart.Focus = Chart.Pins[0].Key;
        return true;
    }
    const auto Close = [&]()
    {
        Chart.Close();
        Chart.bRelease = FlightControlsHeld(PC);
    };
    if (Tap(EKeys::Escape) || Tap(EKeys::F4) || Tap(Deck.Key(EKeys::H)))
    {
        if (Tap(Deck.Key(EKeys::H))) bHideHUD = true;
        Close();
        return true;
    }
    const FVector2D CursorPos = bMouse ? Mouse - (FVector2D(Width, Height) / Unit - Sheet) * .5 : Mouse;
    if (Tap(EKeys::Tab) || (bLeft && Switch.IsInside(CursorPos)))
    {
        Chart.bNetwork = !Chart.bNetwork;
        Chart.bPressed = false;
        Chart.Hits.Reset();
        Chart.Stems.Reset();
        RefreshChart();
        Chart.Focus = Chart.Pins.IsEmpty() ? Key{} : Chart.Pins[0].Key;
        return true;
    }
    if (!Chart.bNetwork && Tap(EKeys::Home))
    {
        Chart.Yaw = 0.;
        Chart.Tilt = 48.;
        Chart.Zoom = 1.;
        Chart.Pan = FVector2D::ZeroVector;
    }
    const int32 Wheel = int32(Tap(EKeys::MouseScrollUp)) - int32(Tap(EKeys::MouseScrollDown));
    const bool bPlot = Plot.IsInside(CursorPos) && !Chart.bNetwork;
    if (bPlot && Wheel)
    {
        const double Previous = Chart.Zoom;
        Chart.Zoom = FMath::Clamp(Previous * (Wheel > 0 ? 1.25 : .8), .6, 3.);
        const auto Pivot = CursorPos - Centre;
        Chart.Pan = Pivot - (Pivot - Chart.Pan) * (Chart.Zoom / Previous);
    }
    if (bMouse && !Chart.bPressed && CursorPos != Chart.Hover)
    {
        Chart.Hover = CursorPos;
        const auto Pointed = Chart.Hit(CursorPos);
        if (Chart.Index(Pointed) >= 0) Chart.Focus = Pointed;
    }
    const int32 Delta = int32(Tap(EKeys::Down)) - int32(Tap(EKeys::Up)) - (bPlot ? 0 : Wheel);
    if (Delta && !Chart.Pins.IsEmpty())
    {
        const int32 N = Chart.Pins.Num();
        Chart.Focus = Chart.Pins[(FMath::Max(0, Chart.Index(Chart.Focus)) + N + Delta) % N].Key;
    }
    Key Pick = Tap(EKeys::Enter) ? Chart.Focus : Key{};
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
        if (bMouse && !Chart.bNetwork && Plot.IsInside(Chart.Anchor) && (Chart.bRotating || Motion.Size() > 5.))
        {
            Chart.bRotating = true;
            Chart.Yaw += Motion.X * .33;
            Chart.Tilt = FMath::Clamp(Chart.Tilt + Motion.Y * .25, 12., 88.);
            Chart.Anchor = CursorPos;
        }
        if (!PC.IsInputKeyDown(EKeys::LeftMouseButton) && !PC.IsInputKeyDown(EKeys::RightMouseButton))
        {
            if (!Chart.bRotating && bMouse && Chart.Hit(CursorPos) == Chart.Pressed) Pick = Chart.Pressed;
            Chart.bPressed = false;
        }
    }
    const int32 At = Chart.Index(Pick);
    if (At >= 0)
    {
        SelectPin(Chart.Pins[At]);
        Close();
    }
    return true;
}

void AFlightHUD::DrawChart(AFlightPilot& Pilot, float Scale)
{
    using namespace FlightChart;
    namespace Routes = DorbitFlight::SectorRoutes;
    auto& Chart = Pilot.Chart;
    const auto& Ship = Pilot.Drive.Ship;
    const auto Origin = Pilot.Drive.Position();
    const FVector2D Screen(Canvas->SizeX / Scale, Canvas->SizeY / Scale);
    const auto Offset = Chart.bOpen ? (Screen - Sheet) * .5 : FVector2D::ZeroVector;
    const FLinearColor Ink(.003f, .011f, .023f, .94f), Panel(.008f, .026f, .044f, .96f);
    const FLinearColor Grid(.052f, .158f, .207f, .78f), Ice(.165f, .78f, .96f), Silver(.52f, .72f, .81f);
    const FLinearColor White(.92f, .97f, 1.f), Amber(1.f, .59f, .13f), Coral(1.f, .22f, .18f);
    const FLinearColor Mint(.23f, .94f, .65f), Violet(.71f, .54f, 1.f);
    const auto Fill = [&](FVector2D At, FVector2D Size, FLinearColor Tint)
    {
        At = (At + Offset) * Scale;
        DrawRect(Tint, At.X, At.Y, Size.X * Scale, Size.Y * Scale);
    };
    const auto Line = [&](FVector2D A, FVector2D B, FLinearColor Tint, float Weight = 1.f)
    {
        A = (A + Offset) * Scale;
        B = (B + Offset) * Scale;
        DrawLine(A.X, A.Y, B.X, B.Y, Tint, Weight * Scale);
    };
    const auto Text = [&](FString Label, FVector2D At, FLinearColor Tint, double Width, double Align = 0., bool bBold = false)
    {
        UFont* Face = bBold && KeyFont ? KeyFont.Get() : LabelFont.Get();
        float W, H;
        Canvas->TextSize(Face, Label, W, H);
        const double Factor = FMath::Min(1., Width / FMath::Max(1.f, W));
        At = (At + Offset - FVector2D(W * Align, H * .5) * Factor) * Scale;
        FCanvasTextItem Item(At.RoundToVector(), FText::FromString(Label), Face, Tint);
        Item.Scale = FVector2D(Scale, Scale) * Factor;
        Canvas->DrawItem(Item);
    };
    const auto Ring = [&](FVector2D C, double R, FLinearColor Tint)
    {
        auto Last = C + FVector2D(R, 0);
        const int32 Count = R < 24. ? 16 : 56;
        for (int32 I = 1; I <= Count; ++I)
        {
            const double T = 2. * UE_DOUBLE_PI * I / Count;
            const auto Next = C + FVector2D(FMath::Cos(T), FMath::Sin(T)) * R;
            Line(Last, Next, Tint, 1.4f);
            Last = Next;
        }
    };
    const auto TintFor = [&](const FChartPin& Pin)
    {
        switch (Pin.Key.kind)
        {
        case Kind::Hostile: return Coral;
        case Kind::Salvage: return Violet;
        case Kind::Pilot: return Ice;
        case Kind::Place: return !Pin.Key.id ? Mint : Ice;
        case Kind::Story: return Amber;
        case Kind::Job: return Mint;
        default: return Ice;
        }
    };
    const auto Mark = [&](FVector2D At, const FChartPin& Pin, double R)
    {
        const auto Tint = TintFor(Pin);
        const FVector2D X(R, 0.), Y(0., R);
        if (Pin.Key.kind == Kind::Hostile)
        {
            Line(At - X + Y, At - Y, Tint, 2.3f);
            Line(At - Y, At + X + Y, Tint, 2.3f);
            Line(At + X + Y, At - X + Y, Tint, 2.3f);
        }
        else if (Pin.Key.kind == Kind::Pilot || Pin.Key.kind == Kind::Salvage)
            Fill(At - (X + Y) * .72, (X + Y) * 1.44, Tint);
        else
            for (double Sign : {-1., 1.})
            {
                Line(At - Y, At + X * Sign, Tint, 2.f);
                Line(At + Y, At + X * Sign, Tint, 2.f);
            }
    };
    const auto Heading = [&](FVector2D At, FVector2D Nose)
    {
        const FVector2D Side(-Nose.Y * .62, Nose.X * .62);
        Line(At + Nose, At - Nose * .7 + Side, White, 2.6f);
        Line(At + Nose, At - Nose * .7 - Side, White, 2.6f);
        Line(At - Nose * .7 + Side, At - Nose * .7 - Side, White, 2.6f);
    };
    const auto Selected = [&](const FChartPin& Pin)
    {
        return Pilot.Waypoint == FFlightChart::Dynamic ? Chart.Selection.Key == Pin.Key :
            Pin.Key.kind == Kind::Place && (int32(Pin.Key.id) == Pilot.Waypoint ||
                (Pilot.DestinationIndex >= 0 && Pilot.HasWaypoint() && Pin.Point.Equals(Pilot.WaypointPosition())));
    };
    if (!Chart.bOpen)
    {
        const auto Bounds = Chart.Radar(Pilot.Deck, Screen.X, Screen.Y);
        const auto C = Bounds.GetCenter();
        const int32 Metres = Chart.Ranges[Chart.RangeIndex];
        Fill(Bounds.Min, Bounds.GetSize(), Ink);
        Fill(Bounds.Min, {3., 37.}, Ice);
        Text(TEXT("F4    SECTOR MAP"), Bounds.Min + FVector2D(15., 19.), White, 169., 0., true);
        Text(Distance(Metres * 100.), Bounds.Min + FVector2D(281., 19.), Ice, 90., 1.);
        Line(C - FVector2D(112., 0.), C + FVector2D(112., 0.), Grid);
        Line(C - FVector2D(0., 92.), C + FVector2D(0., 92.), Grid);
        for (double Radius : {44., 88.}) Ring(C, Radius, Grid);
        for (double Sign : {-1., 1.}) Line(C, C + FVector2D(44. * Sign, -76.), Grid);
        int32 Threats = 0;
        for (const auto& Pin : Chart.Pins)
        {
            const bool bActive = Selected(Pin) ||
                (Pin.Key.kind == Kind::Hostile && Pin.Key.id == Pilot.Combat.Selected);
            const auto V = bearing(Local(Pin.Point - Origin), Ship.yaw, Ship.pitch);
            const double Range = FMath::Sqrt(V.squared()) / 100.;
            if (Range > Metres && !bActive) continue;
            const auto At = C + FVector2D(V.x, V.y) * (88. / (100. * FMath::Max(double(Metres), Range)));
            if (bActive) Ring(At, 9., Amber);
            if (FMath::Abs(V.z) > 1000.)
                Line(At, At + FVector2D(0., V.z > 0. ? -11. : 11.), TintFor(Pin), 1.6f);
            Mark(At, Pin, 4.);
            // A tracked contact beyond the current range stays on the rim.
            if (Pin.Key.kind == Kind::Hostile && Range <= Metres) ++Threats;
        }
        Heading(C, {0., -9.});
        Text(FString::Printf(TEXT("%d hostile%s in range"), Threats, Threats == 1 ? TEXT("") : TEXT("s")),
            Bounds.Min + FVector2D(15., 235.), Threats ? Coral : Silver, 151.);
        Text(TEXT("- / +    range"), Bounds.Min + FVector2D(281., 235.), Silver, 129., 1.);
        return;
    }

    Chart.Hits.Reset();
    Chart.Stems.Reset();
    Fill(-Offset, Screen, Ink);
    Fill(MapPanel.Min, MapPanel.GetSize(), Panel);
    Fill({1380., 140.}, {478., 764.}, Panel);
    Fill({60., 51.}, {5., 65.}, Ice);
    Text(UTF8_TO_TCHAR(DorbitFlight::GalaxyGates::locationName(Ship.map)), {85., 67.}, Ice, 650., 0., true);
    Text(Chart.bNetwork ? TEXT("SECTOR NETWORK    /    Select a destination to mark the next gate") :
        TEXT("LOCAL SPACE    /    Drag to rotate    /    Wheel to zoom    /    Home to reset"),
        {85., 103.}, White, 1030.);
    Fill(Switch.Min, Switch.GetSize(), Grid);
    Text(Chart.bNetwork ? TEXT("TAB     /     Return to local space") : TEXT("TAB     /     Sector network"),
        Switch.GetCenter(), White, 435., .5, true);
    const auto Hit = [&](FVector2D C, FVector2D Half, const FChartPin& Pin)
    {
        Chart.Hits.Add(FFlightChart::FHit{FBox2D(C - Half, C + Half), Pin.Key});
    };
    if (Chart.bNetwork)
    {
        const FVector2D Nodes[] = {{188., 500.}, {474., 500.}, {754., 289.}, {836., 673.}, {1168., 673.}};
        static_assert(UE_ARRAY_COUNT(Nodes) == Routes::Sectors.size());
        for (int32 I = 0; I < Chart.Pins.Num(); ++I)
            for (int32 J = I + 1; J < Chart.Pins.Num(); ++J)
                if (Routes::link(Routes::Sectors[I].id, Routes::Sectors[J].id)) Line(Nodes[I], Nodes[J], Grid, 4.f);
        for (int32 I = 0; I < Chart.Pins.Num(); ++I)
        {
            const auto& Pin = Chart.Pins[I];
            const auto At = Nodes[I];
            const bool bHere = Ship.map == Routes::Sectors[I].id;
            const auto Tint = bHere ? Mint : I == Pilot.DestinationIndex ? Amber : Ice;
            Ring(At, 29., Tint);
            Ring(At, 17., Grid);
            if (Chart.Focus == Pin.Key) Ring(At, 38., White);
            Fill(At - FVector2D(6., 6.), {12., 12.}, Tint);
            Text(Pin.Label, At + FVector2D(0., 62.), Tint, 235., .5, true);
            if (bHere) Text(TEXT("YOU ARE HERE"), At + FVector2D(0., 94.), Silver, 210., .5);
            Hit(At + FVector2D(0., 18.), {110., 61.}, Pin);
        }
        Text(TEXT("P   Approach gate      /      J   Jump within 50 m      /      Confirm each leg"),
            {699., 860.}, Silver, 1000., .5);
    }
    else
    {
        const double Edge = DorbitFlight::GalaxyGates::find(Ship.map) ?
            DorbitFlight::GalaxyGates::ArenaRadius : DorbitFlight::MapOneRadius;
        const double Pixels = 446. * Chart.Zoom / Edge;
        // The horizontal axis is unforeshortened at every tilt. Keep the
        // scale in the header so it never masks a marker or a hit region.
        double ScaleCm = 10000.;
        for (double Cm : {20000., 50000., 100000., 200000.})
            if (Cm * Pixels <= 160.) ScaleCm = Cm;
        const double Span = ScaleCm * Pixels * .5;
        const double Mid = MapPanel.Max.X - 104.;
        Text(Distance(ScaleCm), {Mid, 67.}, Silver, 160., .5);
        Line({Mid - Span, 101.}, {Mid + Span, 101.}, Silver, 2.f);
        for (double X : {Mid - Span, Mid + Span})
            Line({X, 94.}, {X, 108.}, Silver, 2.f);
        const auto Base = World(DorbitFlight::MapOneOrigin);
        const auto Project = [&](FVector Point)
        {
            const auto V = project(Local(Point - Base), Chart.Yaw, Chart.Tilt);
            return Centre + Chart.Pan + FVector2D(V.x, V.y) * Pixels;
        };
        const auto Disc = [&](FVector C, double Radius, FLinearColor Tint)
        {
            auto Last = Project(C + FVector(Radius, 0., 0.));
            for (int32 I = 1; I <= 96; ++I)
            {
                const double T = 2. * UE_DOUBLE_PI * I / 96.;
                const auto Next = Project(C + FVector(FMath::Cos(T), FMath::Sin(T), 0.) * Radius);
                if (Plot.IsInside(Next) && Plot.IsInside(Last)) Line(Last, Next, Tint, 1.4f);
                Last = Next;
            }
        };
        Disc(Base, Edge, FLinearColor(.6f, .25f, .07f));
        for (double R : {.25, .5, .75}) Disc(Origin, Edge * R, Grid);
        Disc(Origin, Chart.Ranges[Chart.RangeIndex] * 100., Ice);
        const auto Here = Project(Origin);
        TArray<FVector2D, TInlineAllocator<48>> Filled;
        if (Plot.IsInside(Here))
        {
            Heading(Here, (Project(Origin + FRotator(0., Ship.yaw, 0.).Vector() * Edge) - Here).GetSafeNormal() * 14.);
            Filled.Add(Here);
        }
        const auto Inner = Plot.ExpandBy(-18.);
        for (const auto& Pin : Chart.Pins)
        {
            const auto Spot = Project(Pin.Point);
            if (!Inner.IsInside(Spot)) continue;
            const auto Foot = Project(FVector(Pin.Point.X, Pin.Point.Y, Base.Z));
            if (Plot.IsInside(Foot))
            {
                Line(Foot, Spot, Chart.Focus == Pin.Key ? Silver : Grid, 2.f);
                Chart.Stems.Add(FFlightChart::FStem{Foot, Spot, Pin.Key});
            }
            if (Selected(Pin) && Plot.IsInside(Here)) Line(Here, Spot, Amber, 1.7f);
            // Separate clustered icons without changing the bearing or hit identity.
            auto At = Spot;
            for (int32 I = 1; I <= 48; ++I)
            {
                if (Inner.IsInside(At) && !Filled.ContainsByPredicate([&](FVector2D Other)
                    { return FVector2D::Distance(Other, At) < 33.; })) break;
                const double T = 2.4 * I;
                At = Spot + FVector2D(FMath::Cos(T), FMath::Sin(T)) * (27. * FMath::Sqrt(double(I)));
            }
            if (!Inner.IsInside(At)) continue;
            Filled.Add(At);
            if (Spot != At)
            {
                Fill(Spot - FVector2D(2.), {4., 4.}, TintFor(Pin));
                Line(Spot, At, Grid, 1.5f);
            }
            if (Pin.Key == Chart.Focus || Selected(Pin)) Ring(At, 15., Selected(Pin) ? Amber : White);
            Mark(At, Pin, 7.);
            Hit(At, {15., 15.}, Pin);
        }
        Fill({Plot.Min.X, Plot.Max.Y}, {Plot.GetSize().X, MapPanel.Max.Y - Plot.Max.Y}, Ink);
        const int32 Hovered = Chart.Index(Chart.Focus);
        if (Hovered < 0)
            Text(TEXT("Amber boundary    /    Cyan radar range    /    Stems indicate altitude"),
                {699., 879.}, Silver, 960., .5);
        else
        {
            const auto& Pin = Chart.Pins[Hovered];
            const auto Delta = Pin.Point - Origin;
            Text(Pin.Label, {90., 879.}, TintFor(Pin), 500., 0., true);
            Text(FString::Printf(TEXT("Range   %s       /       Height   %+.0f m"),
                *Distance(Delta.Size()), Delta.Z / 100.), {1308., 879.}, White, 624., 1.);
        }
    }
    const int32 Index = Chart.Index(Chart.Focus);
    const int32 Start = FMath::Max(0, Index) / Chart.Rows * Chart.Rows;
    Text(FString::Printf(TEXT("DESTINATIONS    /    %d - %d  of  %d"), Chart.Pins.IsEmpty() ? 0 : Start + 1,
        FMath::Min(Start + Chart.Rows, Chart.Pins.Num()), Chart.Pins.Num()), {1403., 173.}, Silver, 420., 0., true);
    for (int32 I = Start; I < FMath::Min(Start + Chart.Rows, Chart.Pins.Num()); ++I)
    {
        const auto& Pin = Chart.Pins[I];
        const double Y = 226. + (I - Start) * 53.;
        if (I == Index) Fill({1380., Y - 24.}, {478., 48.}, Grid);
        if (Selected(Pin)) Fill({1380., Y - 24.}, {4., 48.}, Amber);
        Mark({1411., Y}, Pin, 6.);
        Text(Pin.Label, {1435., Y}, I == Index ? White : TintFor(Pin), Chart.bNetwork ? 396. : 280.);
        if (!Chart.bNetwork)
            Text(Distance(FVector::Distance(Origin, Pin.Point)), {1838., Y}, Silver, 107., 1.);
        Hit({1619., Y}, {239., 25.}, Pin);
    }
    Text(TEXT("Select a marker or row    /    Up, down and Enter    /    F4 or Esc   Close"),
        {60., 952.}, White, 1110., 0., true);
    Text(TEXT("Triangle   Hostile      /      Square   Pilot or cargo      /      Diamond   Landmark or objective"),
        {60., 999.}, Silver, 1200.);
    Text(TEXT("FLIGHT LIVE    /    Engines idle"), {1858., 952.}, Amber, 471., 1., true);
    Text(Index >= 0 && Chart.Pins[Index].bManual ? TEXT("Manual approach required") :
        TEXT("Press P after selection to approach"), {1858., 999.}, Ice, 480., 1.);
}
