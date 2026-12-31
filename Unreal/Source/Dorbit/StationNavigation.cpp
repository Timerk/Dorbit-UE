#include "FlightPilot.h"
#include "FlightReports.h"
#include "Engine/World.h"
#include "FlightLink.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

int AFlightPilot::ConsolePage() const
{
    using Page = FFlightLaunch::EPage;
    if (Menu.bOpen) return Station::Settings;
    if (MainMenu.Page == Page::Quit) return Station::Quit;
    if (MainMenu.Page == Page::ConfirmReset) return Station::Reset;
    if (MainMenu.Page == Page::Address || MainMenu.Page == Page::Connecting) return Station::Connection;
    if (Trade.open && !MainMenu.Visible()) return Station::Partner;
    if (bStation && !MainMenu.Visible())
    {
        if (Panel == EServicePanel::Foundry && bCollectors) return Station::Robots;
        if (Panel == EServicePanel::Foundry && bForecast) return Station::Forecast;
        return int(Panel);
    }
    return MainMenu.Visible() || FirstFlight.InConsole() ? Station::Overview : -1;
}

Station::Controls AFlightPilot::ConsoleControls() const
{
    using namespace Station;
    const int Id = ConsolePage();
    Controls C;
    if (Id < 0 || Id == Partner) return C;
    const bool Waiting = MainMenu.Page == FFlightLaunch::EPage::Connecting;
    if (Id == Quit || Id == Station::Reset || Waiting)
    {
        C.add(Field,{670,573,390,68});
        if (!Waiting) C.add(Port,{1074,573,390,68});
        return C;
    }
    for (const auto& Entry : Rail)
    {
        if (!bCampaign && (Entry.id == int(EServicePanel::Journal) || Entry.id == int(EServicePanel::RollCall))) continue;
        if (!MainMenu.bEnabled && (Entry.id == Quit || Entry.id == Connection)) continue;
        C.add(Entry.id,railButton(Entry));
    }
    if (Id == Settings)
    {
        const FFlightMenuLayout L(1920,1080,true);
        const bool PadPage=Menu.Pad.bSettings;
        for (int I=0;I<(PadPage ? 12 : FFlightMenu::VisibleRows);++I)
        {
            const double Y=PadPage ? 88.+31*I : 112.+Menu.Pitch()*I;
            C.add(SettingBase+I,{L.Offset.X+52*L.Scale,L.Offset.Y+Y*L.Scale,(PadPage ? 854 : 390)*L.Scale,28*L.Scale});
        }
        return C;
    }
    if (Id == Connection)
    {
        for (int I=0;I<4;++I) C.add(Field+I,{670,382.+79*I,824,64});
        return C;
    }
    if (CanResetGuest()) C.add(Station::Reset,{0,990,263,40});
    if (Id == Overview)
    {
        landing(C);
        if (FlightReports::Pending() != FlightReports::Notice::None) C.add(Report,{310,110,740,84});
    }
    else services(C,Panel,ServiceLayout(),{Id,Console.details,bUtilities,
        Combat.View.foundry.finish[ModuleIndex]!=0,Panel==EServicePanel::Extras ? (bUtilities ? int(UtilityIndex) : Console.repair) :
        Panel==EServicePanel::Journal ? DorbitFlight::Campaign::chapter(Combat.View.campaign.state.step) : Console.ammo});
    return C;
}

void AFlightPilot::OpenConsolePanel(int Id)
{
    bStation = true;
    Panel = Id == Station::Modules || Id == Station::Forecast || Id == Station::Robots ?
        EServicePanel::Foundry : EServicePanel(Id);
    Console.details=false;
    bCollectors = Id == Station::Robots;
    bForecast = Id == Station::Forecast;
    ServicePointer = {};
    EquipmentQuantity = 1;
    JournalPage = Combat.View.campaign.state.step;
    ConfirmChapter = INDEX_NONE;
    if (Panel == EServicePanel::RollCall)
        JobBoard.select(Combat.View.jobs.state.tracked < 0 ? JobBoard.selected : Combat.View.jobs.state.tracked);
    if (Panel == EServicePanel::Engineering) Workshop = {};
    Combat.bAuto = false;
}

// Keyboard and pad retain their page-specific bindings. Shift+Tab or LB+RB
// enters the same ordered list the pointer hits. A stationary mouse never
// steals the frame from a keyboard or controller.
int AFlightPilot::ConsoleInput(APlayerController& PC)
{
    using namespace Station;
    using G = DorbitFlight::Gamepad;
    auto& S = Console;
    auto& Pad = Menu.Pad;
    const int Id = ConsolePage();
    S.now = GetWorld()->GetTimeSeconds();
    S.change(Id,S.now);
    if (Id < 0 || Id == Partner || MainMenu.bReleasing || Pad.bCapture) return -1;
    const auto C = ConsoleControls();
    const auto Pressed = [&](FKey K){ return PC.WasInputKeyJustPressed(K) || Pad.Navigate(K); };
    int W,H;
    PC.GetViewportSize(W,H);
    const double Unit = FMath::Min(W/1920.,H/1080.);
    FVector2D Mouse;
    const bool Click = Pressed(EKeys::LeftMouseButton);
    if (!Pad.bActive && Unit>0 && PC.GetMousePosition(Mouse.X,Mouse.Y))
    {
        Mouse /= Unit;
        if (Click || (S.sampled && (S.mouseX != Mouse.X || S.mouseY != Mouse.Y)))
            S.keyboard = S.navigating = false;
        S.sampled = true;
        S.mouseX = Mouse.X;
        S.mouseY = Mouse.Y;
        const Entrance Motion{S.now-S.changed,Menu.bReducedMotion};
        S.hover = C.hit(Mouse.X-(Id!=Settings && Mouse.X>=264. && Mouse.Y>=94. ? Motion.slide() : 0.),Mouse.Y);
    }
    else
    {
        S.hover = -1;
        S.sampled = false;
        S.mouseX = S.mouseY = -1.;
    }
    if (Pad.bActive || Pressed(EKeys::Up) || Pressed(EKeys::Down) || Pressed(EKeys::Left) ||
        Pressed(EKeys::Right) || Pressed(EKeys::Tab) || Pressed(EKeys::Enter)) S.keyboard = true;
    if (Pressed(EKeys::Up) || Pressed(EKeys::Down)) S.slotFocus = false;
    if (Pressed(EKeys::Left) || Pressed(EKeys::Right)) S.slotFocus = true;
    const bool Nav = (Pressed(EKeys::Tab) && PC.IsInputKeyDown(EKeys::LeftShift)) ||
        (Pad.Down(G::LB) && Pad.Tap(G::RB)) || (Pad.Down(G::RB) && Pad.Tap(G::LB)) ||
        (Id == Overview && Pressed(EKeys::Left));
    if (Nav && Id != Settings && Id != Connection && Id != Quit && Id != Station::Reset)
    {
        S.navigating = true;
        S.focus = C.find(group(Id)).w ? group(Id) : C.next(-1,1);
        return -2;
    }
    int Hit = Click ? S.hover : -1;
    if (Id==int(EServicePanel::Foundry) && S.details && !S.navigating &&
        (Pressed(EKeys::Escape) || Hit==Back))
    {
        S.details=false;
        ServicePointer={};
        return -2;
    }
    if (S.navigating)
    {
        if (Pressed(EKeys::Escape)) { S.navigating = false; return -2; }
        if (Pressed(EKeys::Up) || Pressed(EKeys::Left)) S.focus = C.next(S.focus,-1);
        if (Pressed(EKeys::Down) || Pressed(EKeys::Right) || Pressed(EKeys::Tab)) S.focus = C.next(S.focus,1);
        if (!Pressed(EKeys::Enter)) return -2;
        Hit = S.focus;
    }
    if (Click || Pressed(EKeys::Enter)) S.glow.pressed = S.now;
    if (Id==Forecast && Hit>=Hour && Hit<Hour+25)
    {
        ForecastHour=Hit-Hour;
        S.focus=Hit;
        return -2;
    }
    if (Hit>=Pick && Hit<Hour)
    {
        const int I=Hit-Pick;
        if (Id==int(EServicePanel::Armory))
        {
            S.ammo=I;
            if (I<4) Pulse=I;
            else if (I<8) Kite=I-4;
            else if (I>=10) Rook=I-6;
        }
        if (Id==int(EServicePanel::Extras)) S.repair=I;
        if (Id==int(EServicePanel::Journal) && I<DorbitFlight::Campaign::ChapterCount &&
            I<=DorbitFlight::Campaign::chapter(Combat.View.campaign.state.step))
        {
            JournalPage=DorbitFlight::Campaign::Chapters[I].start;
            ConfirmChapter=INDEX_NONE;
        }
        if (Id==Robots) CollectorIndex=I;
        if (Id==Forecast) ForecastOre=I;
        ServicePointer={};
        S.focus=Hit;
        return -2;
    }
    if (Hit==CloseModule || Hit==Refresh)
    {
        if (Hit==CloseModule) S.details=false;
        else { S.refreshed=S.now; S.refreshForecast=true; }
        S.navigating=false;
        ServicePointer={};
        return -2;
    }
    if (Hit == Report || (Id == Overview && C.find(Report).w && (Pressed(EKeys::D) || Pad.Tap(G::X))))
    {
        FlightReports::Dismiss();
        return -2;
    }
    if (Id == Overview && MainMenu.Visible())
    {
        if (Pressed(EKeys::B) || Pressed(EKeys::I)) Hit = int(EServicePanel::Services);
        else if (Pressed(EKeys::L)) Hit = int(EServicePanel::Journal);
        else if (Pressed(EKeys::Seven)) Hit = int(EServicePanel::Shipyard);
        else if (Pressed(EKeys::BackSpace) || Pressed(EKeys::F8) || Pad.Tap(G::LT)) Hit = Partner;
    }
    // The settings editor owns adjustment, rebinding and save semantics.
    if (Id==Settings && Hit>=SettingBase) return -1;
    return command(Hit);
}
