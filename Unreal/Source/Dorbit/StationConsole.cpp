#include "StationConsole.h"
#include "FlightPilot.h"
#include "StationKit.h"
#include "FlightLink.h"
#include "FlightReports.h"
#include "PilotAccount.h"
#include "StationComparison.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"

void AFlightHUD::DrawDoors(AFlightPilot& P)
{
    const double Age = GetWorld()->GetTimeSeconds()-P.Console.launch;
    const double T = Station::doors(Age,P.Menu.bReducedMotion);
    const double H = Canvas->SizeY*.5, W = Canvas->SizeX;
    const double Door = H*FMath::Pow(FMath::Max(0.,1.-T/.75),1./.35);
    const auto Shade = FStationKit::Hex(0x070b0e,1-FMath::SmoothStep(.55,1.,T));
    const auto Edge = FStationKit::Hex(0xff880b,.9*(1-FMath::SmoothStep(.3,.9,T)));
    DrawRect(Shade,0,0,W,Door);
    DrawRect(Shade,0,2*H-Door,W,Door);
    DrawRect(Edge,0,Door-2,W,2);
    DrawRect(Edge,0,2*H-Door,W,2);
    DrawRect(FLinearColor(1,.86f,.66f,.32*(1-FMath::SmoothStep(0.,.45,T))),0,Door,W,2*(H-Door));
}

void AFlightHUD::DrawConsole(AFlightPilot& P,float Scale)
{
    namespace S = Station;
    using Page = FFlightLaunch::EPage;
    const auto& V = P.Combat.View;
    const auto& M = P.MainMenu;
    const auto& Pad = P.Menu.Pad;
    auto& Fx = P.Console;
    const int Id = P.ConsolePage();
    const bool Still = P.Menu.bReducedMotion;
    const double Now = Fx.now;
    // A flight quickslot may have changed the active tier since the last
    // purchase. The quote and the numbered order must use the same tier.
    if (Id==int(EServicePanel::Armory))
    {
        if (Fx.ammo<4) Fx.ammo=P.Pulse;
        else if (Fx.ammo<8) Fx.ammo=4+P.Kite;
        else if (Fx.ammo>=10) Fx.ammo=6+P.Rook;
    }
    const auto C = P.ConsoleControls();
    const bool Initial = Fx.page < 0;
    Fx.change(Id,Now);
    FStationKit K{*this,*Canvas,InstrumentMask,LabelFont,KeyFont,ConsoleArt,Fx,Scale,Still};
    K.LoadArt();
    const int Group = S::group(Id);
    const bool Home = Id == S::Overview, Yard = Id == int(EServicePanel::Shipyard);
    const bool Fitting = Id == int(EServicePanel::Lasers) || Id == int(EServicePanel::Generators);
    const bool Modal = Id == S::Quit || Id == S::Reset || Id == S::Connection;
    const S::Entrance Entry{Now-Fx.changed,Still};
    if (Fx.shot < 0 && !Fx.navigating)
    {
        if (Home && M.Visible())
        {
            constexpr int Rows[] = {S::Start,S::Connection,S::Settings,S::Quit,S::Reset};
            Fx.focus = Rows[FMath::Clamp(M.Row,0,4)];
        }
        else if (Home)
        {
            constexpr int Rows[] = {S::Start,int(EServicePanel::Services),int(EServicePanel::Shipyard),
                int(EServicePanel::Journal),S::Overview,S::Partner};
            Fx.focus = Rows[FMath::Clamp(P.FirstFlight.Row,0,5)];
        }
        else if (Id == S::Settings)
        {
            const int First=FMath::Clamp(Pad.Row-5,0,int(DorbitFlight::Gamepad::Actions)+4-12);
            Fx.focus=S::SettingBase+(Pad.bSettings ? Pad.Row-First : P.Menu.VisibleIndex()-P.Menu.FirstRow());
        }
        else if (Modal) Fx.focus = S::Field+M.Row;
        else if (P.bStation)
        {
            Fx.focus = Group;
            const auto Layout = P.ServiceLayout();
            const auto Offer = P.ServiceOffer();
            const bool Alternate=Id==int(EServicePanel::Engineering) &&
                P.Workshop.second(P.Workshop.find(DorbitFlight::ownerProfile(V)));
            for (int I=0;I<Layout.count;++I)
            {
                const auto& B=Layout.buttons[I];
                if (Id==int(EServicePanel::Engineering) && B.kind==S::UI::Kind::Command &&
                    B.key==(Alternate ? S::UI::Key::Right : S::UI::Key::Left)) Fx.focus=S::ServiceBase+I;
                if (B.kind==S::UI::Kind::Select && B.index==int(Offer[6])) Fx.focus = S::ServiceBase+I;
                if (B.kind==S::UI::Kind::Slot && B.index==int(Offer[8]) && Fx.slotFocus) Fx.focus = S::ServiceBase+I;
            }
        }
        else Fx.focus = Group;
        if (Id==S::Forecast) Fx.focus=Fx.slotFocus ? S::Hour+P.ForecastHour : S::Pick+P.ForecastOre;
        if (Id==int(EServicePanel::Armory)) Fx.focus=S::Pick+Fx.ammo;
        if (Id==int(EServicePanel::Extras) && !P.bUtilities) Fx.focus=S::Pick+Fx.repair;
        if (Id==S::Robots) Fx.focus=S::Pick+P.CollectorIndex;
        if (Id==int(EServicePanel::Foundry) && Fx.details && !C.find(Fx.focus).w)
            Fx.focus=S::CloseModule;
    }
    const int Target = Fx.keyboard ? Fx.focus : Fx.hover;
    auto Dest=C.find(Target);
    if (Id!=S::Settings && Dest.x>=264. && Dest.y>=94.) Dest.x+=Entry.slide();
    Fx.glow.point(Dest,Now,Still);
    K.Box({0,0,Canvas->SizeX/Scale,Canvas->SizeY/Scale},K.Hex(0x091015));
    if (auto* Bay = ConsoleArt.FindRef(TEXT("bay")).Get())
    {
        const float U = 1656.f*941/(986.f*1672);
        DrawTexture(Bay,264*Scale,94*Scale,1656*Scale,986*Scale,(1-U)*.5f,0,U,1,FLinearColor::White,BLEND_Opaque);
    }
    if (!Home && !Yard) K.Box({264,94,1656,986},K.Hex(0x000000,.89f));
    for (int I=0;I<100;++I)
        K.Box({264,580.+I*5,1656,5},K.Hex(0x070c10,.008f*I));
    K.Box({0,0,1920,94},K.Header);
    K.Box({0,92,1920,2},K.LineColor);
    const double Logo=K.Text(TEXT("DORBIT"),50,46,K.Ink,62,0,5,245,true);
    K.Box({48,89,Logo+2,5},K.Amber);
    K.Text(TEXT("\\"),75+Logo,46,K.Amber,34,0,0,0,true);
    K.Text(P.FirstFlight.Stage==FFirstFlight::EStage::Flying ? TEXT("STATION") : TEXT("PREFLIGHT"),
        114+Logo,46,K.Ink,26,0,5,0,true);
    if (Fx.wallet.since < 0 || Initial) Fx.wallet={double(V.credits),double(V.credits),Now};
    Fx.wallet.set(V.credits,Now,.55,Still);
    const auto Balance=K.Credits(FMath::RoundToDouble(Fx.wallet.at(Now,.55,Still)));
    const double WalletWidth=FMath::Min(348.,96.+Balance.Len()*14.);
    K.Plate({1896-WalletWidth,15,WalletWidth,62},K.Field,K.LineColor);
    K.Box({1896-WalletWidth,15,3,62},K.LineColor);
    K.Image(TEXT("wallet"),{1920-WalletWidth,35,22,22},K.Amber);
    K.Text(Balance,1873,46,K.Amber,33,1,0,WalletWidth-78,true);
    FString Notice;
    const double Real=FPlatformTime::Seconds();
    if (P.bSaveError) Notice=TEXT("Guest save failed. Progress may be lost. Check the save folder.");
    else if (!M.Notice.IsEmpty() && M.Visible()) Notice=M.Notice;
    else if (V.rescue) Notice=FString::Printf(TEXT("Rescue in %d s"),(V.rescue+59)/60);
    else if (P.Action || P.Weapon) Notice=TEXT("Waiting for station");
    else if (Real<P.TradeNoticeUntil) Notice=TradeMessage(V.trade.result);
    else if (Real<P.PayoutUntil) Notice=P.HuntReceipt;
    else if (Real<P.DeliveryUntil) Notice=FString::Printf(TEXT("Foundry delivery to %s    +%u"),
        UTF8_TO_TCHAR(DorbitFlight::ShipCatalog[P.DeliveryModel].name),P.DeliveredUnits);
    else if (V.handled && Real<P.MessageUntil) Notice=StationReply(P);
    K.Text(Notice,620,46,K.Amber,21,0,0,820);
    if (!P.Link && !P.GuestWarning.IsEmpty()) K.Text(P.GuestWarning,620,72,K.Loss,19,0,0,820);
    K.Box({0,94,264,986},K.Rail);
    K.Box({263,94,1,986},K.LineColor);
    for (auto& Row : S::Rail)
        if (Row.id==Group)
        {
            if (Fx.rail.since < 0) Fx.rail={double(Row.y),double(Row.y),Now};
            Fx.rail.set(Row.y,Now,.18,Still);
        }
    if (Fx.rail.target>0)
    {
        const double Y=Fx.rail.at(Now,.18,Still);
        K.Box({0,Y,4,56},K.Amber);
        for (int I=0;I<65;++I) K.Box({4.+I*4,Y,4,56},K.Amber.CopyWithNewOpacity(.24-.22*I/64.));
    }
    K.Text(TEXT("SHIP"),41,124,K.Muted,19,0,4);
    K.Text(TEXT("INDUSTRY"),41,389,K.Muted,19,0,4);
    K.Text(TEXT("OPERATIONS"),41,597,K.Muted,19,0,4);
    K.Text(TEXT("SYSTEM"),41,861,K.Muted,19,0,4);
    if (C.find(S::Reset).w) K.Text(TEXT("RESET GUEST"),76,1010,K.Muted,19,0,1.5);
    for (const auto& Row : S::Rail)
    {
        const bool Active=Row.id==Group, Exit=Row.id==S::Quit;
        const double Y=Row.y+S::railButton(Row).h*.5, N=Exit ? 22. : 31.;
        K.Image(UTF8_TO_TCHAR(Row.icon),{57-N*.5,Y-N*.5,N,N},Active ? K.Amber : K.Muted);
        K.Text(P.Link && Row.id==S::Connection ? TEXT("DISCONNECT") : UTF8_TO_TCHAR(Row.text),Exit ? 76 : 99,Y,Active || Row.id==Target ? K.Ink : K.Hex(0xb4c1cc),
            Exit ? 19 : 22,0,1.5,Exit ? 168 : 151,Active || Row.id==Target || Home);
        K.Box({0,Y+27,263,1},K.Hex(0x172229));
    }
    K.Shift=Entry.slide();
    K.Opacity=Entry.fade();
    if (Id==S::Settings) DrawFlightMenu(P);
    else if (Id==S::Partner) DrawTrade(P,Scale);
    else if (Modal) DrawConnection(P,K);
    else if (Home) DrawOverview(P,K);
    else
    {
        if (Yard) DrawShipyard(P,K);
        else if (Fitting) DrawFitting(P,K);
        else if (Id==int(EServicePanel::Foundry)) DrawFoundry(P,K);
        else if (Id==S::Forecast) DrawForecast(P,K);
        else if (Id==S::Robots) DrawRobots(P,K);
        else if (Id==int(EServicePanel::Cargo)) DrawCargo(P,K);
        else if (Id==int(EServicePanel::Boosts)) DrawBoosts(P,K);
        else if (Id==int(EServicePanel::Armory)) DrawArmory(P,K);
        else if (Id==int(EServicePanel::Extras)) DrawExtras(P,K);
        else if (Id==int(EServicePanel::Engineering)) DrawEngineering(P,K);
        else if (Id==int(EServicePanel::Research)) DrawResearch(P,K);
        else if (Id==int(EServicePanel::Shipping)) DrawShipping(P,K);
        else
        {
            DrawStationTables(&P,K);
            const auto Layout=P.ServiceLayout();
            const auto Offer=P.ServiceOffer();
            K.Section(TEXT("ACTIONS"),1658,176,1882);
            for (int I=0;I<Layout.count;++I)
            {
                const auto& B=Layout.buttons[I];
                if (B.kind!=S::UI::Kind::Command) continue;
                FString Label=UTF8_TO_TCHAR(B.text);
                if (P.ServicePointer.confirmed(I,Offer,Real)) Label=TEXT("Confirm  /  ")+Label;
                K.Button(C.find(S::ServiceBase+I),Label,false,B.key!=S::UI::Key::None && !P.Action && !P.Weapon);
            }
            K.Text(Pad.bActive ? FString::Printf(TEXT("A   Order %d      LT RT   Number      LB RB   Page      L3   Shift      View   Dock / launch      LB + RB   Focus"),Pad.Digit) :
                FString(TEXT("Tab    Next service         Shift + Tab    Focus controls         Enter    Dock / launch")),312,1050,K.Muted,19);
        }
        const auto Tab = [&](int TargetId,const TCHAR* Caption,bool Active)
        {
            const auto R=C.find(TargetId);
            if (!R.w) return;
            if (Active) K.Box(R,K.Amber.CopyWithNewOpacity(.1f));
            K.Box({R.x,R.y+R.h-3,R.w,Active ? 3. : 2.},Active ? K.Amber : K.LineColor);
            K.Text(Caption,R.x+R.w*.5,R.y+R.h*.5,Active ? K.Amber : K.Muted,20,.5,3,R.w-12);
        };
        for (auto Panel : {EServicePanel::Lasers,EServicePanel::Generators,EServicePanel::Extras,
            EServicePanel::Engineering,EServicePanel::Shipping,EServicePanel::Cargo,EServicePanel::Boosts})
        {
            const TCHAR* Captions[] = {TEXT(""),TEXT(""),TEXT(""),TEXT(""),TEXT("EXTRAS"),TEXT("GENERATORS"),
                TEXT("LASERS"),TEXT("SHIPPING"),TEXT("CARGO"),TEXT("BOOSTS"),TEXT(""),TEXT(""),TEXT(""),TEXT(""),
                TEXT(""),TEXT(""),TEXT("ENGINEERING")};
            Tab(200+int(Panel),Captions[int(Panel)],Id==int(Panel));
        }
        Tab(S::Modules,TEXT("STATION"),Id==int(EServicePanel::Foundry));
        Tab(S::Robots,TEXT("ROBOTS"),Id==S::Robots);
        Tab(S::Forecast,TEXT("FORECAST"),Id==S::Forecast);
        K.Hint(C.find(S::Back),Pad.bActive ? TEXT("B") : TEXT("ESC"),TEXT("BACK"));
    }
    K.Opacity=1;
    K.Shift=0;
    const double Sweep=Entry.sweep();
    if (Sweep<1)
    {
        const double Trail=FMath::Min(26.,986*Sweep);
        K.Box({264,94+986*Sweep-Trail,1656,Trail},K.Amber.CopyWithNewOpacity(.035*(1-Sweep)));
        K.Box({264,94+986*Sweep,1656,1},K.Amber.CopyWithNewOpacity(.45*(1-Sweep)));
    }
    K.Focus();
}
