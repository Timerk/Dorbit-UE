#include "FlightSector.h"

#if WITH_EDITOR
#include "FlightPilot.h"
#include "PilotAccount.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/App.h"
#include "UnrealClient.h"

static bool SeedPreviewFoundry(DorbitFlight::StationProfile& Profile)
{
    using namespace DorbitFlight;
    using namespace DorbitFlight::FoundryBalance;
    // Keep the 24-hour projection and robot expiry labels independent of wall time.
    constexpr uint32 Now = 1'700'000'040;
    auto& Lab = Profile.foundry;
    if (!Lab.advance(Now)) return false;
    Lab.stock = {1800, 3400, 2600, 145, 210, 36, 24, 8};
    return Lab.buyRobots(CinderCollector, RobotKind::Credit, 6, Profile.credits, Now) == FoundryResult::Ok &&
        Lab.buyRobots(FrostCollector, RobotKind::Advanced, 14, Profile.credits, Now) == FoundryResult::Ok &&
        Lab.buyRobots(LimeCollector, RobotKind::Credit, 15, Profile.credits, Now) == FoundryResult::Ok &&
        Lab.valid();
}

uint64 AFlightSector::MenuPreviewRun()
{
    const TCHAR* Args = FCommandLine::Get();
    uint64 Run = 0;
    FString Server;
    if (FApp::IsUnattended() && FApp::CanEverRender() && FParse::Param(Args, TEXT("RenderOffscreen")) &&
        FParse::Param(Args, TEXT("DorbitMenu")) && !FParse::Value(Args, TEXT("FlightServer="), Server))
        FParse::Value(Args, TEXT("DorbitMenuPreview="), Run);
    return Run;
}

// Layout review only. Use the normal menu and service checks for input and persistence.
void AFlightSector::TickMenuPreview()
{
    using Panel = EServicePanel;
    static const TMap<FString, Panel> Panels = {
        {TEXT("Services"), Panel::Services}, {TEXT("Shipyard"), Panel::Shipyard},
        {TEXT("Generators"), Panel::Generators}, {TEXT("Lasers"), Panel::Lasers},
        {TEXT("Armory"), Panel::Armory}, {TEXT("Foundry"), Panel::Foundry},
        {TEXT("Research"), Panel::Research}, {TEXT("Extras"), Panel::Extras},
        {TEXT("Shipping"), Panel::Shipping}, {TEXT("Cargo"), Panel::Cargo},
        {TEXT("Boosts"), Panel::Boosts}, {TEXT("Journal"), Panel::Journal},
        {TEXT("RollCall"), Panel::RollCall}, {TEXT("Hunts"), Panel::Hunts},
        {TEXT("Galaxy"), Panel::Galaxy}, {TEXT("Engineering"), Panel::Engineering},
        {TEXT("Forecast"), Panel::Foundry}, {TEXT("Collectors"), Panel::Foundry},
        {TEXT("Utilities"), Panel::Extras}
    };
    auto* PC = GetWorld()->GetFirstPlayerController();
    auto* P = PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    if (TimeInFlight > 15.f || !P || !PC->GetHUD() || P->IsActorTickEnabled() ||
        !P->MainMenu.bProbe || !P->Menu.Path.IsEmpty() || !P->Deck.Path.IsEmpty() ||
        P->GuestSave || P->Link || P->Joining || PreviewPages.IsEmpty())
    {
        UE_LOG(LogTemp, Error, TEXT("Unattended menu preview failed"));
        FPlatformMisc::RequestExit(false);
        return;
    }
    if (FScreenshotRequest::IsScreenshotRequested()) return;
    if (MenuStep == PreviewPages.Num())
    {
        UE_LOG(LogTemp, Display, TEXT("DORBIT_PREVIEW_OK run=%llu pages=%d"), PreviewRun, MenuStep);
        FPlatformMisc::RequestExit(false);
        return;
    }
    const FString& Name = PreviewPages[MenuStep];
    const Panel* Selected = Panels.Find(Name);
    if (!Selected)
    {
        UE_LOG(LogTemp, Error, TEXT("Unknown station preview page"));
        FPlatformMisc::RequestExit(false);
        return;
    }
    if (!Waiting)
    {
        if (!MenuStep)
        {
            // Populate the standard station view once from memory, without opening a guest store.
            P->Guest = MakeShared<DorbitFlight::PilotAccount>();
            P->Guest->profile.credits = 3500000;
            if (!SeedPreviewFoundry(P->Guest->profile))
            {
                UE_LOG(LogTemp, Error, TEXT("Cannot initialize the station preview foundry"));
                FPlatformMisc::RequestExit(false);
                return;
            }
            // Mirror PilotAccount::open: describe() publishes the live production state.
            P->Guest->production = P->Guest->profile.foundry;
            P->ResetFlight();
            P->Guest.Reset();
            P->MainMenu.Open(FFlightLaunch::EPage::Closed);
            P->FirstFlight.Stage = FFirstFlight::EStage::Ready;
            P->Drive.Ship.docked = 1;
            P->bStation = true;
        }
        P->Panel = *Selected;
        P->bForecast = Name == TEXT("Forecast");
        P->bCollectors = Name == TEXT("Collectors");
        P->bUtilities = Name == TEXT("Utilities");
        Waiting = MenuStep ? 4 : 30;
        return;
    }
    if (--Waiting) return;
    if (P->bForecast)
    {
        const auto* HUD = Cast<AFlightHUD>(PC->GetHUD());
        if (!HUD || !HUD->HasPreviewForecast(P->ForecastOre))
        {
            UE_LOG(LogTemp, Error, TEXT("Missing production forecast in station preview"));
            FPlatformMisc::RequestExit(false);
            return;
        }
    }
    const FString Folder = FString::Printf(TEXT("Preview-%llu"), PreviewRun);
    const FString Path = FPaths::ProjectSavedDir() / Folder / (Name + TEXT(".png"));
    FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(Path), false, false);
    ++MenuStep;
}
#endif
