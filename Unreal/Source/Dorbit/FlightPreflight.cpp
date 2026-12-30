#include "FlightPilot.h"

#include "FlightLink.h"
#include "GateNavigation.h"
#include "PilotAccount.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Misc/ConfigCacheIni.h"

namespace
{
enum EBerthRow { Depart, Services, Yard, Logbook, Home, Companion, TradeRow = Companion };

struct FLessonKeys
{
    FKey Primary, Alternate;
};

FLessonKeys LessonKeys(int Index)
{
    static const FLessonKeys Keys[] = {
        {EKeys::RightMouseButton, {}}, {EKeys::W, EKeys::S}, {EKeys::A, EKeys::D},
        {EKeys::M, EKeys::F4}, {EKeys::P, {}}, {EKeys::E, EKeys::Q}, {EKeys::F5, {}},
        {EKeys::X, {}}, {EKeys::F, {}}, {EKeys::G, {}}, {EKeys::G, {}}, {EKeys::V, {}}, {EKeys::N, {}}};
    static_assert(UE_ARRAY_COUNT(Keys) == FFirstFlight::Count);
    return Keys[Index];
}

FString LessonLabel(int Index, const FFlightDeck& Deck, const FFlightGamepad& Pad)
{
    using F = FFirstFlight;
    using G = DorbitFlight::Gamepad;
    if (Pad.bActive)
    {
        switch (Index)
        {
        case F::Steer: return TEXT("RS");
        case F::Thrust: case F::Strafe: return TEXT("LS");
        case F::Map: return Pad.Label(G::Map);
        case F::Course: return Pad.Label(G::Autopilot);
        case F::Climb: return Pad.Label(G::Rise) + TEXT(" / ") + Pad.Label(G::Descend);
        case F::Layout: return TEXT("Start then RT");
        case F::Evade: return Pad.Label(G::Evade);
        case F::Rocket: return Pad.Label(G::Rocket);
        case F::Load: case F::Fire: return Pad.Label(G::Launcher);
        case F::Cruise: return Pad.Label(G::Cruise);
        case F::Journal: return Pad.Label(G::Discoveries);
        }
    }
    if (Index == F::Layout) return TEXT("F5 then HUD layout");
    const auto Pair = LessonKeys(Index);
    FString Keys = Deck.Caption(Pair.Primary);
    if (Pair.Alternate.IsValid()) Keys += TEXT(" / ") + Deck.Caption(Pair.Alternate);
    return Keys;
}
}

void AFlightPilot::ToggleEscort()
{
    if (!Escort) return;
    Escort->enabled = !Escort->enabled;
    if (!Menu.Path.IsEmpty())
    {
        GConfig->SetBool(TEXT("Dorbit.Offline"), TEXT("Wingman"), Escort->enabled, GGameUserSettingsIni);
        GConfig->Flush(false, GGameUserSettingsIni);
    }
}

void AFlightPilot::PreflightOrder(uint32 Order)
{
    Action = Order;
    OrderedBatches = 1;
    Request = Combat.View.handled + 1;
    Transaction = Combat.View.revision + 1;
}

void AFlightPilot::PollPreflight(APlayerController& PC)
{
    if (Menu.Poll(PC, false)) return;
    const auto Pressed = [&](FKey Key) { return PC.WasInputKeyJustPressed(Key) || Menu.Pad.Navigate(Key); };
    const int32 Count = (Escort || Link) ? 6 : 5;
    int32& Row = FirstFlight.Row;
    if (ConsoleHit < 0 && (Pressed(EKeys::Up) || Pressed(EKeys::Down) || Pressed(EKeys::Tab)))
    {
        Row = (Row + Count + (Pressed(EKeys::Up) ? -1 : 1)) % Count;
        return;
    }
    int32 Choice = INDEX_NONE;
    if (Link && (Pressed(EKeys::F8) || Menu.Pad.Tap(DorbitFlight::Gamepad::LT))) Choice = TradeRow;
    else if (ConsoleHit == Station::Start) Choice = Depart;
    else if (ConsoleHit == Station::Partner) Choice = Companion;
    else if (ConsoleHit >= 0) return;
    else if (Pressed(EKeys::Enter)) Choice = Row;
    else if (Pressed(EKeys::B) || Pressed(EKeys::I)) Choice = Services;
    else if (Pressed(EKeys::Seven)) Choice = Yard;
    else if (Pressed(EKeys::L)) Choice = Logbook;
    else if (Pressed(EKeys::BackSpace) && Escort) Choice = Companion;
    else if (Pressed(EKeys::Escape)) Choice = Home;
    if (Choice == INDEX_NONE) return;
    if (Choice == TradeRow && Link)
    {
        Row = TradeRow;
        if (FirstFlight.CanTrade(Link->Ready(), Drive.Ship.docked != 0, Action || Weapon, Combat.View.rescue != 0))
        {
            Menu.Play(&PC, FFlightMenu::ECue::Click);
            Menu.Pad.bTrade = true;
        }
        return;
    }
    Menu.Play(&PC, FFlightMenu::ECue::Click);
    Row = Depart;
    if (Choice == Home) MainMenu.Open(FFlightLaunch::EPage::Home);
    else if (Choice == Companion) ToggleEscort();
    else if (!Action && !Weapon && !bSaveError && !Combat.View.rescue)
    {
        if (Choice == Depart)
        {
            if (FirstFlight.Stage == FFirstFlight::EStage::Unavailable)
            {
                FirstFlight.Stage = FFirstFlight::EStage::Flying;
                MainMenu.bReleasing = true;
                bRadioReady = false;
            }
            else if (Drive.Ship.docked)
            {
                FirstFlight.Stage = FFirstFlight::EStage::Departing;
                PreflightOrder(DorbitFlight::Launch);
            }
        }
        else if (Drive.Ship.docked)
        {
            bStation = true;
            Panel = Choice == Yard ? EServicePanel::Shipyard :
                Choice == Logbook ? EServicePanel::Journal : EServicePanel::Services;
            JournalPage = Combat.View.campaign.state.step;
            ConfirmChapter = INDEX_NONE;
            MainMenu.bReleasing = true;
        }
    }
}

void AFlightPilot::CoachFlight(APlayerController& PC, float Seconds)
{
    // Count the actual layout page, never the menu button that leads to it.
    if (Deck.bOpen && Deck.Page == FFlightDeck::Instruments)
        FirstFlight.Practised |= FirstFlight.Showing & FFirstFlight::Bit(FFirstFlight::Layout);
    if (DepartureShot.Active() || FirstFlight.Stage != FFirstFlight::EStage::Flying || MainMenu.Visible() || MainMenu.bReleasing ||
        Menu.bOpen || Deck.bOpen || Deck.bReleasing || Chart.bOpen || Chart.bRelease ||
        bStation || bHideHUD || Trade.open || Drive.Ship.docked || Drive.Ship.rescue) return;
    const auto& Fight = Combat.View;
    const auto& Ship = Drive.Ship;
    FFirstFlight::Opportunity Now;
    Now.Sector = int32(Ship.map);
    Now.Guided = Drive.Navigator.enabled();
    Now.CruiseReady = !Ship.locked && !Combat.bAuto;
    Now.Plotted = Waypoint == FFlightChart::Dynamic && Chart.Selection.Key.kind == DorbitFlight::Navigation::Kind::Story &&
        Chart.Selection.Key.map == Ship.map && Chart.Selection.Key.id == Fight.campaign.state.step;
    Now.Locked = HasTarget();
    if (Now.Locked)
    {
        const auto& Enemy = Fight.contacts[Combat.Selected - 1];
        const DorbitFlight::Vector Here = Ship.position();
        const DorbitFlight::Vector There{Enemy.position.x, Enemy.position.y, Enemy.position.z};
        const auto* Portal = DorbitFlight::GalaxyGates::portal(Ship.map, Fight.gate.openMap());
        const bool bSafe = DorbitFlight::SectorRoutes::protectedArea(Ship.map, Here) ||
            (!Ship.map && Portal && (Portal->position - Here).squared() <= DorbitFlight::GateRadius * DorbitFlight::GateRadius);
        const auto InRange = [&](uint32 Type)
        {
            const double Range = DorbitFlight::RocketCatalog[Type].range;
            return !bSafe && !Ship.cruising && !Ship.braking && (There - Here).squared() <= Range * Range;
        };
        Now.Loaded = Fight.launcherType == Rook && Fight.loaded;
        const bool bEquipped = Fight.capacity && (Now.Loaded || Fight.rockets[Rook]);
        Now.Rack = bEquipped && !Fight.loading && !Fight.launcherCooldown && InRange(Rook);
        Now.Single = !bEquipped && Fight.rockets[Kite] && !Fight.singleCooldown && InRange(Kite);
        Now.CanEvade = Enemy.target == Ship.id && !Ship.cooldown && Ship.energy >= 25.f && !Ship.cruising && !Ship.braking;
    }
    const unsigned Eligible = FFirstFlight::Lesson(Fight.campaign.state.step, Now);
    unsigned Used = 0;
    using G = DorbitFlight::Gamepad;
    const auto& Pad = Menu.Pad;
    const bool GamepadUsed[] = {!Pad.Look.IsNearlyZero(), FMath::Abs(Pad.Move.Y) > .3, FMath::Abs(Pad.Move.X) > .3,
        Pad.Hit(G::Map), Pad.Hit(G::Autopilot), Pad.HeldAction(G::Rise) || Pad.HeldAction(G::Descend), false,
        Pad.Hit(G::Evade), Pad.Hit(G::Rocket), Pad.Hit(G::Launcher), Pad.Hit(G::Launcher), Pad.Hit(G::Cruise),
        Pad.Hit(G::Discoveries)};
    static_assert(UE_ARRAY_COUNT(GamepadUsed) == FFirstFlight::Count);
    for (int32 I = 0; I < FFirstFlight::Count; ++I)
    {
        if (!(Eligible & FFirstFlight::Bit(I)) || I == FFirstFlight::Layout) continue;
        if ((I == FFirstFlight::Map || I == FFirstFlight::Journal) && !GamepadUsed[I] &&
            (PC.IsInputKeyDown(EKeys::LeftAlt) || PC.IsInputKeyDown(EKeys::RightAlt))) continue;
        const auto Pair = LessonKeys(I);
        if (GamepadUsed[I] || PC.IsInputKeyDown(LessonKey(Pair.Primary)) ||
            (Pair.Alternate.IsValid() && PC.IsInputKeyDown(LessonKey(Pair.Alternate))))
            Used |= FFirstFlight::Bit(I);
    }
    FirstFlight.Teach(Fight.campaign.state.step, Eligible, Used, Seconds);
}

void AFlightHUD::DrawLesson(const AFlightPilot& Pilot, float Scale, float W, float H)
{
    const auto& Lesson = Pilot.FirstFlight;
    const float X = .5f * W - 330.f, Y = H - 290.f;
    const FLinearColor Ice(.20f, .81f, .96f), Ink(.003f, .012f, .023f, .93f), White(.87f, .95f, 1.f);
    int32 Count = 0;
    for (int32 I = 0; I < FFirstFlight::Count; ++I)
        if (Lesson.Showing & FFirstFlight::Bit(I)) ++Count;
    if (!Count) return;
    const float Span = 660.f / Count;
    const auto Caption = [&](const FString& Value, float Left, float Top, FLinearColor Color, UFont* Face)
    {
        float Width = 0, Height = 0;
        Canvas->TextSize(Face, Value, Width, Height);
        const float Size = FMath::Min(.88f, (Span - 18) / FMath::Max(1.f, Width));
        FCanvasTextItem Item(FVector2D((Left + (Span - Width * Size) * .5f) * Scale,
            (Top - Height * Size * .5f) * Scale), FText::FromString(Value), Face, Color);
        Item.Scale = FVector2D(Size * Scale);
        Canvas->DrawItem(Item);
    };
    int32 Slot = 0;
    for (int32 I = 0; I < FFirstFlight::Count; ++I)
    {
        if (!(Lesson.Showing & FFirstFlight::Bit(I))) continue;
        const FString Keys = LessonLabel(I, Pilot.Deck, Pilot.Menu.Pad);
        const float Left = X + Span * Slot++;
        const bool bUsed = (Lesson.Practised & FFirstFlight::Bit(I)) != 0;
        const FLinearColor Tint = bUsed ? Ice : FLinearColor(1.f, .54f, .17f);
        DrawRect(Ink, Left * Scale, Y * Scale, (Span - 2) * Scale, 52 * Scale);
        DrawRect(Tint, Left * Scale, Y * Scale, (Span - 2) * Scale, 2 * Scale);
        Caption(Keys, Left, Y + 16, Tint, KeyFont);
        FString Instruction = UTF8_TO_TCHAR(DorbitFlight::Campaign::Controls[I].text);
        if (Pilot.Menu.Pad.bActive && I == FFirstFlight::Steer) Instruction = TEXT("Move stick to steer");
        if (Pilot.Menu.Pad.bActive && I == FFirstFlight::Cruise) Instruction = TEXT("Toggle cruise while thrusting");
        Caption(Instruction, Left, Y + 37, White, LabelFont);
    }
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightLessonBindingTest, "Dorbit.Flight.LessonBindings",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FFlightLessonBindingTest::RunTest(const FString& Parameters)
{
    using F = FFirstFlight;
    using G = DorbitFlight::Gamepad;
    FFlightDeck Deck;
    FFlightGamepad Pad;
    TestTrue(TEXT("Swap autopilot and discoveries"), Deck.Bind(Deck.Keys.IndexOfByKey(EKeys::P), EKeys::N));
    TestEqual(TEXT("Map lesson"), LessonLabel(F::Map, Deck, Pad), Deck.Caption(EKeys::M) + TEXT(" / ") + Deck.Caption(EKeys::F4));
    TestEqual(TEXT("Plotted course"), LessonLabel(F::Course, Deck, Pad), Deck.Caption(EKeys::P));
    TestEqual(TEXT("Signal journal"), LessonLabel(F::Journal, Deck, Pad), Deck.Caption(EKeys::N));
    Pad.bActive = true;
    TestTrue(TEXT("Swap controller actions"), Pad.Settings.bind(G::Discoveries, G::chord + G::Y));
    TestEqual(TEXT("Controller discoveries"), LessonLabel(F::Journal, Deck, Pad), FString(TEXT("LB+Y")));
    TestEqual(TEXT("Controller course"), LessonLabel(F::Course, Deck, Pad), FString(TEXT("LB+View")));
    TestEqual(TEXT("Controller HUD editor"), LessonLabel(F::Layout, Deck, Pad), FString(TEXT("Start then RT")));
    return true;
}
#endif
