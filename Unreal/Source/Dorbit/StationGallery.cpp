#include "FlightSector.h"

#if WITH_EDITOR
#include "FlightPilot.h"
#include "HangarBay.h"
#include "PilotAccount.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/App.h"
#include "UnrealClient.h"
#include "DynamicRHI.h"
#include "TextureResource.h"

void AFlightSector::CheckMenuGallery(uint64 Run)
{
    using Page=FFlightLaunch::EPage;
    using Panel=EServicePanel;
    namespace S=Station;
    auto* PC=GetWorld()->GetFirstPlayerController();
    auto* Pilot=PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    if (TimeInFlight>45.f) return FailProbe(TEXT("Station console timeout"));
    if (!Pilot || TimeInFlight<1.f) return;
    auto& P=*Pilot;
    if (!Run || !FApp::IsUnattended() || !FParse::Param(FCommandLine::Get(),TEXT("RenderOffscreen")) ||
        !bAssetsReady || P.Link || P.Joining || P.GuestSave || !P.MainMenu.bProbe || !P.Menu.Path.IsEmpty() ||
        !P.Deck.Path.IsEmpty() || !PC->GetHUD()) return FailProbe(TEXT("Unattended offline console required"));
    int W,H;
    PC->GetViewportSize(W,H);
    if ((W!=1920 && W!=1280 && W!=2560) || H*16!=W*9) return FailProbe(TEXT("Console viewport"));
    // A real account, with no store attached. Never tick or persist the staged simulation.
    if (!JourneyTick++)
    {
        if (P.Solo || P.Guest) return FailProbe(TEXT("Unexpected guest"));
        P.SetActorTickEnabled(false);
        P.Console.wallet={3482650.,3482650.,0.};
        P.Guest=MakeShared<DorbitFlight::PilotAccount>();
        auto& Profile=P.Guest->profile;
        Profile.credits=3482650;
        Profile.revision=12;
        Profile.yard.owned|=1;
        Profile.owned=Profile.fitted=3;
        Profile.bay.slots={1,1,1,0};
        Profile.bay.owned[2]=1;
        Profile.generators.owned[1]=1;
        P.ResetFlight();
        P.FirstFlight.Stage=FFirstFlight::EStage::Ready;
        P.Drive.Ship.docked=1;
        P.LaserIndex=P.LaserSlot=3;
        P.GeneratorIndex=1;
        P.SlotIndex=2;
    }
    const auto& V=P.Combat.View;
    static const TCHAR* Names[]={TEXT("Overview"),TEXT("Shipyard"),TEXT("Lasers"),TEXT("Generators")};
    static const TCHAR* Modes[]={TEXT("Hover"),TEXT("Focus"),TEXT("Disabled")};
    static const TCHAR* Pages[]={TEXT("Services"),TEXT("Armory"),TEXT("Foundry"),TEXT("Robots"),TEXT("Forecast"),
        TEXT("Research"),TEXT("Extras"),TEXT("Shipping"),TEXT("Cargo"),TEXT("Boosts"),TEXT("Campaign"),TEXT("RollCall"),
        TEXT("Hunts"),TEXT("Galaxy"),TEXT("Engineering"),TEXT("Settings"),TEXT("Connection"),TEXT("Quit"),TEXT("Reset")};
    constexpr int Ids[]={int(Panel::Services),int(Panel::Armory),int(Panel::Foundry),S::Robots,S::Forecast,
        int(Panel::Research),int(Panel::Extras),int(Panel::Shipping),int(Panel::Cargo),int(Panel::Boosts),int(Panel::Journal),
        int(Panel::RollCall),int(Panel::Hunts),int(Panel::Galaxy),int(Panel::Engineering),S::Settings,S::Connection,S::Quit,S::Reset};
    static_assert(UE_ARRAY_COUNT(Pages)==UE_ARRAY_COUNT(Ids));
    constexpr int Main[]={S::Overview,int(Panel::Shipyard),int(Panel::Lasers),int(Panel::Generators)};
    constexpr int HullFirst=12+UE_ARRAY_COUNT(Pages);
    constexpr int HintFirst=HullFirst+DorbitFlight::ShipCatalog.size();
    constexpr int Stills=HintFirst+2;
    const int Shot=MenuStep;
    // Continue the same isolated fitting page after the regular console pass.
    // Vary only the displayed model, never the pilot's stored fleet or loadout.
    constexpr int BayStart=Stills+30, Turn=24, BayCount=Turn+30;
    const int Displayed=Shot-BayStart-(MotionTick==0 ? 1 : 0);
    const uint32 Previous=Displayed>=0 && Displayed<12 ? uint32(Displayed) : DorbitFlight::Waymark;
    if (!P.Solo || !P.Guest || V.credits!=3482650 || V.lasers!=3 ||
        V.yard.active!=Previous || V.bay.owned[2]!=1 || V.revision!=12)
        return FailProbe(TEXT("Gallery account"));
    if (W==1920 && Shot>=BayStart && Shot<BayStart+BayCount)
    {
        const int Bay=Shot-BayStart;
        const int Tick=MotionTick++;
        auto& Fx=P.Console;
        Fx.shot=Shot;
        Fx.now=JourneyTick/60.;
        Fx.hover=-1;
        if (!Bay && !Tick)
        {
            P.bStation=false;
            P.OpenConsolePanel(int(Panel::Lasers));
            P.LaserSlot=0;
        }
        const uint32 Model=Bay<12 ? uint32(Bay) : DorbitFlight::Waymark;
        P.Combat.View.yard.active=Model;
        P.Deck.Quality=Bay==22 ? 0 : -1;
        P.Menu.bReducedMotion=Bay==23;
        if (Bay>=12)
        {
            P.ViewerYaw=140.+(Bay<20 ? (Bay-12)*45. : Bay>=Turn ? (Bay-Turn)*.10 : 0.);
            P.ViewerPitch=Bay==20 ? -10. : FHangarBay::RestPitch(Model);
            const double Zoom=Bay==20 ? 2.1 : Bay==21 ? .65 : 1.;
            Fx.zoom={Zoom,Zoom,Fx.now};
        }
        P.UpdateShipViewer(*PC);
        if (Bay<12 && !Tick)
        {
            // Capture the switch itself as well as the settled pose below.
            if (!P.ViewerPaint || P.ViewerPaint->GetNumResidentMips()!=P.ViewerPaint->GetNumMips() ||
                FScreenshotRequest::IsScreenshotRequested()) return FailProbe(TEXT("First hangar paint frame"));
            const FString First=FString::Printf(TEXT("Console-%llu/Switch/Hull-%02d.png"),Run,Bay);
            FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/First),false,false);
        }
        if (Tick<(Bay>Turn ? 1 : 16)) return;
        if (!P.Hangar || P.ViewerModel!=Model || !P.ViewerImage || FScreenshotRequest::IsScreenshotRequested())
            return FailProbe(TEXT("Hangar capture state"));
        const FString Name=Bay<12 ? FString::Printf(TEXT("Hull-%02d"),Bay) :
            Bay<20 ? FString::Printf(TEXT("Orbit-%03d"),(Bay-12)*45) :
            Bay==20 ? TEXT("Near") : Bay==21 ? TEXT("Far") : Bay==22 ? TEXT("Low") :
            Bay==23 ? TEXT("Reduced") : FString::Printf(TEXT("Turn-%03d"),Bay-Turn);
        const FString File=FString::Printf(TEXT("Console-%llu/1920/%s.png"),Run,*Name);
        FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/File),false,false);
        ++MenuStep;
        MotionTick=0;
        return;
    }
    if (Shot==(W==1920 ? BayStart+BayCount : 4))
    {
        if (FScreenshotRequest::IsScreenshotRequested()) return;
        if (W==1920)
        {
            // Alternating uncaptured runs, identical pose sequence and HUD.
            // Exclude warmup, shadow setup and delayed readbacks at each switch.
            constexpr int Period=90;
            const int Tick=MotionTick++, Block=Tick/Period, Phase=Tick%Period;
            if (Block<4)
            {
                P.Console.now=JourneyTick/60.;
                P.bGalleryBareHull=(Block%2)==0;
                P.ViewerYaw=140.+.05*Phase;
                P.UpdateShipViewer(*PC);
                if (Phase>=30)
                    UE_LOG(LogTemp,Display,TEXT("DORBIT_BAY_GPU block=%d ms=%.4f"),Block,
                        FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
                return;
            }
            if (CheckConsoleViewport(P,*PC,Run,Tick-4*Period)) return;
        }
        UE_LOG(LogTemp,Display,TEXT("DORBIT_CONSOLE_OK run=%llu width=%d shots=%d"),Run,W,Shot);
        bMenuCheck=false;
        FPlatformMisc::RequestExit(false);
        return;
    }
    const bool Film=Shot>=Stills;
    const int Frame=Shot-Stills;
    const bool Hull=Shot>=HullFirst && Shot<HintFirst;
    const bool ShipHint=Shot>=HintFirst && Shot<Stills;
    const int Id=Film ? Frame<14 ? S::Overview : int(Panel::Shipyard) :
        Hull ? int(Panel::Shipyard) : ShipHint ? Main[Shot-HintFirst] : Shot<12 ? Main[Shot%4] : Ids[Shot-12];
    auto& Fx=P.Console;
    const int Tick=MotionTick++;
    Fx.shot=Shot;
    Fx.now=JourneyTick/60.;
    if (!Tick && (!Film || !Frame || Frame==14))
    {
        P.bStation=P.Menu.bOpen=false;
        P.MainMenu.Open(Page::Closed);
        P.Combat.View.rescue=Shot==8 ? 180 : 0;
        P.ShipIndex=Hull ? Shot-HullFirst : Shot==9 ? 8 : 6;
        P.LaserIndex=Shot==10 ? 4 : 3;
        P.GeneratorIndex=Shot==11 ? 4 : 1;
        if (Id==S::Settings) P.Menu.bOpen=true;
        else if (Id==S::Connection) P.MainMenu.Open(Page::Address,2);
        else if (Id==S::Quit) P.MainMenu.Open(Page::Quit);
        else if (Id==S::Reset) P.MainMenu.Open(Page::ConfirmReset);
        else if (Id!=S::Overview) P.OpenConsolePanel(Id);
        if (P.ConsolePage()!=Id) return FailProbe(TEXT("Wrong console page"));
    }
    Fx.keyboard=Shot>=4 && Shot<8;
    Fx.hover=Film ? Frame<4 ? S::Overview : Frame<10 ? int(Panel::Lasers) : Frame<22 ?
        int(Panel::Shipyard) : int(Panel::Foundry) : Shot==0 ? int(Panel::Lasers) : Shot==1 ?
        int(Panel::Foundry) : Shot<4 ? int(Panel::Armory) : -1;
    // A rail hover and a ship tooltip must never be staged simultaneously.
    const auto Box=P.ConsoleControls().find(Fx.hover);
    Fx.mouseX=ShipHint ? (Id==S::Overview ? 1175 : 817) : Box.w ? Box.x+Box.w*.5 : -1.;
    Fx.mouseY=ShipHint ? (Id==S::Overview ? 553 : 477) : Box.w ? Box.y+Box.h*.5 : -1.;
    if (Fx.hover>=0 && P.ConsoleControls().hit(Fx.mouseX,Fx.mouseY)!=Fx.hover)
        return FailProbe(TEXT("Inconsistent console pointer"));
    Fx.focus=S::Start;
    if (Fx.keyboard && P.bStation)
    {
        const auto Layout=P.ServiceLayout();
        const auto Offer=P.ServiceOffer();
        for (int I=0;I<Layout.count;++I)
            if (Layout.buttons[I].kind==S::UI::Kind::Select && Layout.buttons[I].index==int(Offer[6]))
                Fx.focus=S::ServiceBase+I;
    }
    P.UpdateShipViewer(*PC);
    const int Settle=Film && Frame ? 1 : 21;
    if (Tick<Settle) return;
    if (FScreenshotRequest::IsScreenshotRequested() || (S::viewport(Id).w && (!P.ViewerImage || P.ViewerPage!=Id)) ||
        (Fx.keyboard && !P.ConsoleControls().find(Fx.focus).w)) return FailProbe(TEXT("Console capture state"));
    if (!Film && S::viewport(Id).w)
    {
        if (!P.ViewerPaint) return FailProbe(TEXT("Missing hull paint"));
        const int Mips=P.ViewerPaint->GetNumMips();
        if (P.ViewerPaintMips!=Mips && Tick<120) return;
        UE_LOG(LogTemp,Display,TEXT("DORBIT_PAINT %s %d/%d"),*P.ViewerPaint->GetName(),P.ViewerPaintMips,Mips);
        if (P.ViewerPaintMips!=Mips) return FailProbe(TEXT("Hull paint did not stream"));
        // SceneColorHDR stores inverse opacity. Reject an empty first capture
        // even when a mesh and render target were successfully allocated.
        TArray<FColor> Centre;
        auto* Resource=P.ViewerImage->GameThread_GetRenderTargetResource();
        if (!Resource || !Resource->ReadPixels(Centre,FReadSurfaceDataFlags(),FIntRect(340,220,800,540)) ||
            !Centre.ContainsByPredicate([](FColor Sample){ return Sample.A<64 && (Sample.R>16 || Sample.G>16 || Sample.B>16); }))
            return FailProbe(TEXT("Empty console hull capture"));
    }
    const FString Name=Film ? FString::Printf(TEXT("Frame-%03d"),Frame) :
        Hull ? FString(TEXT("Hull-"))+UTF8_TO_TCHAR(DorbitFlight::ShipCatalog[P.ShipIndex].name) :
        ShipHint ? FString(Names[Shot-HintFirst])+TEXT("-ShipHint") : Shot<12 ?
        FString::Printf(TEXT("%s-%s"),Names[Shot%4],Modes[Shot/4]) : FString(Pages[Shot-12]);
    const FString File=FString::Printf(TEXT("Console-%llu/%d/%s.png"),Run,W,*Name);
    FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/File),false,false);
    ++MenuStep;
    MotionTick=0;
}
#endif
