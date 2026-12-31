#include "FlightSector.h"

#if WITH_EDITOR
#include "FlightPilot.h"
#include "FlightViewportClient.h"
#include "DynamicRHI.h"
#include "HangarBay.h"
#include "PilotAccount.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/App.h"
#include "UnrealClient.h"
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
    auto& V=P.Combat.View;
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
    static const TCHAR* Services[]={TEXT("Foundry"),TEXT("Upgrade"),TEXT("Robots"),TEXT("Shipping"),
        TEXT("Forecast"),TEXT("Cargo"),TEXT("Boosts"),TEXT("Armory"),TEXT("Extras"),TEXT("Utilities"),
        TEXT("Engineering"),TEXT("Research"),TEXT("Hunts"),TEXT("Campaign"),TEXT("RollCall"),
        TEXT("Galaxy"),TEXT("Services")};
    constexpr int ServiceIds[]={int(Panel::Foundry),int(Panel::Foundry),S::Robots,int(Panel::Shipping),S::Forecast,
        int(Panel::Cargo),int(Panel::Boosts),int(Panel::Armory),int(Panel::Extras),int(Panel::Extras),
        int(Panel::Engineering),int(Panel::Research),int(Panel::Hunts),int(Panel::Journal),int(Panel::RollCall),
        int(Panel::Galaxy),int(Panel::Services)};
    static const TCHAR* States[]={TEXT("Hover"),TEXT("Focus"),TEXT("Disabled"),TEXT("Empty"),TEXT("Full")};
    static_assert(UE_ARRAY_COUNT(Services)==UE_ARRAY_COUNT(ServiceIds));
    int Only=-1;
    FParse::Value(FCommandLine::Get(),TEXT("DorbitPage="),Only);
    if (Only>=int(UE_ARRAY_COUNT(Services))) return FailProbe(TEXT("Gallery page"));
    // Separate unattended invocation for the staged snapshots. The bay
    // and launch checks retain their original account and time budget.
    const bool Service=FParse::Param(FCommandLine::Get(),TEXT("DorbitPages"));
    const int Shot=MenuStep;
    // Continue the same isolated fitting page after the regular console pass.
    // Vary only the displayed model, never the pilot's stored fleet or loadout.
    constexpr int BayStart=Stills+30, Turn=24, BayCount=Turn+30;
    const int Displayed=Shot-BayStart-(MotionTick==0 ? 1 : 0);
    const uint32 Previous=!Service && W==1920 && Displayed>=0 && Displayed<12 ? uint32(Displayed) : DorbitFlight::Waymark;
    if (!P.Solo || !P.Guest || P.Guest->profile.credits!=3482650 || (!Service && V.credits!=3482650) || V.lasers!=3 ||
        V.yard.active!=Previous || V.bay.owned[2]!=1 || V.revision!=12)
        return FailProbe(TEXT("Gallery account"));
    if (!Service && W==1920 && Shot>=BayStart && Shot<BayStart+BayCount)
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
    const int Count=Service ? 5*(Only>=0 ? 1 : int(UE_ARRAY_COUNT(Services))) :
        W==1920 ? BayStart+BayCount : Stills;
    if (Shot==Count)
    {
        if (FScreenshotRequest::IsScreenshotRequested()) return;
        if (!Service && W==1920)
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
    const int Group=Only>=0 ? Only : Shot/5, Mode=Service ? Shot%5 : -1;
    const bool Film=!Service && Shot>=Stills;
    const int Frame=Shot-Stills;
    const bool Hull=!Service && Shot>=HullFirst && Shot<HintFirst;
    const bool ShipHint=!Service && Shot>=HintFirst && Shot<Stills;
    const int Id=Service ? ServiceIds[Group] : Film ? Frame<14 ? S::Overview : int(Panel::Shipyard) :
        Hull ? int(Panel::Shipyard) : ShipHint ? Main[Shot-HintFirst] : Shot<12 ? Main[Shot%4] : Ids[Shot-12];
    auto& Fx=P.Console;
    const int Tick=MotionTick++;
    Fx.shot=Service ? 100+Shot : Shot;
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
        if (Service)
        {
            // Derive all variants from the same isolated account. No saves,
            // orders, timers, replication or live pilot data are involved.
            V.credits=Mode==2 ? 0 : 3482650;
            Fx.wallet={double(V.credits),double(V.credits),0.};
            auto& Lab=V.foundry;
            Lab={};
            Lab.advance(1800000000);
            Lab.advance(Lab.lastUtc+240);
            if (Mode==3)
            {
                Lab.stock={};
                for (int I=4;I<12;++I) Lab.enabled[I]=0;
                Lab.carry={};
            }
            if (Mode==4) Lab.stock=Lab.capacities();
            if (Mode==2) Lab.enabled[1]=0;
            P.ModuleIndex=0;
            Fx.details=Group==1;
            if ((Group==1 && Mode==4) || (Group==0 && Mode==1))
                Lab.finish[0]=Lab.lastUtc+90;
            P.bUtilities=Group==9;
            P.ForecastOre=Mode==1 ? 3 : 0;
            P.ForecastHour=16;
            P.ResourceIndex=0;
            P.Manifest={};
            V.shipment={};
            V.hold={};
            V.cargo=0;
            if (Id==int(Panel::Journal))
            {
                namespace Story=DorbitFlight::Campaign;
                V.campaign={};
                auto& Book=V.campaign.state;
                Book.step=Mode==0 ? 13 : Mode==3 ? 0 : Mode==4 ? 25 : 7;
                P.JournalPage=Book.step;
                if (Mode==1) V.hold[0]=V.cargo=5;
                P.Radio.Level=Mode==3 ? 0 : 90;
                V.expedition={};
                V.expedition.stages=Story::construction(Book);
                auto& Log=V.expedition.state;
                Log.archive=Log.signals=Mode==4 ? 15 : Mode==0 ? 3 : 0;
                Log.memories=Mode==4 ? 1 : 0;
                if (!V.expedition.valid(Book)) return FailProbe(TEXT("Staged journal"));
            }
            if (Id==int(Panel::RollCall))
            {
                namespace R=DorbitFlight::RollCall;
                auto& Jobs=V.jobs.state;
                Jobs={};
                P.Radio.Level=Mode==3 ? 0 : 90;
                P.JobBoard.select(Mode==0 ? R::Run : Mode==1 || Mode==4 ? R::Bells : R::Rescue);
                if (Mode!=3)
                {
                    Jobs.tracked=P.JobBoard.selected;
                    Jobs.steps[Jobs.tracked]=Mode==4 ? R::Length[Jobs.tracked] : Mode==0 ? 3 : 1;
                }
                if (Mode==4) P.JobBoard.armed=2;
                if (!Jobs.valid()) return FailProbe(TEXT("Staged jobs"));
            }
            if (Id==int(Panel::Services))
            {
                V.gate={};
                V.hunt={};
                V.hunts={};
                P.Drive.Ship.docked=Mode==1 || Mode==3 ? 0 : 1;
                V.stored=Mode==3 ? 0 : 1;
                if (Mode!=3) V.hold[0]=Mode==4 ? DorbitFlight::shipHold(V) : 14;
                V.cargo=DorbitFlight::cargoUnits(V.hold);
                V.sale=uint32(DorbitFlight::cargoValue(V.hold));
                if (Mode==4) V.hunt={1,1,2,4500,2};
            }
            if (Id==int(Panel::Galaxy))
            {
                namespace G=DorbitFlight::GalaxyGates;
                V.gate={};
                P.GateIndex=Mode==1 || Mode==3 ? 1 : Mode==2 || Mode==4 ? 2 : 0;
                auto& Stock=V.gate.progress.gates[P.GateIndex];
                if (Mode==0) Stock={14,G::SignalState::Available,0};
                if (Mode==1) Stock={24,G::SignalState::Done,0};
                if (Mode==2) Stock={4,G::SignalState::Active,3};
                if (Mode==4)
                {
                    Stock.parts=G::MaxParts;
                    V.gate.map=G::Sylith;
                    V.gate.phase=G::Phase::Fighting;
                    V.gate.builder=V.gate.pilots=1;
                    V.gate.wave=4;
                    V.gate.lives=G::Lives;
                }
                if (!V.gate.valid(0,false)) return FailProbe(TEXT("Staged gate"));
            }
            if (Id==int(Panel::Hunts))
            {
                namespace H=DorbitFlight::Hunts;
                V.hunt={};
                V.hunts={};
                P.HuntBoard.selected=Mode==1 ? 1 : Mode==2 ? 7 : Mode==3 ? 3 : Mode==4 ? 11 : 6;
                const int N=Mode==3 ? 0 : Mode==2 || Mode==4 ? 3 : 2;
                for (int I=0;I<N;++I)
                {
                    const auto& O=H::Offers[I ? I*4 : Mode==4 ? 11 : 1];
                    V.hunts.species[I]=O.species;
                    H::at(V,I)={uint32(I+1),Mode==4 && !I ? O.required : 1u,O.required,O.reward,O.research};
                }
                if (Mode==4) V.credits=DorbitFlight::ProfileLimit;
                Fx.wallet={double(V.credits),double(V.credits),0.};
                if (!H::valid(V)) return FailProbe(TEXT("Staged contracts"));
            }
            if (Id==int(Panel::Research))
            {
                V.skills={};
                V.points=Mode==3 || Mode==4 ? 0 : 14;
                P.SkillIndex=Mode==1 ? 6 : Mode==2 ? 10 : Mode==3 ? 0 : 1;
                if (Mode!=3) V.skills.levels={5,1,0,0,0,5,2,0,1,0,0};
                if (Mode==4) V.skills.levels={5,5,5,5,5,5,0,0,0,0,0};
                if (Mode==0 || Mode==1) Lab.stock=Lab.capacities();
                if (!V.skills.valid()) return FailProbe(TEXT("Invalid staged tree"));
            }
            if (Id==int(Panel::Engineering))
            {
                namespace E=DorbitFlight::Engineering;
                V.engineering={};
                if (Mode==1) P.Workshop.selected=E::key({E::modelId(false,0),V.yard.active,0});
                if (Mode==0 || Mode==4) P.Workshop.selected=E::key({4,E::Storage,0});
                if (Mode==2) P.Workshop.alternate=true;
                if (Mode==4) Lab.stock=Lab.capacities();
                if (Mode==0 || Mode==1)
                {
                    Lab.stock[DorbitFlight::FoundryBalance::Emberglass]=14;
                    Lab.stock[DorbitFlight::FoundryBalance::Jadesteel]=9;
                }
            }
            if (Id==int(Panel::Extras))
            {
                V.kit={};
                V.utilities={};
                auto& Fit=V.utilities.hulls[V.yard.active];
                P.UtilityIndex=Mode==1 ? 3 : Mode==3 ? 0 : 2;
                Fx.repair=Mode==1 ? 1 : Mode==3 ? 0 : 2;
                if (Mode!=3)
                {
                    if (P.bUtilities)
                    {
                        V.utilities.owned={1,1,2,1};
                        Fit.fitted=DorbitFlight::Utilities::Ammo;
                        if (Mode==4) Fit.fitted|=DorbitFlight::Utilities::Boost;
                        Fit.enabled=DorbitFlight::Utilities::Ammo;
                    }
                    else
                    {
                        V.kit.owned={1,1,2};
                        V.kit.model=1;
                        V.kit.controller=Mode==4;
                    }
                }
            }
            if (Id==int(Panel::Armory))
            {
                Fx.ammo=Mode==1 ? 9 : Mode==2 ? 11 : Mode==3 ? 0 : Mode==4 ? 10 : 6;
                P.Pulse=0;
                P.Kite=2;
                P.Rook=Mode==2 ? 5 : 4;
                P.Batches=Mode==3 ? 1 : 3;
                V.racks={};
                V.rounds=Mode==3 ? 0 : 10000;
                V.rockets={};
                V.capacity=V.loaded=0;
                if (Mode!=3)
                {
                    V.racks={1,1};
                    V.rockets={100,0,500,0,200,100};
                    V.capacity=Mode==4 ? 5 : 0;
                    V.launcherType=4;
                    V.loaded=V.capacity;
                }
            }
            if (Id==int(Panel::Cargo) || Id==int(Panel::Boosts))
            {
                if (Mode!=3) V.hold={92,63,45,13,12,4,3,2};
                if (Mode==4) V.hold[0]+=DorbitFlight::shipHold(V)-DorbitFlight::cargoUnits(V.hold);
                V.cargo=DorbitFlight::cargoUnits(V.hold);
                P.CargoIndex=Mode==1 ? 6 : 3;
                P.CargoAmount=Mode==2 ? 40 : 2;
                P.BoostIndex=Mode==1 ? 2 : 0;
                P.BoostAmount=Mode==2 ? 15 : 2;
                V.boosts={};
                if (Id==int(Panel::Boosts) && Mode!=3)
                {
                    V.boosts.groups[DorbitFlight::LaserBoost]={3,40,0};
                    V.boosts.groups[DorbitFlight::ShieldBoost]={4,600,0};
                }
            }
            if (Id==int(Panel::Shipping))
            {
                if (Mode!=3) P.Manifest[0]=Mode==4 ? DorbitFlight::shipHold(V) : 5;
                if (Mode==1)
                {
                    V.shipment={P.Manifest,1,Lab.lastUtc,Lab.lastUtc+DorbitFlight::Shipment::duration(5,false)};
                    V.yard.recipient=V.yard.active;
                    Lab.stock[0]-=5;
                    P.Manifest={};
                }
            }
            if (Id==S::Robots)
            {
                P.CollectorIndex=0;
                P.RobotCount=Mode==3 ? 1 : 24;
                auto& Fleet=Lab.robots[0];
                Fleet.advanced=Mode==3 ? 0 : Mode==4 ? 25 : 8;
                Fleet.credit=Mode==3 ? 0 : 1;
                Fleet.refill(Lab.lastUtc);
            }
            if (!Lab.valid()) return FailProbe(TEXT("Invalid staged foundry"));
        }
        if (P.ConsolePage()!=Id) return FailProbe(TEXT("Wrong console page"));
    }
    Fx.keyboard=Service ? Mode==1 : Shot>=4 && Shot<8;
    Fx.hover=Film ? Frame<4 ? S::Overview : Frame<10 ? int(Panel::Lasers) : Frame<22 ?
        int(Panel::Shipyard) : int(Panel::Foundry) : Shot==0 ? int(Panel::Lasers) : Shot==1 ?
        int(Panel::Foundry) : Shot<4 ? int(Panel::Armory) : -1;
    if (Service)
    {
        const auto Targets=P.ConsoleControls();
        Fx.hover=Mode==0 ? Targets.targets[Targets.count-2].id : -1;
        if (Mode==0 && Id==int(Panel::RollCall)) Fx.hover=Targets.hit(450,303);
        if (Mode==0 && Id==int(Panel::Journal)) Fx.hover=S::Pick;
        if (Mode==0 && Id==int(Panel::Services)) Fx.hover=Targets.hit(1180,412);
        if (Mode==0 && Id==int(Panel::Galaxy)) Fx.hover=Targets.hit(450,435);
        if (Mode==0 && Id==int(Panel::Hunts)) Fx.hover=Targets.hit(450,375);
        if (Mode==0 && Group==11) Fx.hover=Targets.hit(610,640);
        if (Mode==0 && Group==10) Fx.hover=Targets.hit(1530,426);
        if (Mode==0 && Group==8) Fx.hover=S::Pick+1;
        if (Mode==0 && Group==9) Fx.hover=Targets.hit(1300,454);
        if (Mode==0 && Group==7) Fx.hover=S::Pick+1;
        if (Mode==0 && Group==0) Fx.hover=Targets.hit(568,571);
        if (Mode==0 && Group==1) Fx.hover=S::CloseModule;
        if (Mode==0 && Id==int(Panel::Cargo)) Fx.hover=Targets.hit(1200,361);
        if (Mode==0 && Id==int(Panel::Boosts)) Fx.hover=Targets.hit(800,361);
        if (Mode==0 && Id==int(Panel::Shipping)) Fx.hover=Targets.hit(1300,476);
        if (Mode==0 && Id==S::Forecast) Fx.hover=S::Pick+2;
        if (Mode==0 && Id==S::Robots) Fx.hover=S::Pick+1;
    }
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
    if (Service && Fx.keyboard && Id==int(Panel::Journal)) Fx.focus=P.ConsoleControls().hit(930,788);
    if (Service && Fx.keyboard && Id==int(Panel::Services)) Fx.focus=P.ConsoleControls().hit(600,930);
    if (Service && Fx.keyboard && Group==10) Fx.focus=P.ConsoleControls().hit(1130,421);
    if (Service && Fx.keyboard && Group==8) Fx.focus=S::Pick+Fx.repair;
    if (Service && Fx.keyboard && Group==7) Fx.focus=S::Pick+Fx.ammo;
    if (Service && Fx.keyboard && Id==S::Forecast) Fx.focus=S::Hour+16;
    if (Service && Fx.keyboard && Id==S::Robots) Fx.focus=S::Pick+P.CollectorIndex;
    if (Service && Fx.keyboard && !P.ConsoleControls().find(Fx.focus).w)
        Fx.focus=P.ConsoleControls().targets[P.ConsoleControls().count-2].id;
    P.UpdateShipViewer(*PC);
    // Exclude the transition, initial texture uploads and all screenshot
    // readbacks. Use the same 30-frame warmup and 50 samples as the bay probe.
    const bool Measure=Service && W==1920 && Mode==0;
    const int Settle=Film && Frame ? 1 : Measure ? 80 : Service ? 17 : 21;
    if (Service && Tick>=10)
    {
        const auto* Client=Cast<UFlightViewportClient>(GetWorld()->GetGameViewport());
        if (!Client || Client->bDisableWorldRendering || !Client->SkippedLastView())
            return FailProbe(TEXT("Service page left the hidden world rendering"));
        if (Id==int(Panel::Extras) && !P.Hangar) return FailProbe(TEXT("Missing shared bay"));
        if (Measure && Tick>=30 && Tick<Settle)
            UE_LOG(LogTemp,Display,TEXT("DORBIT_PAGE_GPU,%s,%d,%.5f"),Services[Group],Tick,
                FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
    }
    if (Tick<Settle) return;
    if (FScreenshotRequest::IsScreenshotRequested() || (S::viewport(Id).w && (!P.ViewerImage || P.ViewerPage!=Id)) ||
        (Fx.keyboard && !P.ConsoleControls().find(Fx.focus).w)) return FailProbe(TEXT("Console capture state"));
    if (Service && Mode==0 && (Id==int(Panel::Hunts) || Id==int(Panel::Galaxy)) &&
        !CastChecked<AFlightHUD>(PC->GetHUD())->CheckSubjects()) return FailProbe(TEXT("Empty station subject"));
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
    const FString Name=Service ? FString::Printf(TEXT("%s-%s"),Services[Group],States[Mode]) : Film ? FString::Printf(TEXT("Frame-%03d"),Frame) :
        Hull ? FString(TEXT("Hull-"))+UTF8_TO_TCHAR(DorbitFlight::ShipCatalog[P.ShipIndex].name) :
        ShipHint ? FString(Names[Shot-HintFirst])+TEXT("-ShipHint") : Shot<12 ?
        FString::Printf(TEXT("%s-%s"),Names[Shot%4],Modes[Shot/4]) : FString(Pages[Shot-12]);
    const FString File=FString::Printf(TEXT("Console-%llu/%d/%s.png"),Run,W,*Name);
    FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/File),false,false);
    ++MenuStep;
    MotionTick=0;
}
#endif
