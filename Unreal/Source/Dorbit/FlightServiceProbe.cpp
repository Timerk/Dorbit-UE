#include "FlightSector.h"

#if !UE_BUILD_SHIPPING
#include "FlightLink.h"
#include "FlightPilot.h"
#include "PilotAccount.h"
#include "Engine/World.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "InputKeyEventArgs.h"
#include "Misc/App.h"
#include "UnrealClient.h"

namespace ServiceProbe
{
// Independent landmarks in the rendered 1920 x 1080 layout. Send input
// through the viewport and player controller, never call a service handler.
struct Event
{
    int32 X, Y;
    int32 DropX = 0, DropY = 0;
    const TCHAR* Capture = nullptr;
    int32 ThenX = 0, ThenY = 0;
};

// Inspect the temporary hull, a generator replacement and the survey gate
// without spending or changing the active Waymark. Then return to Services.
constexpr Event Inspection[] = {
    {132,281}, {1410,944}, {650,480,730,518}, {718,1050},
    {1035,1050,0,0,TEXT("Hull")}, {528,1050}, {354,1050}, {326,1050}, {851,1050},
    {130,224,0,0,nullptr,625,247}, {1180,380}, {411,752},
    {354,1050}, {326,1050}, {508,1050}, {481,1050},
    {1020,246,0,0,TEXT("Swap")},
    {1710,600}, {1710,600}, {1710,600}, {1710,600}, {1710,600}, {1710,600},
    {132,165,0,0,TEXT("Plan"),500,920}
};

constexpr Event Steps[] = {
    {132,164},                         // 0 Guest
    {500,920},                         // 1 Berth services
    {132,224},                         // 2 Lasers
    {1250,414},                         // 3 Tern II
    {1169,835},                        // 4 Quantity +1
    {1200,882,0,0,TEXT("Quote")},      // 5 Buy two
    {1250,414,560,783},                 // 6 Drag to laser slot two
    {120,642,0,0,TEXT("Fitted")},      // 7 Hunts
    {450,339},                         // 8 Sentinel
    {1750,269},                        // 9 Accept
    {132,224,0,0,TEXT("Contract"),822,244},   // 10 Extras
    {1715,323},                        // 11 Utilities
    {1534,457},                         // 12 Quartermaster
    {1576,955}, {1576,955},            // 13-14 Buy and confirm
    {1152,955},                        // 15 Fit
    {641,968}, {641,968},            // 16-17 Enable and confirm
    {1747,457,0,0,TEXT("Automation")},  // 18 Regulator
    {1576,955}, {1576,955},            // 19-20 Buy and confirm
    {1152,955},                        // 21 Fit
    {121,433,0,0,nullptr,625,245},     // 22 Boosts
    {1525,522},                        // 23 Quantity +1
    {1694,639,0,0,TEXT("Preview")},    // 24 Apply Emberglass to lasers
    {1810,1051},                        // 25 Back
    {1560,941,0,0,TEXT("Berth")},       // 26 Launch
    {-1,0},                            // 27 F5 opens editor
    {864,271},                         // 28 Quickslots
    {659,605,634,890},                 // 29 Quartermaster to slot one
    {809,605,706,890},                 // 30 Regulator to slot two
    {-1,0,0,0,TEXT("Palette")},        // 31 F5 closes editor
    {613,939}, {699,939},              // 32-33 Switch both in flight
    {1372,939,0,0,TEXT("Hotbar")},     // 34 Open the live picker
    {1344,939},                        // 35 Tenth slot
    {659,98,0,0,TEXT("Picker")},       // 36 Assign Pulse I
    {1415,939}, {1344,939}, {959,323}, // 37-39 Reopen, select and clear
    {1372,939}, {809,98},              // 40-41 Direct use of unassigned Pulse II
    {-1,0}, {1051,273},                // 42-43 Reopen F5 and choose HUD layout
    {440,399},                         // 44 Reveal radar before Survey Run
    {1792,420,1742,385},               // 45 Resize by the bottom-right handle
    {1645,318,1495,390},               // 46 Drag inward
    {-1,0,0,0,TEXT("Layout")},         // 47 Close F5
    {0,0},                             // 48 Check the live result
};

bool Seed(const FString& Path)
{
    using namespace DorbitFlight;
    const FString Root = FPaths::GetPath(Path);
    if (IFileManager::Get().DirectoryExists(*Root) || !IFileManager::Get().MakeDirectory(*Root,true))
        return false;
    StationProfile Initial;
    Initial.credits = 3100000;
    Initial.cargo[FoundryBalance::Emberglass] = 5;
    return ProfileFile{TCHAR_TO_UTF8(*Path),ProfileKind::Offline}.create(Initial) == StationResult::Ok;
}
}

void AFlightSector::CheckServices()
{
    using namespace DorbitFlight;
    using Page = EServicePanel;
    using D = FFlightDeck;
    // Leave frames for the native capture, cursor movement, press, drag,
    // release, authority response and the preflight release latch.
    if (++JourneyTick < 60) return;
    const int32 Index = MenuStep, Frame = MotionTick++;
    constexpr int32 Extra = int32(UE_ARRAY_COUNT(ServiceProbe::Inspection));
    const bool bInspect = Index >= 2 && Index < 2+Extra;
    const int32 Step = Index < 2 ? Index : bInspect ? 2 : Index-Extra;
    auto* PC = GetWorld()->GetFirstPlayerController();
    auto* Pilot = PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    const auto Fail = [&](const TCHAR* Reason)
    {
        UE_LOG(LogTemp, Error, TEXT("DORBIT_SERVICES_FAIL step=%d frame=%d inspection=%d reason=%s panel=%d revision=%u result=%u"),
            Step, Frame, bInspect ? Index-2 : -1, Reason, Pilot ? int32(Pilot->Panel) : -1,
            Pilot ? Pilot->Combat.View.revision : 0u, Pilot ? Pilot->Combat.View.result : 0u);
        bMenuCheck = false;
        FPlatformMisc::RequestExit(false);
    };
    if (!Pilot || !bAssetsReady || !Pilot->MainMenu.bProbe || !Pilot->bCampaign || Pilot->Link ||
        Pilot->Joining || Pilot->bSaveError || !Pilot->Menu.Path.IsEmpty() || Pilot->Menu.Pad.bActive ||
        !FApp::IsUnattended() || !FParse::Param(FCommandLine::Get(),TEXT("RenderOffscreen")))
        return Fail(TEXT("expected unattended offline menu"));
    uint64 Run = 0;
    FString Directory;
    if (!FParse::Value(FCommandLine::Get(),TEXT("DorbitJourneyId="),Run) || !Run ||
        !FParse::Value(FCommandLine::Get(),TEXT("UserDir="),Directory) || Directory.IsEmpty() ||
        !FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()),Directory))
        return Fail(TEXT("missing isolated user directory"));
    const FString Path = FFlightLink::ProfileRoot(true) / TEXT("Automation/Menu") / LexToString(Run) / TEXT("guest.profile");
    int32 W = 0, H = 0;
    PC->GetViewportSize(W,H);
    if (!((W == 1920 && H == 1080) || (W == 1280 && H == 720))) return Fail(TEXT("viewport"));
    const auto& V = Pilot->Combat.View;
    const auto& Fit = V.utilities.hulls[Waymark];
    const auto& Deck = Pilot->Deck;
    const auto& Ship = Pilot->Drive.Ship;
    constexpr auto Ore = FoundryBalance::Emberglass;
    const auto& Laser = V.boosts.groups[LaserBoost];
    if (Step == int32(UE_ARRAY_COUNT(ServiceProbe::Steps)))
    {
        StationProfile Disk;
        if (ProfileFile{TCHAR_TO_UTF8(*Path),ProfileKind::Offline}.load(Disk) != StationResult::Ok ||
            Disk.revision != 11 || Disk.credits != 20000 || Disk.bay.owned[0] != 2 || Disk.bay.slots[1] != 2 ||
            Disk.cargo[Ore] != 3 || Disk.boosts.groups[LaserBoost].remaining != 20 ||
            !Hunts::find(Disk,Species::Sentinel) || Disk.utilities.hulls[Waymark].enabled != Utilities::Boost ||
            FScreenshotRequest::IsScreenshotRequested())
            return Fail(TEXT("save or capture"));
        UE_LOG(LogTemp, Display, TEXT("DORBIT_SERVICES_OK width=%d height=%d revision=%u credits=%u"),W,H,Disk.revision,Disk.credits);
        bMenuCheck = false;
        FPlatformMisc::RequestExit(false);
        return;
    }
    const auto& Main = bInspect ? ServiceProbe::Inspection[Index-2] : ServiceProbe::Steps[Step];
    // Rail first, then the tab on the newly opened page.
    const ServiceProbe::Event Event = Frame<10 ? Main : ServiceProbe::Event{Main.ThenX,Main.ThenY};
    if (MotionTick==(Main.ThenX ? 20 : 10)) { MotionTick=0; ++MenuStep; }
    const int32 Phase=Frame%10;
    if (Frame == 0)
    {
        if (Step && (!Pilot->CanResetGuest() || Pilot->MainMenu.Visible() || Pilot->MainMenu.bReleasing ||
            Pilot->Action || Pilot->Weapon || V.rescue || Pilot->bHideHUD || V.yard.active != Waymark))
            return Fail(TEXT("guest not ready"));
        if (Step && Step < 27 && (!Pilot->FirstFlight.InConsole() || !Ship.docked || Pilot->bStation != (Step >= 2 && Step <= 25)))
            return Fail(TEXT("berth or services"));
        if (Step >= 27 && (Pilot->FirstFlight.InConsole() || Ship.docked || Pilot->bStation ||
            Deck.bOpen != ((Step >= 28 && Step <= 31) || (Step >= 43 && Step <= 47))))
            return Fail(TEXT("launch or editor"));
        const auto Paid = [&](uint32 Revision)
        {
            return V.revision == Revision && V.result == uint32(StationResult::Ok) && V.handled == Pilot->Request;
        };
        bool bPass = false;
        if (bInspect)
        {
            if (V.revision || V.credits != 3100000 || Pilot->VisibleHull != Waymark)
                return Fail(TEXT("inspection changed pilot"));
            switch (Index-2)
            {
            case 0: bPass = Pilot->Panel == Page::Services; break;
            case 1: bPass = Pilot->Panel == Page::Shipyard && Pilot->ViewerImage && !Pilot->ViewerModel; break;
            case 2: bPass = Pilot->ViewerModel == 8 && Pilot->ShipIndex == 8; break;
            case 3: bPass = FMath::Abs(Pilot->ViewerYaw-143.)>30. && FMath::Abs(Pilot->ViewerPitch+31.)>10.; break;
            case 4: bPass = Pilot->ViewerZoom > 1.; break;
            case 5: bPass = Pilot->ViewerZoom == 1. && FMath::Abs(Pilot->ViewerYaw-143.)<3.; break;
            case 6: bPass = FMath::Abs(Pilot->ViewerYaw-128.)<4.; break;
            case 7: bPass = Pilot->ViewerModel == 9; break;
            case 8: bPass = Pilot->ViewerModel == 8; break;
            case 9: bPass = Pilot->ViewerModel == Waymark && Pilot->ShipIndex == Waymark; break;
            case 10: bPass = Pilot->Panel == Page::Generators && Pilot->ViewerImage && Pilot->ViewerModel == Waymark; break;
            case 11: case 14: bPass = Pilot->GeneratorIndex == Generators::WardII; break;
            case 12: case 16: bPass = !Pilot->SlotIndex && V.generators.slots[0] == Generators::WardI; break;
            case 13: bPass = Pilot->GeneratorIndex == Generators::WardII+1; break;
            case 15: bPass = Pilot->SlotIndex == 1; break;
            default:
                bPass = Pilot->Panel == Page::Engineering && !Engineering::sites(V.expedition.state.archive) &&
                    Pilot->Workshop.preview == (Index == 19 ? Engineering::MaxLevel : uint32(Index-19));
                break;
            }
        }
        else switch (Step)
        {
        case 0:
            bPass = Pilot->MainMenu.Page == FFlightLaunch::EPage::Home && !Pilot->Guest && !Pilot->Solo &&
                ServiceProbe::Seed(Path);
            break;
        case 1: bPass = V.revision == 0 && V.credits == 3100000 && V.hold[Ore] == 5; break;
        case 2: bPass = Pilot->Panel == Page::Services; break;
        case 3: bPass = Pilot->Panel == Page::Lasers; break;
        case 4: bPass = Pilot->LaserIndex == 1 && Pilot->EquipmentQuantity == 1; break;
        case 5:
        {
            const auto Bill = Equipment::quote(LaserCatalog[Pilot->LaserIndex].price,Pilot->EquipmentQuantity,V.credits);
            bPass = Pilot->EquipmentQuantity == 2 && Bill.affordable() && Bill.total == 80000 && Bill.remaining == 3020000;
            break;
        }
        case 6: bPass = Paid(1) && V.bay.owned[0] == 2 && V.credits == 3020000 && Pilot->EquipmentQuantity == 1; break;
        case 7: bPass = Paid(2) && Pilot->LaserSlot == 1 && V.bay.slots[1] == 2 && V.lasers == 2; break;
        case 8: bPass = Pilot->Panel == Page::Hunts; break;
        case 9: bPass = Pilot->HuntBoard.selected == 1; break;
        case 10: bPass = Paid(3) && Hunts::count(V) == 1 && Hunts::find(V,Species::Sentinel); break;
        case 11: bPass = Pilot->Panel == Page::Extras && !Pilot->bUtilities; break;
        case 12: bPass = Pilot->bUtilities; break;
        case 13: bPass = Pilot->UtilityIndex == 2; break;
        case 14: case 17: case 20:
            bPass = Pilot->ServicePointer.armed >= 0 && V.revision == (Step == 14 ? 3u : Step == 17 ? 5u : 6u);
            break;
        case 15: bPass = Paid(4) && V.utilities.owned[2] == 1 && V.credits == 1520000; break;
        case 16: bPass = Paid(5) && Fit.fitted == Utilities::Ammo && !Fit.enabled; break;
        case 18: bPass = Paid(6) && Fit.enabled == Utilities::Ammo; break;
        case 19: bPass = Pilot->UtilityIndex == 3; break;
        case 21: bPass = Paid(7) && V.utilities.owned[3] == 1 && V.credits == 20000; break;
        case 22: bPass = Paid(8) && Fit.fitted == (Utilities::Ammo | Utilities::Boost); break;
        case 23: bPass = Pilot->Panel == Page::Boosts && !Pilot->BoostIndex && Pilot->BoostAmount == 1; break;
        case 24:
            bPass = Pilot->BoostAmount == 2 && V.hold[Ore] == 5 && !Laser.remaining &&
                boostPercent(LaserBoost,Ore) == 15 && boostUnits(LaserBoost)*Pilot->BoostAmount == 20;
            break;
        case 25: bPass = Paid(9) && V.hold[Ore] == 3 && Laser.remaining == 20 && Laser.resource == Ore; break;
        case 26: case 27: bPass = V.revision == 9; break;
        case 28: bPass = Deck.Page == D::Bindings; break;
        case 29: bPass = Deck.Page == D::Shortcuts; break;
        case 30: bPass = Deck.Slots[0] == D::Quartermaster; break;
        case 31: bPass = Deck.Slots[1] == D::Regulator; break;
        case 32: bPass = !Deck.bReleasing && Pilot->FlightSlots().Num() == 9 && Fit.enabled == Utilities::Ammo; break;
        case 33: bPass = Paid(10) && !Fit.enabled && !Pilot->Combat.Selected; break;
        case 34: bPass = Paid(11) && Fit.enabled == Utilities::Boost && !Pilot->Combat.Selected; break;
        case 35: case 38: case 41:
            bPass = Deck.bPicker && Deck.Assign == INDEX_NONE && Pilot->FlightSlots().Num() == 10;
            break;
        case 36: case 39: bPass = Deck.bPicker && Deck.Assign == 9; break;
        case 37: bPass = !Deck.bPicker && Deck.Slots[9] == D::Pulse1; break;
        case 40: bPass = !Deck.bPicker && Deck.Slots[9] == D::Empty && !Pilot->Pulse; break;
        case 42: bPass = !Deck.bPicker && !Pilot->Combat.Selected && Pilot->Pulse == 1 && V.revision == 11; break;
        case 43: bPass = Deck.Page == D::Shortcuts; break;
        case 44: bPass = Deck.Page == D::Instruments && !Deck.ShouldShow(D::Radar,Deck.Introduction); break;
        case 45: bPass = Deck.Row == D::Radar && Deck.ShouldShow(D::Radar,Deck.Introduction); break;
        case 46: bPass = Deck.Percent[D::Radar] >= 80 && Deck.Percent[D::Radar] < 90; break;
        case 47: bPass = Deck.Ratio[D::Radar].X < 900 && Deck.Ratio[D::Radar].Y > 50; break;
        case 48: bPass = !Deck.bReleasing && Pilot->ShowRadar() && !Pilot->Combat.Selected && V.revision == 11; break;
        default: break;
        }
        if (!bPass) return Fail(TEXT("state"));
        if (Event.Capture)
        {
            const FString File = FString::Printf(TEXT("Services%s.png"),Event.Capture);
            FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / File),false,false);
            UE_LOG(LogTemp,Display,TEXT("DORBIT_SERVICE_SHOT %s"),Event.Capture);
        }
        return;
    }
    if (!Event.X) return;
    // At 720p the enlarged HUD puts the live slots in two rows of five.
    // Keep these landmarks independent of the hit tests, in 1080p units.
    auto Target = Event;
    if (H == 720 && Deck.HudFactor() > 1.f)
    {
        switch (Step)
        {
        case 32: Target = {725,917}; break;  // Quartermaster
        case 33: Target = {811,917}; break;  // Regulator
        case 34: case 37: case 40: Target = {1140,917}; break; // Add
        case 35: case 38: Target = {1069,1017}; break; // Slot ten
        case 45: Target = {1787,469,1724,424}; break; // Radar resize handle
        }
    }
    // The sector can tick before the controller processes the simulated
    // press. Leave the pointer at the source for a full input tick before
    // dragging and at the destination for a full tick before release.
    constexpr int32 MoveFrame = 4;
    const int32 ReleaseFrame = Event.DropX ? 6 : 4;
    if (Event.X > 0)
    {
        const bool bDrop = Event.DropX && Phase >= MoveFrame;
        const int32 X = FMath::RoundToInt((bDrop ? Target.DropX : Target.X) * W / 1920.);
        const int32 Y = FMath::RoundToInt((bDrop ? Target.DropY : Target.Y) * H / 1080.);
        if (Phase == 1 || (Phase == MoveFrame && bDrop)) PC->SetMouseLocation(X,Y);
        if (Phase == 2 || Phase == ReleaseFrame)
        {
            FVector2D Cursor;
            if (!PC->GetMousePosition(Cursor.X,Cursor.Y) || FMath::Abs(Cursor.X-X) > 3. || FMath::Abs(Cursor.Y-Y) > 3.)
                return Fail(TEXT("cursor"));
        }
    }
    if (Phase == 2 || Phase == ReleaseFrame)
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(Event.X < 0 ? EKeys::F5 : EKeys::LeftMouseButton,
            Phase == 2 ? IE_Pressed : IE_Released, Phase == 2 ? 1.f : 0.f));
}
#endif
