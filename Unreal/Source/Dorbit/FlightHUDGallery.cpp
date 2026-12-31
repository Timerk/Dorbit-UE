#include "FlightSector.h"

#if WITH_EDITOR
#include "FlightPilot.h"
#include "SectorWorld.h"
#include "AssetCompilingManager.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "ContentStreaming.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UnrealClient.h"
#include "HAL/FileManager.h"

void AFlightSector::CheckHUDGallery()
{
    using namespace DorbitFlight;
    static constexpr const TCHAR* Shots[] = {TEXT("Calm"),TEXT("Combat"),TEXT("Critical"),TEXT("Boss"),TEXT("Hunt"),
        TEXT("Entrance"),TEXT("Rescue")};
    const bool bMotion = FParse::Param(FCommandLine::Get(),TEXT("HudMotion"));
    auto* PC = GetWorld()->GetFirstPlayerController();
    auto* Pilot = PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    auto* HUD = PC ? Cast<AFlightHUD>(PC->GetHUD()) : nullptr;
    if (TimeInFlight > 30.f) return FailProbe(TEXT("HUD gallery timeout"));
    if (!Pilot || TimeInFlight < 1.f) return;
    if (!bAssetsReady || !Pilot->Solo || Pilot->Guest || Pilot->Link || !Pilot->Menu.Path.IsEmpty() ||
        !Pilot->Deck.Path.IsEmpty() || !HUD || !HUD->bShowHUD || !PC->PlayerCameraManager)
        return FailProbe(TEXT("HUD gallery requires isolated offline pilot"));

    const int32 Tick = MotionTick++;
    HUD->GalleryShot = SmokeStep;
    HUD->GalleryFrame = Tick;
    const bool bEntrance = SmokeStep == 5 || bMotion, bRescue = SmokeStep == 6;
    const bool bCalm = SmokeStep == 0 || bEntrance || bRescue, bCritical = SmokeStep == 2, bBoss = SmokeStep == 3, bWing = SmokeStep == 4;
    auto& Combat = Pilot->Combat;
    auto& View = Combat.View;
    // Separate folder keeps the seven flight frames independently verifiable.
    // These are local presentation fixtures. No link, input dispatch or save.
    constexpr int32 FlightCount=UE_ARRAY_COUNT(Shots);
    if (SmokeStep>=FlightCount)
    {
        enum EScreen { Air, Rail, Controller, Keys, Slots, Layout, Graphics, Picker, Partners, Invite, Offers,
            Lesson, SectorMap, NetworkMap, Journal };
        static constexpr const TCHAR* Pages[]={TEXT("Flight"),TEXT("Settings"),TEXT("Controller"),TEXT("Bindings"),
            TEXT("Slots"),TEXT("Layout"),TEXT("Video"),TEXT("Picker"),TEXT("Pilots"),TEXT("Invite"),TEXT("Offers"),
            TEXT("Lesson"),TEXT("Sector"),TEXT("Network"),TEXT("Journal")};
        static constexpr const TCHAR* States[]={TEXT("Default"),TEXT("Hover"),TEXT("Focus"),TEXT("Alternate")};
        constexpr int Count=Lesson*4+UE_ARRAY_COUNT(Pages)-Lesson+1;
        const int Index=SmokeStep-FlightCount;
        if (Index==Count)
        {
            UE_LOG(LogTemp,Display,TEXT("DORBIT_FLIGHT_MENUS_OK run=%lld shots=%d"),MotionRun,Count);
            UE_LOG(LogTemp,Display,TEXT("DORBIT_HUD_OK run=%lld shots=%d"),MotionRun,FlightCount);
            bTest=false;
            UKismetSystemLibrary::QuitGame(this,PC,EQuitPreference::Quit,true);
            return;
        }
        const int AfterTabs=Index-Lesson*4;
        const int Screen=AfterTabs<0 ? Index/4 : Lesson+FMath::Max(0,AfterTabs-1);
        const int Mode=AfterTabs<0 ? Index%4 : AfterTabs==1 ? 3 : 0;
        const bool Alternate=Mode==3;
        const bool Glide=Screen==Keys && Mode==2;
        auto& P=*Pilot;
        auto& Ship=P.Drive.Ship;
        auto& Menu=P.Menu;
        auto& Deck=P.Deck;
        auto& Fx=P.Console;
        auto& Trade=View.trade;
        const double Now=GetWorld()->GetTimeSeconds();
        if (!Tick)
        {
            HUD->Feedback={};
            HUD->Feedback.bFlying=true;
            HUD->Feedback.Intro=1.2f;
            P.HullMesh->SetVisibility(true);
            View.rescue=Ship.rescue=0;
            View.pilotHull=116000;
            View.pilotShield=620;
            View.credits=287450;
            View.rounds=Alternate ? 0 : 10000;
            P.MainMenu.Page=FFlightLaunch::EPage::Closed;
            P.MainMenu.bEnabled=true;
            P.bStation=Screen==Rail;
            Ship.docked=P.bStation;
            Menu.bOpen=Screen<=Controller;
            Menu.bCanReturn=Screen==Air;
            Menu.bReducedMotion=Alternate || FParse::Param(FCommandLine::Get(),TEXT("HudReduced"));
            Menu.Row=Alternate ? FFlightMenu::Shake : Mode==2 ? FFlightMenu::MusicVolume : FFlightMenu::Sensitivity;
            Menu.Pad.bActive=FParse::Param(FCommandLine::Get(),TEXT("HudPad")) || (Alternate && Screen>=Partners);
            Menu.Pad.bSettings=Screen==Controller;
            Menu.Pad.bCapture=Alternate && Menu.Pad.bSettings;
            Menu.Pad.Row=Mode>=2 ? 5 : 0;
            Deck.bOpen=Screen>=Keys && Screen<=Graphics;
            Deck.bPicker=Screen==Picker;
            Deck.Assign=Deck.bPicker && Mode==2 ? 2 : INDEX_NONE;
            Deck.Page=Deck.bOpen ? Screen-Keys : 0;
            Deck.Row=Mode==2 && !Glide ? 4 : 0;
            Deck.bListening=Alternate && Screen==Keys;
            Deck.Hidden[FFlightDeck::Radar]=Alternate && Screen==Layout;
            Deck.bTypingCap=Alternate && Screen==Graphics;
            if (Deck.bTypingCap) { Deck.Row=FFlightDeck::CapRow; Deck.TypedCap=TEXT("2"); }
            Deck.Panels={};
            Deck.Panels.shot=Mode;
            P.FirstFlight.Showing=Screen==Lesson ? 7 : 0;
            P.FirstFlight.Practised=Screen==Lesson && Alternate ? 3 : 0;
            P.Chart.bOpen=Screen>=SectorMap;
            P.Chart.bNetwork=Screen==NetworkMap;
            P.Chart.bJournal=Screen==Journal;
            P.Trade={};
            Trade={};
            if (Screen>=Partners && Screen<=Offers)
            {
                if (Screen==Partners)
                {
                    if (!Alternate) Trade.candidates={7,19,23};
                }
                else
                {
                    Trade.partner=7;
                    Trade.seconds=84;
                    Trade.token={1,2,3,4};
                    if (Screen==Invite) Trade.invitation=Alternate;
                    else
                    {
                        Trade.joined=Trade.version=1;
                        Trade.own.credits=24000;
                        Trade.other.items={1,1,2,4};
                        Trade.confirmed=Alternate;
                    }
                }
                if (!Trade.valid(Ship.id)) return FailProbe(TEXT("Invalid offline partner fixture"));
                P.Trade.refresh(Trade);
                P.Trade.open=true;
                if (Screen==Offers && Mode==2) P.Trade.model=1;
                if (Screen==Offers && Mode==1) P.Trade.offer.credits+=500;
                if (P.Trade.canConfirm(Trade)) return FailProbe(TEXT("Unpresented trade offer"));
            }
            Fx={};
            Fx.page=P.ConsolePage();
            Fx.changed=Now-1.;
            Fx.shot=Mode;
            Fx.keyboard=Mode==2;
            if (Menu.bOpen)
            {
                Fx.focus=Station::SettingBase+(Menu.Pad.bSettings ? Menu.Pad.Row : Menu.VisibleIndex()-Menu.FirstRow());
                if (Mode==1) Fx.hover=Station::SettingBase+2;
            }
            P.RefreshChart();
            if (P.Chart.bOpen && !P.Chart.Pins.IsEmpty()) P.Chart.Focus=P.Chart.Pins[0].Key;
        }
        Fx.now=Now;
        // Observe the actual entrance, keyboard glide and press flash, then the
        // settled focus. Under Reduce motion every sample snaps immediately.
        const int Still=Glide ? 23 : 11;
        if (Glide)
        {
            if (Tick==8)
            {
                Deck.Row=4;
                if (!Menu.bReducedMotion) Deck.Panels.glow.pressed=Now;
            }
            if (Tick==1 || Tick==5 || Tick==8 || Tick==11 || Tick==15 || Tick==19)
            {
                const FString FrameFile=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/
                    FString::Printf(TEXT("FlightMenus-%lld/Motion/Focus-%02d.png"),MotionRun,Tick));
                if (Tick==1) IFileManager::Get().MakeDirectory(*FPaths::GetPath(FrameFile),true);
                FScreenshotRequest::RequestScreenshot(FrameFile,false,false);
            }
            const auto& Glow=Deck.Panels.glow;
            if (Tick==12 && (!Glow.to.w || (Glow.at(Now,Menu.bReducedMotion)==Glow.to)!=Menu.bReducedMotion))
                return FailProbe(TEXT("Cockpit focus transition"));
        }
        if (Tick<Still) return;
        const FString File=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/
            FString::Printf(TEXT("FlightMenus-%lld/Menus/%s-%s.png"),MotionRun,Pages[Screen],States[Mode]));
        if (Tick==Still)
        {
            if (!Index) IFileManager::Get().MakeDirectory(*FPaths::GetPath(File),true);
            FScreenshotRequest::RequestScreenshot(File,false,false);
        }
        if (Tick<Still+3) return;
        if (IFileManager::Get().FileSize(*File)<4096 || (Screen==Offers && P.Trade.canConfirm(Trade)!=(!Alternate && Mode!=1)))
            return FailProbe(TEXT("Flight menu capture or confirmation state"));
        MotionTick=0;
        ++SmokeStep;
        return;
    }
    if (!Tick)
    {
        if (!SmokeStep)
        {
            if (!Pilot->bTrial || !bGallery) return FailProbe(TEXT("unsaved gallery required"));
            Pilot->SetActorTickEnabled(false);
            Pilot->bTrial = bGallery = false;
            Pilot->bGalleryProbe = Pilot->bCampaign = true;
            Pilot->FirstFlight.Stage = FFirstFlight::EStage::Flying;
            ShowSector(0);
        }
        ClearCombatFX();
        ResetTargets();
        HUD->bProbeBarDrawn = false;
        HUD->Feedback = {};
        HUD->Feedback.bFlying = true;
        HUD->Feedback.Intro = 1.2f;
        Pilot->Deck.ReadoutContact = 0;
        Pilot->Deck.HudIndex = FParse::Param(FCommandLine::Get(),TEXT("Hud115")) ? 3 :
            FParse::Param(FCommandLine::Get(),TEXT("Hud130")) ? 4 : 2;
        Pilot->Deck.Explicit[FFlightDeck::Tips] = FParse::Param(FCommandLine::Get(),TEXT("HudKeys"));
        Pilot->Menu.Pad.bActive = FParse::Param(FCommandLine::Get(),TEXT("HudPad"));
        Pilot->Menu.bReducedMotion = FParse::Param(FCommandLine::Get(),TEXT("HudReduced"));
        Pilot->Menu.Vision = FParse::Param(FCommandLine::Get(),TEXT("HudVision")) ? 1 : 0;
        if (Pilot->EscortMesh) Pilot->EscortMesh->SetVisibility(false);
        Pilot->Escort.Reset();
        Pilot->Waypoint = bEntrance ? 0 : INDEX_NONE;
        Combat = {};
        View.campaign.state.step = bCalm && !bEntrance ? Campaign::index("dead_air") : Campaign::Count;
        View.rounds = 10000;
        View.rockets = StarterRockets;
        View.pilotShield = bCritical ? 120.f : bCalm ? 1000.f : 620.f;
        View.pilotHull = bCritical ? 39440.f : 116000.f;
        View.volley = bCalm ? Volley::Idle : Volley::Fired;
        const FVector Origin(-32000.,-14000.,46500.);
        const FRotator Facing(-1.,-11.,0.);
        Pilot->TourPose(Origin,Facing);
        Pilot->HullMesh->SetVisibility(!bRescue);
        auto& Ship = Pilot->Drive.Ship;
        Ship.energy = 74.f;
        View.rescue = Ship.rescue = bRescue ? 107 : 0;
        if (bRescue) View.pilotHull = View.pilotShield = 0.f;
        Ship.locked = bCalm ? 0 : 240;
        Ship.vx = 4600.f;
        SetDrive(*Pilot->HullMesh,Waymark,.42f,false);
        Combat.bAnchored = true;
        Combat.bAuto = !bCalm;
        // DressFleet builds the barrier and drone links from the assault slots.
        constexpr uint32 BossId = WorldContacts + 1;
        Combat.Focus = bBoss ? BossId : 2;
        Combat.Selected = bCalm ? 0 : Combat.Focus;
        const auto PointAt = [&](FVector Offset) { return Origin+Facing.RotateVector(Offset); };
        const auto Add = [&](uint32 Id, Species Kind, FVector Offset)
        {
            const auto Position = PointAt(Offset);
            const auto Nose = (Origin-Position).GetSafeNormal();
            auto& Unit = View.contacts[Id-1];
            Unit.id = Id;
            Unit.life = 1;
            Unit.species = Kind;
            Unit.position = Vector{Position.X,Position.Y,Position.Z};
            Unit.facing = Vector{Nose.X,Nose.Y,Nose.Z};
            const auto& Stats = ContactCatalog[uint32(Kind)];
            Unit.hull = Stats.hull*(Id == Combat.Selected ? .92f : 1.f);
            Unit.shield = Stats.shield*(Id == Combat.Selected ? .41f : 1.f);
        };
        if (bBoss)
        {
            auto& Wave = View.assault;
            Wave.phase = Assault::Phase::Fighting;
            Wave.stage = Assault::Stage::Barrier;
            Wave.wave = Wave.left = 4;
            Wave.pilots = Wave.lanes = 1;
            Wave.escorts = 3;
            for (auto& Health : Wave.integrity) Health = 100;
            Add(BossId,Species::Harbinger,{17000.,4100.,1300.});
            Add(BossId+2,Species::ShieldDrone,{13000.,-1200.,500.});
            Add(BossId+3,Species::ShieldDrone,{15600.,7400.,-2300.});
            Add(BossId+4,Species::ShieldDrone,{14900.,7900.,3200.});
        }
        else
        {
            Add(1,Species::Scout,{20700.,-2100.,400.});
            Add(2,Species::Scout,FVector(7400.,2430.,910.).GetSafeNormal()*7900.);
            View.hunts.species[0] = Species::Scout;
            View.hunt = {1,2,3,900,1};
            if (bEntrance)
            {
                View.hunts.species[1] = Species::Sentinel;
                View.hunts.species[2] = Species::Heavy;
                View.hunts.more[0] = {2,0,2,4500,2};
                View.hunts.more[1] = {3,0,1,30000,4};
            }
            if (SmokeStep == 1)
            {
                // A previously engaged Scout dies off camera. Observe its actual
                // per-contact award independently from the new lock's damage.
                Add(3,Species::Scout,{-21000.,0.,0.});
                View.contacts[2].hull = 140.f;
                View.contacts[2].shield = 0.f;
                View.contacts[1].hull += 80.f;
                View.contacts[1].shield += 134.f;
            }
        }
        ShowAssault(View,bBoss);
        for (auto& Mesh : Contacts) Mesh->SetVisibility(false);
        for (const auto& Unit : View.contacts)
            if (Unit.id) MoveTarget(Unit,{Unit.position.x,Unit.position.y,Unit.position.z},
                {Unit.facing.x,Unit.facing.y,Unit.facing.z});
        if (bWing)
        {
            Pilot->Escort = MakeUnique<OfflineWingman>();
            Pilot->EscortMesh = NewObject<UStaticMeshComponent>(Pilot);
            Pilot->EscortMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Pilot->EscortMesh->SetStaticMesh(Pilot->HullMesh->GetStaticMesh());
            Pilot->EscortMesh->RegisterComponent();
            const auto Wing = PointAt({2600.,-1800.,-300.});
            auto& Ally = Pilot->Escort->ship;
            Ally.id = OfflineWingman::Id;
            Ally.x = Wing.X;
            Ally.y = Wing.Y;
            Ally.z = Wing.Z;
            Pilot->EscortMesh->SetWorldLocationAndRotation(Wing,Facing);
        }
        Pilot->RefreshChart();
        if (bWing && !Pilot->Chart.Pins.ContainsByPredicate([](const FChartPin& Pin)
            { return Pin.Key.kind == Navigation::Kind::Pilot; })) return FailProbe(TEXT("wingman missing from radar"));
        PC->PlayerCameraManager->SetGameCameraCutThisFrame();
    }
    if (Tick == 2)
    {
        FAssetCompilingManager::Get().FinishAllCompilation();
        IStreamingManager::Get().StreamAllResources(10.f);
    }
    if (bEntrance && Tick == 12) HUD->Feedback.bFlying = false;
    const auto Destroy = [&](ContactView& Unit)
    {
        Unit.hull = Unit.shield = 0.f;
        Unit.respawn = 300;
        Unit.share = 140;
        View.credits += Unit.share;
        ++View.kills;
        Contacts[Unit.id-1]->SetVisibility(false);
        Pilot->RefreshChart();
    };
    if (SmokeStep == 1)
    {
        if (Tick == 4) Destroy(View.contacts[2]);
        if (Tick == 7) View.contacts[0].hull -= 90.f;
        if (Tick == 12) View.contacts[1].shield -= 134.f;
        if (Tick == 20) View.contacts[1].hull -= 80.f;
    }
    if (bCritical && Tick == 21)
    {
        View.pilotShield = 0.f;
        View.pilotHull = 29980.f;
    }
    if (bMotion)
    {
        if (Tick == 80)
        {
            Combat.Selected = Combat.Focus;
            Combat.bAuto = true;
            Pilot->Waypoint = INDEX_NONE;
            Pilot->Drive.Ship.locked = 240;
            View.volley = Volley::Fired;
        }
        if (Tick == 92)
        {
            View.contacts[1].shield -= 134.f;
            View.pilotShield = 620.f;
        }
        if (Tick == 100) View.contacts[1].hull -= 80.f;
        if (Tick == 115) View.contacts[1].hull -= 111.f;
        if (Tick == 148)
        {
            Destroy(View.contacts[1]);
            Combat.Selected = 0;
            Combat.bAuto = false;
            View.volley = Volley::Idle;
        }
        const int32 Frame = Tick-12;
        if (Frame >= 0 && Frame < 196 && !(Frame%2))
        {
            const FString File = FString::Printf(TEXT("HUDGallery-%lld/Frame-%03d.png"),MotionRun,Frame/2);
            FScreenshotRequest::RequestScreenshot(
                FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/File),false,false);
        }
        const auto& FX = HUD->Feedback;
        // The HUD has drawn through Tick-1. Check both edges of the transient cues.
        if ((Tick == 31 && !(FX.Intro > .30f && FX.Intro < .34f && FX.Reveal(FFlightFeedback::Ammo) == 0)) ||
            (Tick == 95 && !(FX.Hit > 0 && FX.Shield.Ghost > .99f && FX.Shield.Flash > 0)) ||
            (Tick == 104 && !(FX.Numbers[0].Loss == 214.f && FX.Next == 1)) ||
            (Tick == 114 && FX.Hit > 0) || (Tick == 118 && FX.Next != 2) ||
            (Tick == 130 && !(FX.Shield.Ghost < 1.f && FX.Shield.Ghost > .62f)) ||
            (Tick == 152 && !(FX.Confirmation > 0 && FX.Receipt.Contains(TEXT("+140 CR")))) ||
            (Tick == 187 && (FX.Confirmation > 0 || FX.Kill > 0 || FX.Shield.Ghost > .621f)))
            return FailProbe(TEXT("HUD motion timing"));
        if (Tick < 211) return;
        UE_LOG(LogTemp,Display,TEXT("DORBIT_HUD_OK run=%lld shots=98"),MotionRun);
        bTest = false;
        UKismetSystemLibrary::QuitGame(this,PC,EQuitPreference::Quit,true);
        return;
    }
    if (Tick >= 26 && !bCritical && Combat.Selected)
    {
        const auto Muzzle = Pilot->GetActorLocation()+Pilot->GetActorForwardVector()*70.;
        if (Tick == 26) FireLaser(Combat.Selected,Muzzle,TargetPosition(Combat.Selected),EFlightImpact::Shield,true,Pilot->Pulse);
        TrackLaser(Muzzle,Pilot->HullMesh->GetRightVector());
    }
    if (Tick == 30)
    {
        int32 W,H;
        PC->GetViewportSize(W,H);
        FVector2D At;
        float Radius;
        int32 ExpectedW = 1920, ExpectedH = 1080;
        FParse::Value(FCommandLine::Get(),TEXT("ResX="),ExpectedW);
        FParse::Value(FCommandLine::Get(),TEXT("ResY="),ExpectedH);
        if (W != ExpectedW || H != ExpectedH || HUD->bProbeBarDrawn == bRescue || Pilot->ShowRadar() == bRescue ||
            !Pilot->ProjectContact(*PC,Combat.Focus,At,Radius) || (bBoss && !FittingsMatch(1,3)) ||
            (bWing && !Pilot->EscortMesh->IsVisible())) return FailProbe(TEXT("HUD gallery framing or controls"));
        if (bBoss && (!Barrier || !Barrier->IsVisible() || !bBarrierHit || Shield->IsVisible()))
            return FailProbe(TEXT("HUD gallery missing Harbinger barrier hit"));
        const auto& FX = HUD->Feedback;
        if ((SmokeStep == 1 && (FX.Next != 3 || FX.Numbers[2].Loss != 214.f || FX.Toast <= 0)) ||
            (bCritical && !Pilot->Menu.bReducedMotion && (FX.Shield.Broken <= 0 || FX.Hull.Ghost < .33f)) ||
            (bEntrance && !Pilot->Menu.bReducedMotion && FX.Reveal(FFlightFeedback::Ammo) != 0))
            return FailProbe(TEXT("HUD gallery feedback"));
        const FString File = FString::Printf(TEXT("HUDGallery-%lld/%s.png"),MotionRun,Shots[SmokeStep]);
        FScreenshotRequest::RequestScreenshot(
            FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/File),false,false);
    }
    if (Tick != 33) return;
    MotionTick = 0;
    ++SmokeStep;
}
#endif
