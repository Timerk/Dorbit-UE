#include "FlightPilot.h"

#include "FlightCore.h"
#include "PilotAccount.h"
#include "FlightLink.h"
#include "FlightSector.h"
#include "Camera/CameraTypes.h"
#include "CanvasItem.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "InputCoreTypes.h"

namespace
{
constexpr uint32 BoostResources[] = {DorbitFlight::FoundryBalance::Emberglass, DorbitFlight::FoundryBalance::Jadesteel,
    DorbitFlight::FoundryBalance::Sunsteel, DorbitFlight::FoundryBalance::Violetite};

struct FMapOneWaypoint
{
    const TCHAR* Name;
    FVector GodotMetres;
};

// Local metres from Sector, SectorMaps, HuntingLane, Story and ExpeditionSites.
const FMapOneWaypoint Waypoints[] = {
    {TEXT("Outpost 01"),      FVector(-38, -8, 0)},
    {TEXT("M2 Gate"),         FVector(0, 120, -900)},
    {TEXT("Frigate wreck"),   FVector(196, 18, -742)},
    {TEXT("Approach relay"),  FVector(-220, 30, 440)},
    {TEXT("Aegis Array"),     FVector(1800, 350, -1850)},
    {TEXT("Last boat out"),   FVector(-1280, 340, -1310)},
    {TEXT("Tooth 19"),        FVector(-2730, 540, 220)},
    {TEXT("Sunday service"),  FVector(-1370, -690, 2310)},
    {TEXT("Winter garden"),   FVector(1510, 880, 2050)},
};

FString ForecastTime(int Seconds)
{
    if (Seconds < 0) return TEXT("-");
    if (!Seconds) return TEXT("now");
    if (Seconds < 60) return FString::Printf(TEXT("%ds"), Seconds);
    return FString::Printf(TEXT("%dh %02dm"), Seconds / 3600, Seconds / 60 % 60);
}
}

int32 FWaymarkDrive::Steps(float Seconds)
{
    Remainder += FMath::Clamp(Seconds, 0.f, .2f);
    const int32 Count = int32(Remainder / DorbitFlight::TickSeconds);
    Remainder -= Count * DorbitFlight::TickSeconds;
    return Count;
}

AFlightPilot::AFlightPilot()
{
    PrimaryActorTick.bCanEverTick = true;
    bUseControllerRotationYaw = false;
    bUseControllerRotationPitch = false;
    bUseControllerRotationRoll = false;
    USphereComponent* Body = CreateDefaultSubobject<USphereComponent>(TEXT("Body"));
    SetRootComponent(Body);
    Body->InitSphereRadius(220.f);
    Body->SetCollisionProfileName(TEXT("Pawn"));
    Body->SetGenerateOverlapEvents(false);
    HullMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Waymark"));
    HullMesh->SetupAttachment(Body);
    HullMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

TArray<DorbitFlight::Collider> FWaymarkDrive::LoadField()
{
    // Stage the same collision file for the guest, prediction and the Linux authority.
    TArray<DorbitFlight::Collider> Shapes;
    TArray<FString> Rows;
    int32 Count = 0;
    if (!FFileHelper::LoadFileToStringArray(Rows, *(FPaths::ProjectDir() / TEXT("Server/map1.colliders"))) ||
        Rows.IsEmpty() || !FParse::Value(*Rows[0], TEXT("MapOne1 "), Count) || Count < 1 || Count != Rows.Num() - 1)
    {
        UE_LOG(LogTemp, Fatal, TEXT("Missing or invalid Map One collision field"));
    }
    for (int32 I = 1; I <= Count; ++I)
    {
        TArray<FString> Parts;
        Rows[I].ParseIntoArrayWS(Parts);
        if (Parts.Num() != 7) UE_LOG(LogTemp, Fatal, TEXT("Invalid collider %d"), I);
        auto Value = [&](int32 N) { return FCString::Atod(*Parts[N]); };
        Shapes.Add(DorbitFlight::Collider{{Value(0), Value(1), Value(2)}, {Value(3), Value(4), Value(5)}, Value(6)});
    }
    return Shapes;
}

void AFlightPilot::BeginPlay()
{
    Super::BeginPlay();
    Shapes = FWaymarkDrive::LoadField();
    FString Server;
    if (FParse::Value(FCommandLine::Get(), TEXT("FlightServer="), Server))
        Link = MakeShared<FFlightLink>(Server);
    if (FFlightLink::IsWingman()) return;
    // The editor import commandlet creates this asset after module startup.
    HullMesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Trial/Waymark.Waymark")));
    bTrial = FParse::Param(FCommandLine::Get(), TEXT("DorbitSmoke")) ||
        FParse::Param(FCommandLine::Get(), TEXT("DorbitTour"));
    if (!Link && !bTrial)
    {
        const bool bJourney = FParse::Param(FCommandLine::Get(), TEXT("DorbitJourney")) ||
            FParse::Param(FCommandLine::Get(), TEXT("DorbitReturn"));
        const FString Root = FFlightLink::ProfileRoot(bJourney) /
            (bJourney ? TEXT("Automation") : TEXT("Offline"));
        const FString Path = Root / TEXT("guest.profile");
        Guest = MakeShared<DorbitFlight::PilotAccount>();
        bSaveError = !IFileManager::Get().MakeDirectory(*Root, true) ||
            !Guest->open(TCHAR_TO_UTF8(*Path), DorbitFlight::ProfileKind::Offline);
    }
    ResetFlight();
}

void AFlightPilot::EndPlay(const EEndPlayReason::Type Reason)
{
    if (Guest && Solo && !bSaveError && !Guest->settle(Solo->fight.pilots[0], true))
    {
        UE_LOG(LogTemp, Error, TEXT("Cannot save remaining guest ammunition and boosts on exit"));
    }
    Link.Reset();
    Super::EndPlay(Reason);
}

void AFlightPilot::FindSector()
{
    if (!Sector.IsValid())
    {
        TActorIterator<AFlightSector> It(GetWorld());
        if (It && It->HasActorBegunPlay())
        {
            Sector = *It;
            AddTickPrerequisiteActor(*It);
        }
    }
}

void AFlightPilot::ResetFlight()
{
    Drive = FWaymarkDrive();
    Combat = FSentinelCombat();
    if (!Link)
    {
        Solo = MakeUnique<DorbitFlight::Encounter>();
        // The packaged journey needs a repeatable drop to fund the third
        // laser, repair, ammunition and a collector robot in one hunt.
        Solo->fight.seed(FParse::Param(FCommandLine::Get(), TEXT("DorbitJourney")) ? 5489u : FPlatformTime::Cycles());
        Solo->gallery = FParse::Param(FCommandLine::Get(), TEXT("DorbitSmoke")) ||
            FParse::Param(FCommandLine::Get(), TEXT("DorbitTour"));
        Solo->fight.bind(0, 1);
        if (Guest) Guest->equip(Solo->fight.pilots[0], true);
        Combat.View = DorbitFlight::observe(Solo->fight, 0);
        if (Guest) Guest->describe(Combat.View);
    }
    Waypoint = INDEX_NONE;
    bHideHUD = false;
    FindSector();
    TourPose(FVector::ZeroVector, FRotator::ZeroRotator);
    if (Sector.IsValid()) Sector->ResetTargets();
}

void AFlightPilot::TourPose(const FVector& Location, const FRotator& Facing)
{
    SetActorLocationAndRotation(Location, Facing, false, nullptr, ETeleportType::TeleportPhysics);
    const float Energy = Drive.Ship.energy;
    Drive = {};
    Drive.Ship.id = 1;
    Drive.Ship.life = Combat.View.life;
    Drive.Ship.energy = Energy;
    Drive.Ship.x = float(Location.X);
    Drive.Ship.y = float(Location.Y);
    Drive.Ship.z = float(Location.Z);
    Drive.Ship.yaw = float(Facing.Yaw);
    Drive.Ship.pitch = float(Facing.Pitch);
    PendingLook = FVector2D::ZeroVector;
    bInspect = false;
    OrbitYaw = 0.f;
    Combat.Selected = 0;
    Combat.Focus = 1;
    Combat.bAuto = false;
    bTrackPulse = false;
    HullMesh->SetVisibility(true);
    HullMesh->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
    VerticalFov = 65.f;
    if (Sector.IsValid())
    {
        Sector->SetDrive(HullMesh->GetComponentTransform(), 0.f, false);
    }
}

void AFlightPilot::SelectTarget(uint32 Id)
{
    FindSector();
    if (Sector.IsValid() && Id && Id <= DorbitFlight::ContactCount && !Combat.View.contacts[Id - 1].respawn)
    {
        if (Combat.Selected != Id) Combat.bAuto = false;
        Combat.Focus = Combat.Selected = Id;
    }
}

void AFlightPilot::ToggleFire()
{
    if (HasTarget())
    {
        Combat.bAuto = !Combat.bAuto;
    }
}

bool AFlightPilot::ClearSight(const FVector& Start, const FVector& End) const
{
    return !GetWorld()->LineTraceTestByChannel(Start, End, ECC_Visibility,
        FCollisionQueryParams(SCENE_QUERY_STAT(FlightSight), false, this));
}

bool AFlightPilot::ProjectContact(APlayerController& PC, uint32 Id, FVector2D& Screen, float& Radius) const
{
    // A nonzero projected radius with a failed sight test means cover, not a lost bearing.
    Radius = 0.f;
    if (!Sector.IsValid() || Combat.View.contacts[Id - 1].respawn)
    {
        return false;
    }
    int32 Width, Height;
    PC.GetViewportSize(Width, Height);
    const FVector Target = Sector->TargetPosition(Id);
    if (!PC.ProjectWorldLocationToScreen(Target, Screen, true) ||
        Screen.X < 0 || Screen.X >= Width || Screen.Y < 0 || Screen.Y >= Height)
    {
        return false;
    }
    FVector Eye;
    FRotator View;
    PC.GetPlayerViewPoint(Eye, View);
    const double Depth = FMath::Max(1.0, FVector::DotProduct(Target - Eye, View.Vector()));
    const double FocalLength = 0.5 * Height / FMath::Tan(FMath::DegreesToRadians(Lens() * 0.5f));
    const double Size = 375.0 * DorbitFlight::MapOneContacts[Id - 1].stats().scale / 1.15;
    Radius = FMath::Clamp(Size * FocalLength / Depth, 12.0, Height * 0.25);
    return ClearSight(Eye, Target);
}

void AFlightPilot::StationInput(APlayerController& PC)
{
    using namespace DorbitFlight;
    if (bTrial && !Link) return;
    if (Link && !Link->Ready()) return;
    if (PC.WasInputKeyJustPressed(EKeys::B) || PC.WasInputKeyJustPressed(EKeys::I))
    {
        bStation = !bStation;
        Panel = EServicePanel::Services;
        Combat.bAuto = false;
    }
    if (PC.WasInputKeyJustPressed(EKeys::Escape)) bStation = false;
    if (!bStation || Panel != EServicePanel::Foundry || PC.WasInputKeyJustPressed(EKeys::Tab))
        bForecast = bCollectors = false;
    if (Action || Weapon || Combat.View.rescue) return;
    if (PC.WasInputKeyJustPressed(EKeys::T)) Pulse = (Pulse + 1) % 4;
    if (PC.WasInputKeyJustPressed(EKeys::K)) Kite = (Kite + 1) % 4;
    if (PC.WasInputKeyJustPressed(EKeys::U))
    {
        Weapon = 9;
        Press = Combat.View.handledPress + 1;
        AimTarget = AimLife = 0;
        return;
    }
    if (PC.WasInputKeyJustPressed(EKeys::O))
    {
        Rook = Rook == 4 ? 5 : 4;
        Weapon = Rook + 3;
        Press = Combat.View.handledPress + 1;
        AimTarget = AimLife = 0;
        return;
    }
    if (bStation && PC.WasInputKeyJustPressed(EKeys::Tab))
    {
        Panel = EServicePanel((uint8(Panel) + 1) % uint8(EServicePanel::Count));
    }
    if (PC.WasInputKeyJustPressed(EKeys::Enter)) Action = Drive.Ship.docked ? Launch : Dock;
    else if (PC.WasInputKeyJustPressed(EKeys::R)) Action = Repair;
    else if (bStation && Panel == EServicePanel::Boosts)
    {
        const bool bShift = PC.IsInputKeyDown(EKeys::LeftShift) || PC.IsInputKeyDown(EKeys::RightShift);
        const uint32 Step = bShift ? 10 : 1;
        const uint32 Previous = BoostIndex;
        if (PC.WasInputKeyJustPressed(EKeys::Up)) BoostIndex = (BoostIndex + 3) % 4;
        if (PC.WasInputKeyJustPressed(EKeys::Down)) BoostIndex = (BoostIndex + 1) % 4;
        if (Previous != BoostIndex || PC.WasInputKeyJustPressed(EKeys::Home)) BoostAmount = 1;
        if (PC.WasInputKeyJustPressed(EKeys::Left)) BoostAmount -= FMath::Min(BoostAmount - 1, Step);
        if (PC.WasInputKeyJustPressed(EKeys::Right)) BoostAmount = FMath::Min(BoostAmount + Step, MaxRefineOrder);
        const uint32 Resource = BoostResources[BoostIndex];
        if (PC.WasInputKeyJustPressed(EKeys::End)) BoostAmount = FMath::Max(1u, Combat.View.hold[Resource]);
        const FKey Keys[] = {EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four};
        for (uint32 Group = 0; Group < BoostCount; ++Group)
        {
            if (!PC.WasInputKeyJustPressed(Keys[Group])) continue;
            const auto& Active = Combat.View.boosts.groups[Group];
            const bool bReplace = bShift && Active.remaining && Active.resource != Resource;
            Action = uint32(bReplace ? StationAction::ReplaceBoost : StationAction::ApplyBoost) + Group;
            break;
        }
    }
    else if (bStation && Panel == EServicePanel::Cargo)
    {
        const auto& Hold = Combat.View.hold;
        const bool bShift = PC.IsInputKeyDown(EKeys::LeftShift) || PC.IsInputKeyDown(EKeys::RightShift);
        const uint32 Step = bShift ? 10 : 1;
        const uint32 Previous = CargoIndex;
        if (PC.WasInputKeyJustPressed(EKeys::Up)) CargoIndex = (CargoIndex + 7) % 8;
        if (PC.WasInputKeyJustPressed(EKeys::Down)) CargoIndex = (CargoIndex + 1) % 8;
        if (Previous != CargoIndex || PC.WasInputKeyJustPressed(EKeys::Home)) CargoAmount = 1;
        if (PC.WasInputKeyJustPressed(EKeys::Left)) CargoAmount -= FMath::Min(CargoAmount - 1, Step);
        if (PC.WasInputKeyJustPressed(EKeys::Right)) CargoAmount = FMath::Min(CargoAmount + Step, MaxRefineOrder);
        if (PC.WasInputKeyJustPressed(EKeys::End))
            CargoAmount = FMath::Max(1u, bShift ? maximumRefinable(Hold, CargoIndex) : Hold[CargoIndex]);
        if (PC.WasInputKeyJustPressed(EKeys::One)) Action = uint32(StationAction::SellAmount);
        else if (PC.WasInputKeyJustPressed(EKeys::Two)) Action = uint32(StationAction::SellResource);
        else if (PC.WasInputKeyJustPressed(EKeys::Three)) Action = uint32(StationAction::Refine);
    }
    else if (bStation && Panel == EServicePanel::Shipping)
    {
        if (PC.WasInputKeyJustPressed(EKeys::Up)) ResourceIndex = (ResourceIndex + 7) % 8;
        if (PC.WasInputKeyJustPressed(EKeys::Down)) ResourceIndex = (ResourceIndex + 1) % 8;
        if (PC.WasInputKeyJustPressed(EKeys::Home)) Manifest = {};
        const bool bShift = PC.IsInputKeyDown(EKeys::LeftShift) || PC.IsInputKeyDown(EKeys::RightShift);
        const uint32 Step = bShift ? 10 : 1;
        const auto& View = Combat.View;
        auto& Amount = Manifest[ResourceIndex];
        const uint32 Used = uint32(cargoUnits(Manifest)) - Amount + uint32(View.cargo);
        const uint32 Space = View.skills.hold() - FMath::Min(Used, View.skills.hold());
        const uint32 Limit = FMath::Min(Space, View.foundry.stock[ResourceIndex]);
        if (PC.WasInputKeyJustPressed(EKeys::Left)) Amount -= FMath::Min(Amount, Step);
        if (PC.WasInputKeyJustPressed(EKeys::Right)) Amount = FMath::Min(Amount + Step, Limit);
        if (PC.WasInputKeyJustPressed(EKeys::End)) Amount = Limit;
        if (PC.WasInputKeyJustPressed(EKeys::One)) Action = uint32(StationAction::Dispatch);
        if (bShift && PC.WasInputKeyJustPressed(EKeys::Two)) Action = uint32(StationAction::Express);
        if (bShift && PC.WasInputKeyJustPressed(EKeys::Three)) Action = uint32(StationAction::FinishShipment);
    }
    else if (bStation && Panel == EServicePanel::Lasers)
    {
        if (PC.WasInputKeyJustPressed(EKeys::Up)) LaserIndex = (LaserIndex + 4) % 5;
        if (PC.WasInputKeyJustPressed(EKeys::Down)) LaserIndex = (LaserIndex + 1) % 5;
        if (PC.WasInputKeyJustPressed(EKeys::Left)) LaserSlot = (LaserSlot + 3) % 4;
        if (PC.WasInputKeyJustPressed(EKeys::Right)) LaserSlot = (LaserSlot + 1) % 4;
        if (PC.WasInputKeyJustPressed(EKeys::One))
            Action = uint32(StationAction::BuyLaser) + LaserIndex;
        if (PC.WasInputKeyJustPressed(EKeys::Two))
            Action = uint32(StationAction::FitLaser) + LaserSlot * 5 + LaserIndex;
        if (PC.WasInputKeyJustPressed(EKeys::Three))
            Action = uint32(StationAction::StoreLaser) + LaserSlot;
    }
    else if (bStation && Panel == EServicePanel::Generators)
    {
        if (PC.WasInputKeyJustPressed(EKeys::Up)) GeneratorIndex = (GeneratorIndex + 13) % 14;
        if (PC.WasInputKeyJustPressed(EKeys::Down)) GeneratorIndex = (GeneratorIndex + 1) % 14;
        if (PC.WasInputKeyJustPressed(EKeys::Left)) SlotIndex = (SlotIndex + 5) % 6;
        if (PC.WasInputKeyJustPressed(EKeys::Right)) SlotIndex = (SlotIndex + 1) % 6;
        if (PC.WasInputKeyJustPressed(EKeys::One))
            Action = uint32(StationAction::BuyGenerator) + GeneratorIndex;
        if (PC.WasInputKeyJustPressed(EKeys::Two))
            Action = uint32(StationAction::FitGenerator) + SlotIndex * 14 + GeneratorIndex;
        if (PC.WasInputKeyJustPressed(EKeys::Three))
            Action = uint32(StationAction::StoreGenerator) + SlotIndex;
    }
    else if (bStation && Panel == EServicePanel::Extras)
    {
        const auto& Kit = Combat.View.kit;
        const bool bConfirm = PC.IsInputKeyDown(EKeys::LeftShift) || PC.IsInputKeyDown(EKeys::RightShift);
        if (PC.WasInputKeyJustPressed(EKeys::One) && (bConfirm || !Kit.owned[0])) Action = uint32(StationAction::BuyMenderI);
        if (PC.WasInputKeyJustPressed(EKeys::Two) && (bConfirm || !Kit.owned[1])) Action = uint32(StationAction::BuyMenderII);
        if (PC.WasInputKeyJustPressed(EKeys::Three) && (bConfirm || !Kit.owned[2])) Action = uint32(StationAction::BuyWatchdog);
        if (PC.WasInputKeyJustPressed(EKeys::Four)) Action = uint32(StationAction::FitMenderI);
        if (PC.WasInputKeyJustPressed(EKeys::Five)) Action = uint32(StationAction::FitMenderII);
        if (PC.WasInputKeyJustPressed(EKeys::Six)) Action = uint32(StationAction::FitWatchdog);
        if (PC.WasInputKeyJustPressed(EKeys::Seven)) Action = uint32(StationAction::StoreMender);
        if (PC.WasInputKeyJustPressed(EKeys::Eight)) Action = uint32(StationAction::StoreWatchdog);
        if (PC.WasInputKeyJustPressed(EKeys::Nine))
            Action = uint32(Kit.enabled ? StationAction::DisableWatchdog : StationAction::EnableWatchdog);
    }
    else if (bStation && Panel == EServicePanel::Research)
    {
        if (PC.WasInputKeyJustPressed(EKeys::Up)) SkillIndex = (SkillIndex + 10) % 11;
        if (PC.WasInputKeyJustPressed(EKeys::Down)) SkillIndex = (SkillIndex + 1) % 11;
        if (PC.WasInputKeyJustPressed(EKeys::One)) Action = uint32(StationAction::Learn) + SkillIndex;
        if (PC.WasInputKeyJustPressed(EKeys::Two) &&
            (PC.IsInputKeyDown(EKeys::LeftShift) || PC.IsInputKeyDown(EKeys::RightShift)))
            Action = uint32(StationAction::ResetSkills);
    }
    else if (bStation && Panel == EServicePanel::Foundry)
    {
        if (!bForecast && PC.WasInputKeyJustPressed(EKeys::Seven))
        {
            bCollectors = !bCollectors;
            if (ModuleIndex >= FoundryBalance::CinderCollector && ModuleIndex <= FoundryBalance::LimeCollector)
                CollectorIndex = ModuleIndex - FoundryBalance::CinderCollector;
            RobotCount = 1;
            return;
        }
        if (!bCollectors && PC.WasInputKeyJustPressed(EKeys::Six))
        {
            bForecast = !bForecast;
            ForecastOre = uint32(FoundryForecast::resource(ModuleIndex));
            ForecastHour = FoundryForecast::Hours;
            return;
        }
        if (bForecast)
        {
            if (PC.WasInputKeyJustPressed(EKeys::Up)) ForecastOre = (ForecastOre + 7) % 8;
            if (PC.WasInputKeyJustPressed(EKeys::Down)) ForecastOre = (ForecastOre + 1) % 8;
            if (PC.WasInputKeyJustPressed(EKeys::Left) && ForecastHour) --ForecastHour;
            if (PC.WasInputKeyJustPressed(EKeys::Right) && ForecastHour < FoundryForecast::Hours) ++ForecastHour;
            return;
        }
        if (bCollectors)
        {
            if (PC.WasInputKeyJustPressed(EKeys::Up)) CollectorIndex = (CollectorIndex + 2) % 3;
            if (PC.WasInputKeyJustPressed(EKeys::Down)) CollectorIndex = (CollectorIndex + 1) % 3;
            const bool bShift = PC.IsInputKeyDown(EKeys::LeftShift) || PC.IsInputKeyDown(EKeys::RightShift);
            const uint32 Step = bShift ? 100 : 1;
            if (PC.WasInputKeyJustPressed(EKeys::Left)) RobotCount -= FMath::Min(RobotCount - 1, Step);
            if (PC.WasInputKeyJustPressed(EKeys::Right))
                RobotCount = FMath::Min(RobotCount + Step, CollectorRobots::OrderLimit);
            if (PC.WasInputKeyJustPressed(EKeys::Home)) RobotCount = 1;
            if (PC.WasInputKeyJustPressed(EKeys::End)) RobotCount = CollectorRobots::Slots;
            if (PC.WasInputKeyJustPressed(EKeys::One)) Action = uint32(StationAction::BuyCreditRobot) + CollectorIndex;
            if (PC.WasInputKeyJustPressed(EKeys::Two)) Action = uint32(StationAction::BuyAdvancedRobot) + CollectorIndex;
        }
        else
        {
            if (PC.WasInputKeyJustPressed(EKeys::Up)) ModuleIndex = (ModuleIndex + 11) % 12;
            if (PC.WasInputKeyJustPressed(EKeys::Down)) ModuleIndex = (ModuleIndex + 1) % 12;
            if (PC.WasInputKeyJustPressed(EKeys::One)) Action = uint32(StationAction::Build) + ModuleIndex;
            if (PC.WasInputKeyJustPressed(EKeys::Two)) Action = uint32(StationAction::Instant) + ModuleIndex;
            if (PC.WasInputKeyJustPressed(EKeys::Three)) Action = uint32(StationAction::Rush) + ModuleIndex;
            if (PC.WasInputKeyJustPressed(EKeys::Four)) Action = uint32(Combat.View.foundry.enabled[ModuleIndex] ?
                StationAction::Disable : StationAction::Enable) + ModuleIndex;
            if (PC.WasInputKeyJustPressed(EKeys::Five)) Action = uint32(StationAction::CancelBuild) + ModuleIndex;
        }
    }
    else if (bStation && Panel == EServicePanel::Armory)
    {
        int32 Count = int32(Batches);
        if (PC.WasInputKeyJustPressed(EKeys::Up)) ++Count;
        if (PC.WasInputKeyJustPressed(EKeys::Down)) --Count;
        if (PC.WasInputKeyJustPressed(EKeys::Right)) Count += 100;
        if (PC.WasInputKeyJustPressed(EKeys::Left)) Count -= 100;
        if (PC.WasInputKeyJustPressed(EKeys::Home)) Count = 1;
        if (PC.WasInputKeyJustPressed(EKeys::End)) Count = 10000;
        Batches = uint32(FMath::Clamp(Count, 1, 10000));
        const bool bConfirm = PC.IsInputKeyDown(EKeys::LeftShift) || PC.IsInputKeyDown(EKeys::RightShift);
        if (PC.WasInputKeyJustPressed(EKeys::One) && Pulse != 3)
            Action = Pulse == 0 ? uint32(StationAction::BuyPulse) : uint32(StationAction::BuyPulseII) + Pulse - 1;
        if (PC.WasInputKeyJustPressed(EKeys::Two)) Action = uint32(StationAction::BuyKiteI) + Kite;
        if (PC.WasInputKeyJustPressed(EKeys::Three)) Action = uint32(StationAction::BuyRookS) + Rook - 4;
        if (PC.WasInputKeyJustPressed(EKeys::Four) && (bConfirm || !Combat.View.racks[0])) Action = uint32(StationAction::BuyRackI);
        if (PC.WasInputKeyJustPressed(EKeys::Five) && (bConfirm || !Combat.View.racks[1])) Action = uint32(StationAction::BuyRackII);
        if (PC.WasInputKeyJustPressed(EKeys::Six)) Action = uint32(StationAction::FitRackI);
        if (PC.WasInputKeyJustPressed(EKeys::Seven)) Action = uint32(StationAction::FitRackII);
        if (PC.WasInputKeyJustPressed(EKeys::Eight)) Action = uint32(StationAction::StoreRack);
    }
    else if (bStation)
    {
        if (PC.WasInputKeyJustPressed(EKeys::One)) Action = uint32(StationAction::SellAll);
        if (PC.WasInputKeyJustPressed(EKeys::Two)) Action = uint32(StationAction::BuyTern);
        if (PC.WasInputKeyJustPressed(EKeys::Three)) Action = uint32(StationAction::FitTern);
        if (PC.WasInputKeyJustPressed(EKeys::Four)) Action = uint32(StationAction::BuyPulse);
        if (PC.WasInputKeyJustPressed(EKeys::Five)) Action = uint32(StationAction::AcceptHunt);
        if (PC.WasInputKeyJustPressed(EKeys::Six)) Action = uint32(StationAction::AbandonHunt);
    }
    else if (!Drive.Ship.docked && !Action)
    {
        if (PC.WasInputKeyJustPressed(EKeys::F)) Weapon = Kite + 1;
        else if (PC.WasInputKeyJustPressed(EKeys::G)) Weapon = Rook + 1;
        if (Weapon)
        {
            Press = Combat.View.handledPress + 1;
            AimTarget = Combat.Selected;
            AimLife = AimTarget ? Combat.View.contacts[AimTarget - 1].life : 0;
        }
    }
    if (!Action) return;
    Combat.bAuto = false;
    OrderedBatches = bStation && Panel == EServicePanel::Armory ? Batches : 1;
    if (collectorOrder(StationAction(Action))) OrderedBatches = RobotCount;
    Request = Combat.View.handled + 1;
    Transaction = Combat.View.revision + 1;
}

void AFlightPilot::PollInput(APlayerController& PC, float Seconds)
{
    const bool bDrag = PC.IsInputKeyDown(EKeys::RightMouseButton);
    if (MouseOwner.Get() != &PC || bSteering != bDrag)
    {
        MouseOwner = &PC;
        bSteering = bDrag;
        if (bDrag)
        {
            PC.GetMousePosition(Cursor.X, Cursor.Y);
            PC.SetShowMouseCursor(false);
            PC.SetInputMode(FInputModeGameOnly());
        }
        else
        {
            FInputModeGameAndUI Mode;
            Mode.SetHideCursorDuringCapture(false);
            Mode.SetLockMouseToViewportBehavior(EMouseLockMode::LockOnCapture);
            PC.SetInputMode(Mode);
            PC.SetShowMouseCursor(true);
            if (!Cursor.IsZero())
            {
                PC.SetMouseLocation(FMath::RoundToInt(Cursor.X), FMath::RoundToInt(Cursor.Y));
            }
        }
    }
    else if (bDrag && PC.PlayerInput)
    {
        // Raw deltas avoid applying the project's mouse-axis sensitivity a second time.
        const double DegreesPerCount = FMath::RadiansToDegrees(0.003);
        PendingLook.X += PC.PlayerInput->GetRawKeyValue(EKeys::MouseX) * DegreesPerCount;
        PendingLook.Y += PC.PlayerInput->GetRawKeyValue(EKeys::MouseY) * DegreesPerCount;
    }

    if (PC.WasInputKeyJustPressed(EKeys::H)) bHideHUD = !bHideHUD;
    if (PC.WasInputKeyJustPressed(EKeys::C))
    {
        bInspect = !bInspect;
        OrbitYaw = 28.f;
    }
    if (bDrag) bInspect = false;
    if (bInspect) OrbitYaw = FMath::Fmod(OrbitYaw + 15.f * Seconds, 360.f);
    StationInput(PC);
    if (!Link && bTrial && PC.WasInputKeyJustPressed(EKeys::R))
    {
        ResetFlight();
        return;
    }
    if (!Link && bTrial && Sector.IsValid())
    {
        static const FKey Stops[] = {EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five};
        for (int32 Index = 0; Index < int32(UE_ARRAY_COUNT(Stops)); ++Index)
        {
            if (PC.WasInputKeyJustPressed(Stops[Index]))
            {
                Sector->Visit(this, Index + 1);
                return;
            }
        }
    }
    if (PC.WasInputKeyJustPressed(EKeys::N))
    {
        Drive.CancelRoute();
        if (++Waypoint == int32(UE_ARRAY_COUNT(Waypoints))) Waypoint = INDEX_NONE;
    }
    const bool bTab = PC.WasInputKeyJustPressed(EKeys::Tab);
    const bool bClick = !bDrag && PC.WasInputKeyJustPressed(EKeys::LeftMouseButton);
    if (!bStation && !Drive.Ship.docked && (!Link || Link->Ready()) && !Combat.View.rescue)
    {
        constexpr uint32 Count = DorbitFlight::ContactCount;
        if (PC.WasInputKeyJustPressed(EKeys::Y))
        {
            // Browse even off-screen bearings, without granting a firing lock.
            Combat.Selected = 0;
            Combat.bAuto = false;
            Combat.Focus = Combat.Focus % Count + 1;
        }
        FVector2D Mouse;
        if (bTab || (bClick && PC.GetMousePosition(Mouse.X, Mouse.Y)))
        {
            uint32 Pick = 0;
            double Best = 0.;
            for (uint32 I = 0; I < Count; ++I)
            {
                const uint32 Id = ((Combat.Selected ? Combat.Selected : Combat.Focus - 1) + I) % Count + 1;
                FVector2D Screen;
                float Radius;
                if (!ProjectContact(PC, Id, Screen, Radius)) continue;
                if (bTab)
                {
                    Pick = Id;
                    break;
                }
                const double Distance = FVector2D::Distance(Mouse, Screen);
                if (Distance <= Radius && (!Pick || Distance < Best))
                {
                    Best = Distance;
                    Pick = Id;
                }
            }
            if (Pick) SelectTarget(Pick);
        }
    }
    if (!bStation && !Drive.Ship.docked && PC.WasInputKeyJustPressed(EKeys::SpaceBar)) ToggleFire();

    FRotator Facing = GetActorRotation();
    const double Limit = FMath::RadiansToDegrees(1.48);
    PendingLook.Y = FMath::Clamp(Facing.Pitch + PendingLook.Y, -Limit, Limit) - Facing.Pitch;
    const FVector2D Turn = PendingLook * (1.0 - FMath::Exp(-Seconds / 0.065));
    PendingLook -= Turn;
    Facing.Yaw += Turn.X;
    Facing.Pitch += Turn.Y;
    Facing.Roll = 0.0;
    SetActorRotation(Facing);

    const FVector Axes(
        PC.IsInputKeyDown(EKeys::W) - PC.IsInputKeyDown(EKeys::S),
        PC.IsInputKeyDown(EKeys::D) - PC.IsInputKeyDown(EKeys::A),
        PC.IsInputKeyDown(EKeys::E) - PC.IsInputKeyDown(EKeys::Q));
    const FVector Input = Axes.GetClampedToMaxSize(1.0);
    DorbitFlight::Input Command;
    Command.forward = int8(Axes.X);
    Command.right = int8(Axes.Y);
    Command.up = int8(Axes.Z);
    Command.boost = PC.IsInputKeyDown(EKeys::LeftShift) || PC.IsInputKeyDown(EKeys::RightShift);
    Command.cruise = PC.IsInputKeyDown(EKeys::V) && !Combat.bAuto;
    Command.yaw = float(FRotator::NormalizeAxis(Facing.Yaw));
    Command.pitch = float(Facing.Pitch);
    Drive.BufferEvade(PC.WasInputKeyJustPressed(EKeys::X), !Link || Link->Ready());
    if (bStation || Drive.Ship.docked)
    {
        Command.forward = Command.right = Command.up = 0;
        Command.boost = Command.cruise = 0;
        Drive.EvadeRequest = 0;
    }
    const bool bManual = !Axes.IsNearlyZero() || bDrag || Command.boost || PC.IsInputKeyDown(EKeys::V) ||
        PC.IsInputKeyDown(EKeys::X) || PC.WasInputKeyJustPressed(EKeys::Escape);
    const bool bAvailable = !bManual && !bStation && !Drive.Ship.docked && !Combat.View.rescue &&
        !Action && !bSaveError && (!Link || Link->Ready());
    if (!bAvailable) Drive.CancelRoute();
    else if (PC.WasInputKeyJustPressed(EKeys::P))
    {
        if (Drive.Navigator.enabled()) Drive.CancelRoute();
        else
        {
            if (Waypoint == INDEX_NONE) Waypoint = 0;
            const auto Stop = AFlightSector::MapPoint(Waypoints[Waypoint].GodotMetres);
            Drive.Destination = Waypoint;
            Drive.Target = {Stop.X, Stop.Y, Stop.Z};
            Drive.EvadeRequest = 0;
            Drive.Navigator.start(Drive.Ship, Waypoint, Waypoint == 0);
            PendingLook = FVector2D::ZeroVector;
            bInspect = false;
        }
    }
    const bool bGuided = Drive.Navigator.enabled();
    Fly(Command, Seconds);
    if (bGuided && (!Link || Link->Ready())) SetActorRotation(FRotator(Drive.Ship.pitch, Drive.Ship.yaw, 0.));
    const double Bank = FMath::FInterpTo(HullMesh->GetRelativeRotation().Roll, Input.Y * FMath::RadiansToDegrees(0.23), Seconds, 5.0);
    HullMesh->SetRelativeRotation(FRotator(0, 0, Bank));
    VerticalFov = FMath::FInterpTo(VerticalFov, (Drive.Ship.boost || Drive.Ship.cruising) ? 73.f : 65.f, Seconds, 3.f);
    HullMesh->SetWorldLocation(GetActorLocation() + Drive.Presentation());
    if (Sector.IsValid())
    {
        Sector->SetDrive(HullMesh->GetComponentTransform(), bGuided ? Drive.GuidedPower : Input.Size(), Drive.Ship.boost != 0);
    }
}

void AFlightPilot::Fly(DorbitFlight::Input Command, float Seconds)
{
    const DorbitFlight::Field Field{Shapes.GetData(), Shapes.Num()};
    if (bSaveError) return;
    Command.action = Action;
    Command.request = Request;
    Command.transaction = Transaction;
    Command.fire = Combat.bAuto;
    Command.life = Combat.View.life;
    Command.batches = Action ? OrderedBatches : 1;
    if (Action == uint32(DorbitFlight::StationAction::Dispatch) ||
        Action == uint32(DorbitFlight::StationAction::Express)) Command.manifest = Manifest;
    if (Action == uint32(DorbitFlight::StationAction::SellAmount) || Action == uint32(DorbitFlight::StationAction::Refine))
        Command.manifest[CargoIndex] = CargoAmount;
    if (Action == uint32(DorbitFlight::StationAction::SellResource)) Command.manifest[CargoIndex] = 1;
    if (Action >= uint32(DorbitFlight::StationAction::ApplyBoost) && Action <= uint32(DorbitFlight::StationAction::LastBoost))
        Command.manifest[BoostResources[BoostIndex]] = BoostAmount;
    Command.pulse = Pulse;
    Command.weapon = Weapon;
    Command.press = Press;
    Command.target = Combat.Selected;
    Command.encounter = HasTarget() ? Combat.View.contacts[Combat.Selected - 1].life : 0;
    Command.rocketTarget = Weapon ? AimTarget : 0;
    Command.rocketLife = Weapon ? AimLife : 0;
    if (Link)
    {
        Link->Update(*this, *HullMesh, Drive, Command, Field, Seconds);
        if (!Link->Ready())
        {
            if (Combat.bAnchored && Sector.IsValid()) Sector->ResetTargets();
            Combat = {};
            Action = Request = Transaction = Weapon = Press = 0;
            WeaponUntil = 0.;
            PayoutUntil = 0.;
            DeliveryUntil = 0.;
            bStation = false;
        }
        else if (!FFlightLink::IsWingman()) PresentCombat(Link->Encounter());
        return;
    }
    for (int32 Step = Drive.Steps(Seconds); Step > 0; --Step)
    {
        Command.evade = Drive.ConsumeEvade();
        Drive.Guide(Command, Drive.Ship, Field);
        const FVector Before = Drive.Position();
        DorbitFlight::Ship Ships[DorbitFlight::Capacity]{Drive.Ship};
        DorbitFlight::Input Inputs[DorbitFlight::Capacity]{Command};
        if (Guest && !Guest->request(Command, Ships[0], Solo->fight.pilots[0], 0))
        {
            bSaveError = true;
            return;
        }
        Solo->advance(Ships, Inputs, Field);
        if (Guest && !Guest->settle(Solo->fight.pilots[0]))
        {
            bSaveError = true;
            return;
        }
        Drive.Ship = Ships[0];
        Drive.StepDelta = Drive.Ship.life == Command.life ? Drive.Position() - Before : FVector::ZeroVector;
    }
    SetActorLocation(Drive.Position());
    auto View = DorbitFlight::observe(Solo->fight, 0);
    if (Guest) Guest->describe(View);
    PresentCombat(View);
}

void AFlightPilot::PresentCombat(const DorbitFlight::EncounterView& View)
{
    const auto Old = Combat.View;
    Combat.View = View;
    if (View.handledPress != Old.handledPress) WeaponUntil = FPlatformTime::Seconds() + 2.;
    if (Weapon && (View.handledPress >= Press || View.life != Old.life)) Weapon = 0;
    if (View.handled != Old.handled) MessageUntil = FPlatformTime::Seconds() + 3.;
    const bool bAbandoned = Action == uint32(DorbitFlight::StationAction::AbandonHunt) &&
        View.handled == Request && View.result == uint32(DorbitFlight::StationResult::Ok);
    if (Old.hunt.run && !View.hunt.run && !bAbandoned &&
        (Old.hunt.progress == Old.hunt.required || View.kills > Old.kills))
    {
        HuntReceipt = FString::Printf(TEXT("Sentinel hunt paid    +%u CR    +%u RP"), Old.hunt.reward,
            View.points > Old.points ? View.points - Old.points : 0u);
        PayoutUntil = FPlatformTime::Seconds() + 5.;
    }
    uint32 Delivered = Old.shipment.deliveredUnits(View.shipment);
    const bool bExpress = Action == uint32(DorbitFlight::StationAction::Express);
    if ((Action == uint32(DorbitFlight::StationAction::Dispatch) || bExpress) &&
        View.handled == Request && View.result == uint32(DorbitFlight::StationResult::Ok))
    {
        if (bExpress) Delivered += uint32(DorbitFlight::cargoUnits(Manifest));
        Manifest = {};
    }
    if (Delivered)
    {
        DeliveredUnits = Delivered;
        DeliveryUntil = FPlatformTime::Seconds() + 5.;
    }
    if (Action && (View.handled >= Request || View.life != Old.life)) Action = 0;
    if (View.life != Old.life)
    {
        bStation = Drive.Ship.docked != 0;
        Panel = EServicePanel::Services;
        Drive.EvadeRequest = 0;
    }
    if (HasTarget() && (View.rescue || View.life != Old.life ||
        View.contacts[Combat.Selected - 1].respawn ||
        View.contacts[Combat.Selected - 1].life != Old.contacts[Combat.Selected - 1].life))
    {
        Combat.Selected = 0;
        Combat.bAuto = false;
    }
    HullMesh->SetVisibility(!View.rescue && !Drive.Ship.docked);
    if (!Sector.IsValid()) return;

    const bool bNew = !Combat.bAnchored;
    Combat.bAnchored = true;
    // The existing effect pool displays one strike. Give the local shot
    // priority and keep its beam on the actual victim across lock changes.
    const bool bPulse = View.shots > Old.shots;
    uint32 ImpactId = bPulse ? View.shotTarget : (View.hits > Old.hits ? View.hitTarget : 0);
    for (const auto& Unit : View.contacts)
    {
        const auto& Previous = Old.contacts[Unit.id - 1];
        const FVector Target(Unit.position.x, Unit.position.y, Unit.position.z);
        const FVector End = bNew || Unit.respawn || Unit.life != Previous.life ? Target :
            FMath::VInterpTo(Sector->TargetPosition(Unit.id), Target, GetWorld()->GetDeltaSeconds(), 20.f);
        Sector->MoveTarget(Unit.id, End, FVector(Unit.facing.x, Unit.facing.y, Unit.facing.z), !Unit.respawn);
        if (!ImpactId && !Previous.respawn && Unit.respawn) ImpactId = Unit.id;
    }
    const FVector Muzzle = GetActorLocation() + Drive.Presentation() + GetActorForwardVector() * 70.;
    if (!bNew && ImpactId)
    {
        const auto& Unit = View.contacts[ImpactId - 1];
        const EFlightImpact Impact = Unit.respawn ? EFlightImpact::Destruction :
            Unit.shield > 0 ? EFlightImpact::Shield :
            Old.contacts[ImpactId - 1].shield > 0 ? EFlightImpact::ShieldBreak : EFlightImpact::Hull;
        bTrackPulse = bPulse;
        Sector->FireLaser(ImpactId, Muzzle, Sector->TargetPosition(ImpactId), Impact, bTrackPulse);
    }
    if (bTrackPulse) Sector->TrackLaser(Muzzle, HullMesh->GetRightVector());
}

void AFlightPilot::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (FFlightLink::IsWingman())
    {
        if (Link) Fly({}, DeltaSeconds);
        return;
    }
    FindSector();
    if (APlayerController* PC = Cast<APlayerController>(GetController()); PC && PC->IsLocalController())
    {
        PollInput(*PC, DeltaSeconds);
    }
}

void AFlightPilot::CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult)
{
    const FVector Origin = GetActorLocation() + Drive.Presentation();
    const FRotator Facing = GetActorRotation();
    OutResult.Rotation = Facing + FRotator(FMath::RadiansToDegrees(-0.12), 0, 0);
    if (bInspect) OutResult.Rotation = Facing + FRotator(-17, OrbitYaw, 0);
    // Keep the landing pad clear at launch, easing back as we leave the pier.
    const double Departure = FMath::SmoothStep(500., 11000., Origin.Size());
    const FVector Pivot = bInspect ? Origin : Origin +
        Facing.RotateVector(FVector(0, -119. - 360. * (1. - Departure), 252));
    const FVector Desired = Pivot - OutResult.Rotation.Vector() * (bInspect ? 870.0 : 1060.0);
    FHitResult Hit;
    const bool bObstructed = GetWorld()->SweepSingleByChannel(Hit, Origin, Desired, FQuat::Identity,
        ECC_Visibility, FCollisionShape::MakeSphere(50.f), FCollisionQueryParams(SCENE_QUERY_STAT(ChaseCamera), false, this));
    OutResult.Location = bObstructed ? Hit.Location : Desired;

    // Unreal stores a horizontal FOV. Convert the vertical lens for the actual viewport.
    int32 Width = 0, Height = 0;
    if (APlayerController* PC = Cast<APlayerController>(GetController()))
    {
        PC->GetViewportSize(Width, Height);
    }
    OutResult.AspectRatio = Width > 0 && Height > 0 ? float(Width) / Height : 16.f / 9.f;
    OutResult.AspectRatioAxisConstraint = AspectRatio_MaintainXFOV;
    OutResult.bConstrainAspectRatio = false;
    OutResult.FOV = FMath::RadiansToDegrees(2.f * FMath::Atan(OutResult.AspectRatio * FMath::Tan(FMath::DegreesToRadians(Lens() * 0.5f))));
}

namespace
{
FString FlightRange(double Centimetres)
{
    const double Metres = Centimetres * .01;
    return Metres >= 999.5 ? FString::Printf(TEXT("%.2f km"), Metres * .001)
                           : FString::Printf(TEXT("%.0f m"), Metres);
}

const TCHAR* LaserStatus(DorbitFlight::Volley Laser)
{
    using DorbitFlight::Volley;
    switch (Laser)
    {
    case Volley::Fired:
    case Volley::Reload:   return TEXT("Auto fire on");
    case Volley::Range:    return TEXT("Out of range  /  310 m");
    case Volley::Arc:      return TEXT("Turn toward target");
    case Volley::Blocked:  return TEXT("Line of sight blocked");
    case Volley::TooClose: return TEXT("Too close");
    case Volley::Cruise:    return TEXT("Disengage cruise");
    case Volley::Protection: return TEXT("Leave station or gate protection");
    case Volley::Ammo:     return TEXT("Not enough rounds");
    default:               return TEXT("Auto fire off");
    }
}
}

void AFlightHUD::BeginPlay()
{
    Super::BeginPlay();
    // Cache native-sized glyphs. Enlarging the engine's small debug font blurs the dial.
    const auto MakeFont = [this](FName Face, int32 Points)
    {
        UFont* Font = NewObject<UFont>(this, NAME_None, RF_Transient);
        Font->FontCacheType = EFontCacheType::Runtime;
        Font->RuntimeFontSource = ERuntimeFontSource::CoreStyleDefault;
        Font->LegacyFontName = Face;
        Font->LegacyFontSize = Points;
        return Font;
    };
    LabelFont = MakeFont(TEXT("Regular"), 12);
    KeyFont = MakeFont(TEXT("Bold"), 12);
    SpeedFont = MakeFont(TEXT("BoldCondensed"), 34);
}

void AFlightHUD::DrawHUD()
{
    Super::DrawHUD();
    APlayerController* PC = GetOwningPlayerController();
    const AFlightPilot* Pilot = PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    if (!Canvas || !Pilot || Pilot->bHideHUD || !Pilot->Sector.IsValid() || !LabelFont) return;

    const float Scale = FMath::Min(Canvas->SizeX / 1920.f, Canvas->SizeY / 1080.f);
    if (Scale <= 0.f) return;
    const float W = Canvas->SizeX / Scale;
    const float H = Canvas->SizeY / Scale;
    const float Left = 54.f;
    const float Right = W - Left;
    const FLinearColor White(.87f, .95f, 1.f);
    const FLinearColor Muted(.56f, .72f, .81f);
    const FLinearColor Ice(.20f, .81f, .96f);
    const FLinearColor Amber(1.f, .54f, .17f);
    const FLinearColor Ink(.001f, .006f, .012f, .76f);

    // All coordinates are in 1080p design pixels. Align by the measured glyph run,
    // then snap once in viewport space, including on fractional window scales.
    const auto Label = [&](const FString& Text, float X, float Y, FLinearColor Color, UFont* Font, float Align = 0.f)
    {
        float Width = 0.f, Height = 0.f;
        Canvas->TextSize(Font, Text, Width, Height);
        const FVector2D Position(FMath::RoundToFloat((X - Align * Width) * Scale),
                                 FMath::RoundToFloat((Y - Height * .5f) * Scale));
        FCanvasTextItem Item(Position, FText::FromString(Text), Font, Color);
        Item.Scale = FVector2D(Scale, Scale);
        Item.bOutlined = true;
        Item.OutlineColor = Ink;
        Canvas->DrawItem(Item);
        return Width;
    };
    const auto Stroke = [&](FVector2D A, FVector2D B, FLinearColor Color, float Thickness = 1.5f)
    {
        DrawLine(A.X * Scale, A.Y * Scale, B.X * Scale, B.Y * Scale, Color, FMath::Max(1.f, Thickness * Scale));
    };
    const auto Meter = [&](float X, float Y, float Width, float Fraction, FLinearColor Color)
    {
        constexpr int32 Count = 10;
        const float Pitch = Width / Count;
        for (int32 I = 0; I < Count; ++I)
        {
            const float Start = (X + Pitch * I) * Scale;
            const float Span = (Pitch - 2.f) * Scale;
            DrawRect(Ink, Start, (Y - 3) * Scale, Span, 6 * Scale);
            const float Fill = FMath::Clamp(Fraction * Count - I, 0.f, 1.f);
            if (Fill > 0) DrawRect(Color, Start, (Y - 2) * Scale, Span * Fill, 4 * Scale);
        }
    };

    // Flight data lives above the controls, with a matching baseline for the contact.
    const FWaymarkDrive& Drive = Pilot->Drive;
    const float Base = H - 88;
    const float SpeedWidth = Label(FString::Printf(TEXT("%02.0f"), Pilot->SpeedMetres()), Left, Base - 44, White, SpeedFont);
    Label(TEXT("m/s"), Left + SpeedWidth + 6, Base - 37, Muted, LabelFont);
    Label(Drive.Ship.cruising ? TEXT("CRUISE") : Drive.Ship.boost ? TEXT("BOOSTING") : TEXT("WAYMARK"), Left + 273, Base - 54, Ice, KeyFont, 1.f);
    const float EngineScale = 1.f + float(Pilot->Combat.View.boosts.bonus(DorbitFlight::EngineBoost));
    const float TopSpeed = .01f * Drive.Ship.speed + (Drive.Ship.cruising ? 240.f : 42.f * EngineScale);
    const int32 LitTicks = FMath::RoundToInt(21.f * Pilot->SpeedMetres() / TopSpeed);
    for (int32 Mark = 0; Mark <= 20; ++Mark)
    {
        const float X = Left + 113 + Mark * 8;
        const float Length = Mark % 5 == 0 ? 11.f : 6.f;
        const bool bActive = Mark < LitTicks;
        Stroke({X, Base - 29}, {X, Base - 29 - Length}, bActive ? Ice : Muted, bActive ? 3.f : 1.f);
    }
    const FLinearColor Charge = Drive.Ship.energy <= 1.f ? Muted : Ice;
    Label(Drive.Ship.energy <= 1.f ? TEXT("REGEN") : TEXT("BOOST"), Left, Base, Charge, LabelFont);
    Meter(Left + 68, Base, 150, Drive.Ship.energy * .01f, Charge);
    Label(FString::Printf(TEXT("%.0f%%"), Drive.Ship.energy), Left + 273, Base, White, KeyFont, 1.f);

    const float Footer = H - 40;
    float Next = Left;
    const auto Hint = [&](const TCHAR* Key, const TCHAR* Action)
    {
        Next += Label(Key, Next, Footer, White, KeyFont) + 8;
        Next += Label(Action, Next, Footer, Muted, LabelFont) + 26;
    };
    Hint(TEXT("WASD"), TEXT("Thrust"));
    Hint(TEXT("Q/E"), TEXT("Down/up"));
    Hint(TEXT("Shift"), TEXT("Boost"));
    Hint(TEXT("V"), TEXT("Cruise"));
    Hint(TEXT("X"), Drive.Ship.cooldown || Drive.Ship.energy < 25.f || Drive.Ship.cruising ||
        Drive.Ship.braking ? TEXT("Evade unavailable") : TEXT("Evade"));
    Hint(TEXT("RMB"), TEXT("Steer"));
    Next = Right;
    const auto RightHint = [&](const TCHAR* Key, const TCHAR* Action)
    {
        Next -= Label(Action, Next, Footer, Muted, LabelFont, 1.f) + 8;
        Next -= Label(Key, Next, Footer, White, KeyFont, 1.f) + 26;
    };
    RightHint(TEXT("H"), TEXT("HUD"));
    if (!Pilot->Link && Pilot->bTrial) RightHint(TEXT("R"), TEXT("Reset"));
    RightHint(TEXT("C"), TEXT("Orbit"));
    if (!Pilot->Link && Pilot->bTrial) RightHint(TEXT("1\u20135"), TEXT("Tour"));
    RightHint(TEXT("N"), TEXT("Waypoint"));
    RightHint(TEXT("P"), Drive.Navigator.enabled() ? TEXT("Cancel route") : TEXT("Autopilot"));

    const FVector Origin = Pilot->GetActorLocation();
    const double Outside = FVector::Distance(Origin, AFlightSector::MapPoint(FVector::ZeroVector)) - DorbitFlight::MapOneRadius;
    if (Outside > 0.)
    {
        Label(FString::Printf(TEXT("RADIATION %.1f s    /    Return to sector    +%s"),
            Pilot->Combat.View.exposure * DorbitFlight::TickSeconds, *FlightRange(Outside)),
            W * .5f, 46, FLinearColor(1.f, .31f, .12f), KeyFont, .5f);
    }

    // Clip a ray from the optical centre to the instrument-safe rectangle. Camera
    // space keeps it pointing the right way behind the ship and during orbit.
    const auto Bearing = [&](const FVector& Point, FLinearColor Color, float Inset)
    {
        FVector Eye;
        FRotator View;
        PC->GetPlayerViewPoint(Eye, View);
        const FVector Local = View.UnrotateVector(Point - Eye);
        FVector2D Dir(Local.Y, -Local.Z);
        if (!Dir.Normalize()) Dir = FVector2D(1, 0);
        const FVector2D Centre(W * .5, H * .5);
        const double EdgeX = Centre.X - 46 - Inset;
        const double EdgeY = Centre.Y - (Dir.Y > 0 ? 208 : 82) - Inset;
        const double Limit = FMath::Max(FMath::Abs(Dir.X) / EdgeX, FMath::Abs(Dir.Y) / EdgeY);
        const FVector2D Tip = Centre + Dir / Limit;
        const FVector2D Normal(-Dir.Y, Dir.X);
        for (int32 Side : {-1, 1})
        {
            const FVector2D Wing = Tip - Dir * 13. + Normal * (Side * 8.);
            Stroke(Tip, Wing, Ink, 4.f);
            Stroke(Tip, Wing, Color, 2.f);
        }
    };

    const bool bNavigating = Pilot->Waypoint != INDEX_NONE;
    const FVector GateLabel = AFlightSector::MapPoint(FVector(0, 147, -900));
    FVector2D GateScreen;
    if (FVector::DistSquared(GateLabel, Origin) < FMath::Square(140000.) &&
        PC->ProjectWorldLocationToScreen(GateLabel, GateScreen, true) &&
        Pilot->ClearSight(Origin, GateLabel) && GateScreen.Y > Scale * 62.f && GateScreen.Y < Scale * (H - 175.f))
    {
        Label(TEXT("GATE TO M2"), GateScreen.X / Scale, GateScreen.Y / Scale, Ice, LabelFont, .5f);
    }
    if (bNavigating)
    {
        const FMapOneWaypoint& Stop = Waypoints[Pilot->Waypoint];
        using RouteStatus = DorbitFlight::FlightAutopilot::Status;
        const TCHAR* Status = nullptr;
        switch (Drive.Navigator.status())
        {
        case RouteStatus::Planning: Status = TEXT("Planning route"); break;
        case RouteStatus::Flying: Status = TEXT("Autopilot"); break;
        case RouteStatus::Detour: Status = TEXT("Autopilot   /   Detour"); break;
        case RouteStatus::Blocked: Status = TEXT("Route blocked   /   Take manual control"); break;
        case RouteStatus::TargetLost: Status = TEXT("Destination lost"); break;
        case RouteStatus::Arrived: Status = TEXT("Arrived"); break;
        default: break;
        }
        if (Status) Label(Status, W * .5f, Base - 34, Ice, KeyFont, .5f);
        const FVector Point = AFlightSector::MapPoint(Stop.GodotMetres);
        const FString Range = FlightRange(FVector::Distance(Origin, Point));
        Label(Stop.Name, W * .5f - 10, Base, Ice, KeyFont, 1.f);
        Stroke({W * .5, Base - 7}, {W * .5, Base + 7}, Ice, 1.f);
        Label(Range, W * .5f + 10, Base, White, LabelFont);

        FVector2D Pixel;
        if (PC->ProjectWorldLocationToScreen(Point, Pixel, true) &&
            Pixel.X >= 28 * Scale && Pixel.X <= (W - 28) * Scale &&
            Pixel.Y >= 28 * Scale && Pixel.Y <= (H - 190) * Scale)
        {
            const FVector2D P = Pixel / Scale;
            for (int32 DX : {-1, 1})
            {
                for (int32 DY : {-1, 1})
                {
                    const FVector2D A = P + FVector2D(DX * 11, 0);
                    const FVector2D B = P + FVector2D(0, DY * 11);
                    Stroke(A, B, Ink, 4.f);
                    Stroke(A, B, Ice, 2.f);
                }
            }
        }
        else Bearing(Point, Ice, 0.f);
    }

    if (Pilot->Link)
    {
        Label(Pilot->Link->Status(), Right, 44.f, Ice, KeyFont, 1.f);
        if (!Pilot->Link->Ready()) return;
    }
    const FSentinelCombat& Combat = Pilot->Combat;
    const auto& Fight = Combat.View;
    Label(FString::Printf(TEXT("Hull %.0f     Shield %.0f     Rounds %d"), Fight.pilotHull,
        Fight.pilotShield, Pilot->Pulse ? int32(Fight.pulse[Pilot->Pulse - 1]) : Fight.rounds), Left, 44, White, KeyFont);
    Label(FString::Printf(TEXT("%u CR     Cargo %d / %u     Lasers %d"), Fight.credits, Fight.cargo,
        Fight.skills.hold(), Fight.lasers), Left, 72, Ice, LabelFont);
    if (Fight.cargo > int32(Fight.skills.hold()))
        Label(TEXT("Over capacity    /    Sell cargo to resume pickups"), Left + 470, 72, Amber, KeyFont);
    if (Pilot->bSaveError)
    {
        Label(TEXT("Guest save unavailable   /   Flight paused"), W * .5f, 130, Amber, KeyFont, .5f);
        return;
    }
    if (!Pilot->bTrial || Pilot->Link)
    {
        const bool bAway = (Drive.Ship.position() - DorbitFlight::Outpost01).squared() >
            DorbitFlight::OutpostRadius * DorbitFlight::OutpostRadius;
        Label(Drive.Ship.docked ? TEXT("Docked   /   Enter to launch   /   B for services") :
            bAway && Fight.repairing ? (Fight.kit.automatic() ? TEXT("Watchdog repairing hull   /   B for services") :
                TEXT("Mender repairing hull   /   R to stop outside Outpost 01")) :
            bAway && Fight.kit.model && Fight.pilotHull >= Fight.skills.hull() ? TEXT("Hull full   /   B for services") :
            bAway && Fight.kit.model && Drive.Ship.locked ? TEXT("Mender waiting for combat to end   /   B for services") :
            bAway ? (Fight.kit.model ? TEXT("R for Mender   /   B for services") : TEXT("B for services   /   Return to Outpost 01 for repairs")) :
            FString::Printf(TEXT("Enter to dock   /   B for services   /   R repair %u CR"),
                DorbitFlight::repairCost(Fight.pilotHull, Fight.credits, Fight.skills.hull())), Left, 102, White, KeyFont);
        static const TCHAR* const Tiers[] = {TEXT("I"), TEXT("II"), TEXT("III"), TEXT("IV")};
        const TCHAR* const RookName = Pilot->Rook == 4 ? TEXT("S") : TEXT("H");
        const auto Loaded = Fight.launcherType == Pilot->Rook ? Fight.loaded : 0u;
        const auto Available = Fight.rockets[Pilot->Rook] - FMath::Min(Loaded, Fight.rockets[Pilot->Rook]);
        if (Pilot->bStation && Pilot->Panel == EServicePanel::Boosts)
        {
            const float X = Left, Y = 166.f;
            const uint32 Selected = BoostResources[Pilot->BoostIndex], Amount = Pilot->BoostAmount;
            const bool bEnough = Amount <= Fight.hold[Selected];
            static const TCHAR* const Groups[] = {TEXT("Lasers"), TEXT("Rockets"), TEXT("Shields"), TEXT("Engines")};
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 1280 * Scale, 310 * Scale);
            Label(TEXT("RESOURCE BOOSTS    /    Up or Down to select cargo    /    Tab for services"), X, Y, Ice, KeyFont);
            for (uint32 I = 0; I < 4; ++I)
            {
                const uint32 Resource = BoostResources[I];
                Label(FString::Printf(TEXT("%s %s    %u held"), Resource == Selected ? TEXT(">") : TEXT(" "),
                    UTF8_TO_TCHAR(DorbitFlight::FoundryResourceNames[Resource]), Fight.hold[Resource]),
                    X + 300.f * I, Y + 34, Resource == Selected ? Amber : White, LabelFont);
            }
            Label(FString::Printf(TEXT("Spend %u    /    Left or Right for 1, Shift for 10    /    Home for one, End for all%s"),
                Amount, bEnough ? TEXT("") : TEXT("    /    Not enough cargo")), X, Y + 62, bEnough ? Ice : Amber, LabelFont);
            for (uint32 I = 0; I < DorbitFlight::BoostCount; ++I)
            {
                const auto& Current = Fight.boosts.groups[I];
                const uint32 Percent = DorbitFlight::boostPercent(I, Selected);
                const bool bReplace = Current.remaining && Current.resource != Selected;
                const uint32 Total = (bReplace ? 0u : Current.remaining) + Amount * DorbitFlight::boostUnits(I);
                const TCHAR* Unit = I < DorbitFlight::ShieldBoost ? TEXT("shots") : TEXT("s");
                const float Row = Y + 100 + I * 29.f;
                Label(FString::Printf(TEXT("%u  %s"), I + 1, Groups[I]), X, Row, Percent ? White : Muted, KeyFont);
                Label(Current.remaining ? FString::Printf(TEXT("%s  +%u%%    %u %s"),
                    UTF8_TO_TCHAR(DorbitFlight::FoundryResourceNames[Current.resource]),
                    DorbitFlight::boostPercent(I, Current.resource), Current.remaining, Unit) : FString(TEXT("No reserve")),
                    X + 172, Row, Current.remaining ? White : Muted, LabelFont);
                if (!Percent || Total > DorbitFlight::ProfileLimit)
                    Label(Percent ? TEXT("Reserve limit reached") : TEXT("Incompatible"), X + 640, Row, Muted, LabelFont);
                else
                    Label(FString::Printf(TEXT("%s    +%u%%    %u %s total"),
                        bReplace ? TEXT("Shift + key to replace") : TEXT("Apply"), Percent, Total, Unit),
                        X + 640, Row, bReplace ? Amber : bEnough ? Ice : Muted, LabelFont);
            }
            Label(TEXT("Replacement discards the old reserve. Timers run while online, including at the station."),
                X, Y + 224, Amber, LabelFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Cargo)
        {
            const float X = Left, Y = 166.f;
            const uint32 Selected = Pilot->CargoIndex, Amount = Pilot->CargoAmount;
            const uint32 Held = Fight.hold[Selected], Price = DorbitFlight::SalePrices[Selected];
            const auto Recipe = DorbitFlight::shipRecipe(Selected);
            const DorbitFlight::RefiningPlan Plan(Fight.hold, Selected, Amount);
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 1200 * Scale, 302 * Scale);
            Label(TEXT("CARGO    /    Up or Down to select    /    Left or Right for 1, Shift for 10    /    Tab for boosts"),
                X, Y, Ice, KeyFont);
            FString Ingredients;
            for (uint32 I = 0; I < 8; ++I)
            {
                const FString Name = UTF8_TO_TCHAR(DorbitFlight::FoundryResourceNames[I]);
                if (Recipe[I]) Ingredients += FString::Printf(TEXT("    %u %s"), Recipe[I] * Amount, *Name);
                const float Col = X + (I / 4) * 584.f, Row = Y + 34 + (I % 4) * 26.f;
                const FLinearColor Color = I == Selected ? Amber : White;
                Label(FString::Printf(TEXT("%s %s"), I == Selected ? TEXT(">") : TEXT(" "), *Name), Col, Row, Color, LabelFont);
                Label(FString::Printf(TEXT("%u held    %u CR each"), Fight.hold[I], DorbitFlight::SalePrices[I]),
                    Col + 132, Row, Color, LabelFont);
                if (Plan.consumed[I] || Plan.intermediates[I])
                    Label(FString::Printf(TEXT("Use %u    Make %u"), Plan.consumed[I], Plan.intermediates[I]),
                        Col + 344, Row, Plan.consumed[I] > Fight.hold[I] ? Amber : Ice, LabelFont);
            }
            Label(FString::Printf(TEXT("1  Sell %u    +%u CR"), Amount, Amount * Price), X, Y + 149,
                Amount <= Held ? White : Muted, KeyFont);
            Label(FString::Printf(TEXT("2  Sell all %s    +%u CR"), UTF8_TO_TCHAR(DorbitFlight::FoundryResourceNames[Selected]),
                Held * Price), X + 365, Y + 149, Held ? White : Muted, KeyFont);
            if (!Ingredients.IsEmpty())
                Label(FString::Printf(TEXT("3  Refine %u    /    Requires%s    /    Can make %u"), Amount, *Ingredients,
                    DorbitFlight::maximumRefinable(Fight.hold, Selected)), X, Y + 183, Plan.possible ? Ice : Amber, KeyFont);
            else
                Label(TEXT("Select Emberglass, Jadesteel or Sunsteel to refine aboard ship."), X, Y + 183, Muted, LabelFont);
            Label(TEXT("Home  One    /    End  Quantity held    /    Shift+End  Maximum to refine    /    Missing alloys use raw cargo"),
                X, Y + 218, Muted, LabelFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Shipping)
        {
            const float X = Left, Y = 166.f;
            const auto& Order = Fight.shipment;
            const auto& Lab = Fight.foundry;
            const uint32 Units = uint32(DorbitFlight::cargoUnits(Pilot->Manifest));
            const bool bPower = Lab.power().admitted[DorbitFlight::FoundryBalance::Transport];
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 1200 * Scale, 302 * Scale);
            Label(TEXT("SHIPPING    /    Up or Down to select    /    Left or Right for 1, Shift for 10    /    Tab for cargo"),
                X, Y, Ice, KeyFont);
            for (uint32 I = 0; I < 8; ++I)
            {
                const bool bSelected = I == Pilot->ResourceIndex;
                Label(FString::Printf(TEXT("%s %s    Stock %u    Send %u    In transit %u    Hold %u"),
                    bSelected ? TEXT(">") : TEXT(" "), UTF8_TO_TCHAR(DorbitFlight::FoundryResourceNames[I]),
                    Lab.stock[I], Pilot->Manifest[I], Order.manifest[I], Fight.hold[I]),
                    X + (I / 4) * 584.f, Y + 38 + (I % 4) * 28.f, bSelected ? Amber : White, LabelFont);
            }
            Label(FString::Printf(TEXT("Transport %s    /    %u units selected    /    %u s trip    /    Current delivery in %u s"),
                bPower ? TEXT("online") : TEXT("offline"), Units, Units ? DorbitFlight::Shipment::duration(Units) : 0u,
                Order.sequence ? Order.arrival - Lab.lastUtc : 0u), X, Y + 158, Ice, LabelFont);
            Label(TEXT("Home clears all    /    End fills with selected ore    /    Express and finish each cost 125,000 CR"),
                X, Y + 191, Muted, LabelFont);
            Label(TEXT("1  Send    /    Shift+2  Express    /    Shift+3  Finish current delivery"), X, Y + 224, Ice, KeyFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Lasers)
        {
            const auto& Bay = Fight.bay;
            const auto& Catalog = DorbitFlight::LaserCatalog;
            const float X = Left, Y = 166.f;
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 1200 * Scale, 302 * Scale);
            Label(TEXT("LASERS    /    Up or Down for model    /    Left or Right for slot    /    Tab for shipping"),
                X, Y, Ice, KeyFont);
            for (uint32 I = 0; I < 5; ++I)
            {
                const auto& Item = Catalog[I];
                const uint32 Stored = I ? Bay.owned[I-1] - Bay.count(I+1) : Fight.stored;
                const FString Price = Item.price ? FString::Printf(TEXT("%u CR"), Item.price) : TEXT("Gate reward");
                Label(FString::Printf(TEXT("%s %s    %.0f damage    %s    /    %u stored"), I == Pilot->LaserIndex ? TEXT(">") : TEXT(" "),
                    UTF8_TO_TCHAR(Item.name), Item.damage, *Price, Stored), X, Y + 40 + I * 26.f,
                    I == Pilot->LaserIndex ? Amber : White, LabelFont);
            }
            for (uint32 I = 0; I < 4; ++I)
            {
                const auto Model = Bay.slots[I];
                const FString Name = Model ? UTF8_TO_TCHAR(Catalog[Model-1].name) : TEXT("Empty");
                Label(FString::Printf(TEXT("%s Slot %u    %s"), I == Pilot->LaserSlot ? TEXT(">") : TEXT(" "), I + 1, *Name),
                    X + 630.f, Y + 40 + I * 26.f, I == Pilot->LaserSlot ? Amber : White, LabelFont);
            }
            Label(TEXT("Tern IV deals 15% extra damage against aliens. Each equipped laser spends one round."), X, Y + 174, Muted, LabelFont);
            Label(FString::Printf(TEXT("Selected ammunition    Pulse %s    /    %.2f damage per volley against aliens"),
                Tiers[Pilot->Pulse], Bay.damage(Fight.skills.bonus(DorbitFlight::Skill::Targeting), Fight.boosts) * (1 + Pilot->Pulse)),
                X, Y + 201, White, LabelFont);
            Label(TEXT("1  Buy one    /    2  Fit stored laser in empty slot    /    3  Move to storage"), X, Y + 240, Ice, KeyFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Generators)
        {
            const auto& Gear = Fight.generators;
            const auto Stats = Fight.boosts.stats(Gear.stats(Fight.skills.bonus(DorbitFlight::Skill::Capacitors),
                Fight.skills.bonus(DorbitFlight::Skill::Harmonics)));
            const auto& Catalog = DorbitFlight::GeneratorCatalog;
            const float X = Left, Y = 166.f;
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 1230 * Scale, 340 * Scale);
            Label(TEXT("GENERATORS    /    Up or Down for model    /    Left or Right for slot    /    Tab for lasers"),
                X, Y, Ice, KeyFont);
            for (uint32 I = 0; I < 14; ++I)
            {
                const auto& Spec = Catalog[I];
                const FString Price = Spec.price ? FString::Printf(TEXT("%u CR"), Spec.price) :
                    (I == DorbitFlight::Generators::Ion ? TEXT("Starter") : TEXT("Gate reward"));
                Label(FString::Printf(TEXT("%s %s    %s    /    %u stored"), I == Pilot->GeneratorIndex ? TEXT(">") : TEXT(" "),
                    UTF8_TO_TCHAR(Spec.name), *Price, Gear.stored(I)), X + (I / 7) * 395.f,
                    Y + 40 + (I % 7) * 24.f, I == Pilot->GeneratorIndex ? Amber : White, LabelFont);
            }
            for (uint32 I = 0; I < 6; ++I)
            {
                const auto Model = Gear.slots[I];
                const FString Name = Model == DorbitFlight::Generators::Empty ? TEXT("Empty") : UTF8_TO_TCHAR(Catalog[Model].name);
                Label(FString::Printf(TEXT("%s Slot %u    %s"), I == Pilot->SlotIndex ? TEXT(">") : TEXT(" "), I + 1, *Name),
                    X + 840.f, Y + 40 + I * 24.f, I == Pilot->SlotIndex ? Amber : White, LabelFont);
            }
            const auto& Item = Catalog[Pilot->GeneratorIndex];
            Label(FString::Printf(TEXT("Selected    +%.0f m/s    +%.0f shield    %.0f%% absorption    +%.2f%% regeneration"),
                Item.speed, Item.shield, 100. * Item.absorption, 100. * Item.regenBonus), X, Y + 220, Ice, LabelFont);
            Label(FString::Printf(TEXT("Fitted    %.1f m/s    %.1f boosted    %.0f shield    %.1f%% absorption    %.1f shield/s"),
                Stats.speed, Stats.boost, Stats.shield, 100. * Stats.absorption, Stats.regenPerSecond()), X, Y + 246, White, LabelFont);
            Label(TEXT("1  Buy one    /    2  Fit stored unit in empty slot    /    3  Move to storage"), X, Y + 280, Ice, KeyFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Extras)
        {
            const auto& Kit = Fight.kit;
            const float X = Left, Y = 166.f;
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 1160 * Scale, 276 * Scale);
            Label(TEXT("EXTRAS    /    Hold Shift to buy duplicates    /    Tab for generators"), X, Y, Ice, KeyFont);
            const TCHAR* Names[] = {TEXT("Mender I"), TEXT("Mender II"), TEXT("Watchdog")};
            for (uint32 I = 0; I < 3; ++I)
            {
                const bool bFitted = I < 2 ? Kit.model == I + 1 : Kit.controller != 0;
                Label(FString::Printf(TEXT("%u  Buy %s    %u CR    /    %u owned    /    %u  Fit    %s"),
                    I + 1, Names[I], Kit.Price[I], Kit.owned[I], I + 4, bFitted ? TEXT("FITTED") : TEXT("")),
                    X, Y + 40 + I * 30, bFitted ? Ice : White, LabelFont);
            }
            Label(FString::Printf(TEXT("7  Store robot    /    8  Store Watchdog    /    9  Automation   %s"),
                !Kit.controller ? TEXT("unfitted") : Kit.enabled ? TEXT("on") : TEXT("off")), X, Y + 144, Ice, LabelFont);
            Label(TEXT("R beyond 120 m starts or stops repair. Firing and damage interrupt it."), X, Y + 178, White, LabelFont);
            Label(Kit.model ? FString::Printf(TEXT("Full repair with current fitting    %.1f s"),
                Kit.seconds(Fight.skills.bonus(DorbitFlight::Skill::Repairs))) : TEXT("Fit a Mender to repair. Watchdog needs a robot."),
                X, Y + 210, Muted, LabelFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Research)
        {
            const auto& Tree = Fight.skills;
            const auto Index = Pilot->SkillIndex;
            const auto& Spec = DorbitFlight::SkillCatalog[Index];
            const uint32 Level = Tree.levels[Index];
            const float X = Left, Y = 166.f;
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 1250 * Scale, 276 * Scale);
            Label(FString::Printf(TEXT("RESEARCH    /    %u RP available    /    %u of 30 spent    /    Up or Down to select    /    Tab for extras"),
                Fight.points, Tree.spent()), X, Y, Ice, KeyFont);
            for (uint32 I = 0; I < 11; ++I)
            {
                const auto& Entry = DorbitFlight::SkillCatalog[I];
                const uint32 Row = I < 5 ? I : I < 8 ? I - 5 : I - 8;
                const uint32 Column = I < 5 ? 0 : I < 8 ? 1 : 2;
                const float ColumnX = X + Column * 380.f;
                if (!Row)
                    Label(Column == 0 ? TEXT("Defense") : Column == 1 ? TEXT("Economy") : TEXT("Offense"),
                        ColumnX, Y + 30, Ice, LabelFont);
                Label(FString::Printf(TEXT("%s %s    %u/5"), I == Index ? TEXT(">") : TEXT(" "),
                    UTF8_TO_TCHAR(Entry.name), uint32(Tree.levels[I])), ColumnX, Y + 53.f + Row * 22.f,
                    I == Index ? Amber : White, LabelFont);
            }
            const auto& Stock = Fight.foundry.stock;
            if (Level < 5)
            {
                const auto Cost = DorbitFlight::ResearchCosts[Level];
                Label(FString::Printf(TEXT("1    Next total +%u %s     /     1 RP     Emberglass %u/%u    Jadesteel %u/%u    Sunsteel %u/%u    Violetite %u/%u"),
                    Spec.values[Level+1], UTF8_TO_TCHAR(Spec.effect), Stock[3], Cost.alloy, Stock[4], Cost.alloy,
                    Stock[6], Cost.sun, Stock[7], Cost.violet), X, Y + 176.f, Ice, LabelFont);
            }
            else Label(FString::Printf(TEXT("Complete    +%u %s"), Spec.values[Level], UTF8_TO_TCHAR(Spec.effect)), X, Y + 176.f, Ice, LabelFont);
            Label(FString::Printf(TEXT("Shift + 2    Reset all skills for %u CR    /    Points refunded, materials spent"), Tree.price()),
                X, Y + 210.f, Muted, LabelFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Foundry && Pilot->bCollectors)
        {
            using namespace DorbitFlight;
            const auto& Lab = Fight.foundry;
            const auto Rates = Lab.rates();
            const float X = Left, Y = 166.f;
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 1380 * Scale, 268 * Scale);
            Label(TEXT("FOUNDRY    /    COLLECTOR ROBOTS    /    Up or Down to select     /     7 to return"), X, Y, Ice, KeyFont);
            Label(TEXT("Collector"), X, Y + 34, Muted, LabelFont);
            Label(TEXT("Active"), X + 230, Y + 34, Muted, LabelFont);
            Label(TEXT("Bonus"), X + 366, Y + 34, Muted, LabelFont);
            Label(TEXT("Per hour"), X + 488, Y + 34, Muted, LabelFont);
            Label(TEXT("Next expiry"), X + 650, Y + 34, Muted, LabelFont);
            Label(TEXT("Credit queued"), X + 864, Y + 34, Muted, LabelFont);
            Label(TEXT("Advanced queued"), X + 1090, Y + 34, Muted, LabelFont);
            for (uint32 I = 0; I < Lab.robots.size(); ++I)
            {
                const auto& Fleet = Lab.robots[I];
                const bool bSelected = I == Pilot->CollectorIndex;
                const auto Color = bSelected ? Amber : White;
                const float Row = Y + 59 + 25 * I;
                Label(FString::Printf(TEXT("%s %s"), bSelected ? TEXT(">") : TEXT(" "),
                    UTF8_TO_TCHAR(FoundryResourceNames[I])), X, Row, Color, LabelFont);
                Label(FString::Printf(TEXT("%u / %u"), uint32(Fleet.count), CollectorRobots::Slots), X + 230, Row, Color, LabelFont);
                Label(FString::Printf(TEXT("+%u%%"), Fleet.bonusPercent()), X + 366, Row, Color, LabelFont);
                Label(FString::Printf(TEXT("%.1f"), Rates[FoundryBalance::CinderCollector + I] / 10.), X + 488, Row, Color, LabelFont);
                Label(Fleet.count ? ForecastTime(int(Fleet.expires(0) - Lab.lastUtc)) : FString(TEXT("-")),
                    X + 650, Row, Color, LabelFont);
                Label(FString::Printf(TEXT("%u"), Fleet.credit), X + 864, Row, Color, LabelFont);
                Label(FString::Printf(TEXT("%u"), Fleet.advanced), X + 1090, Row, Color, LabelFont);
            }
            Label(TEXT("Active for 48 h, even without power. Queued robots start when a slot opens. Advanced robots go first."),
                X, Y + 141, Muted, LabelFont);
            const uint32 Count = Pilot->RobotCount;
            Label(FString::Printf(TEXT("Order    %u     /     Left or Right to adjust     /     Shift for 100     /     Home for 1     /     End for 12"),
                Count), X, Y + 177, White, LabelFont);
            Label(FString::Printf(TEXT("1    Buy Credit (+1%% each)    %llu CR          2    Buy Advanced (+4%% each)    %llu CR"),
                uint64(Count) * CollectorRobots::CreditPrice, uint64(Count) * CollectorRobots::AdvancedPrice), X, Y + 208, Ice, KeyFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Foundry && Pilot->bForecast)
        {
            using namespace DorbitFlight;
            using namespace DorbitFlight::FoundryBalance;
            const auto& Lab = Fight.foundry;
            if (FMemory::Memcmp(&Lab, &ForecastSource, sizeof(Lab)))
            {
                ForecastSource = Lab;
                bForecastReady = Forecast.calculate(Lab);
            }
            const float X = Left, Y = 166.f, Detail = X + 762.f;
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 1570 * Scale, 268 * Scale);
            Label(TEXT("FOUNDRY    /    NEXT 24 HOURS    /    Up or Down for resource    /    Left or Right for hour    /    6 to return"),
                X, Y, Ice, KeyFont);
            if (!bForecastReady)
                Label(TEXT("No production estimate available"), X, Y + 40, Muted, LabelFont);
            else
            {
                const uint32 Ore = Pilot->ForecastOre, Hour = Pilot->ForecastHour;
                const auto& Selected = Forecast.rows[Ore];
                Label(TEXT("Resource"), X, Y + 34, Muted, KeyFont);
                Label(TEXT("Now"), X + 222, Y + 34, Muted, KeyFont, 1.f);
                Label(TEXT("Made"), X + 332, Y + 34, Muted, KeyFont, 1.f);
                Label(TEXT("Used"), X + 442, Y + 34, Muted, KeyFont, 1.f);
                Label(TEXT("After 24h"), X + 564, Y + 34, Muted, KeyFont, 1.f);
                Label(TEXT("Capacity"), X + 695, Y + 34, Muted, KeyFont, 1.f);
                for (uint32 I = 0; I < Forecast.rows.size(); ++I)
                {
                    const auto& Row = Forecast.rows[I];
                    const float LineY = Y + 59 + 24.f * I;
                    const auto Color = I == Ore ? Amber : White;
                    Label(FString::Printf(TEXT("%s %s"), I == Ore ? TEXT(">") : TEXT(" "), UTF8_TO_TCHAR(FoundryResourceNames[I])),
                        X, LineY, Color, LabelFont);
                    const auto Number = [&](uint32 Value, float Column)
                    {
                        Label(FString::Printf(TEXT("%u"), Value), X + Column, LineY, Color, LabelFont, 1.f);
                    };
                    Number(Row.hourly[0], 222);
                    Number(Row.made, 332);
                    Number(Row.used, 442);
                    Number(Row.hourly.back(), 564);
                    Number(Forecast.finalCapacity[I], 695);
                }

                const float ChartX = Detail + 10, Step = 30.f, FloorY = Y + 123;
                const auto Peak = *std::max_element(Selected.hourly.begin(), Selected.hourly.end());
                const auto PointAt = [&](uint32 HIndex)
                {
                    return FVector2D(ChartX + HIndex * Step, FloorY - 62.f * Selected.hourly[HIndex] / FMath::Max(1u, Peak));
                };
                Label(FString::Printf(TEXT("%s    /    +%u h    %u in stock    /    Peak %u"), UTF8_TO_TCHAR(FoundryResourceNames[Ore]),
                    Hour, Selected.hourly[Hour], Peak), Detail, Y + 34, Amber, KeyFont);
                Stroke({ChartX, FloorY}, {ChartX + Forecast.Hours * Step, FloorY}, Muted, 1.f);
                for (uint32 I = 0; I <= Forecast.Hours; ++I)
                {
                    if (!(I % 6)) Label(FString::Printf(TEXT("%uh"), I), ChartX + I * Step, FloorY + 13, Muted, LabelFont, .5f);
                    if (I) Stroke(PointAt(I - 1), PointAt(I), Ice, 2.f);
                }
                const auto Focus = PointAt(Hour);
                Stroke({Focus.X, FloorY - 66}, {Focus.X, FloorY}, Amber, 1.f);
                DrawRect(Amber, (Focus.X - 3) * Scale, (Focus.Y - 3) * Scale, 6 * Scale, 6 * Scale);
                Label(FString::Printf(TEXT("First full   %s      Below batch   %s      Empty   %s"), *ForecastTime(Selected.full),
                    *ForecastTime(Selected.low), *ForecastTime(Selected.empty)), Detail, Y + 162, White, LabelFont);
                TArray<FString> Inputs, Outputs;
                for (uint32 I = 0; I < Forecast.rows.size(); ++I)
                {
                    if (const auto Amount = Forecast.Recipes[Ore][I])
                        Inputs.Add(FString::Printf(TEXT("%u %s"), Amount, I == Chalksalt ? TEXT("catalyst") : UTF8_TO_TCHAR(FoundryResourceNames[I])));
                    if (Forecast.Recipes[I][Ore]) Outputs.Add(UTF8_TO_TCHAR(FoundryResourceNames[I]));
                }
                FString Recipe = Inputs.IsEmpty() ? (Ore == Chalksalt ? TEXT("Stored only") : TEXT("Direct collection")) :
                    FString::Join(Inputs, TEXT(" + "));
                if (!Outputs.IsEmpty()) Recipe += TEXT("    /    Feeds ") + FString::Join(Outputs, TEXT(" and "));
                if (Ore == Chalksalt || Ore == Sunsteel)
                    Recipe += FString::Printf(TEXT("    /    Catalyst used   %u virtual, %u stored"), Forecast.virtualUsed, Forecast.rows[Chalksalt].used);
                Label(Recipe, Detail, Y + 191, White, LabelFont);
                const auto Advice = Forecast.advice(Lab, Ore);
                Label(UTF8_TO_TCHAR(Advice.c_str()), Detail, Y + 221, Ice, KeyFont);
            }
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Foundry)
        {
            const auto& Lab = Fight.foundry;
            const auto Grid = Lab.power();
            const auto Caps = Lab.capacities();
            const auto Index = Pilot->ModuleIndex;
            const auto Cost = Lab.cost(Index);
            const float X = Left, Y = 166.f;
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 1330 * Scale, 276 * Scale);
            Label(FString::Printf(TEXT("FOUNDRY    /    Power %u of %u    /    Demand %u    /    Up or Down to select    /    Tab for research"),
                Grid.used, Grid.capacity, Grid.demand), X, Y, Ice, KeyFont);
            for (uint32 I = 0; I < 12; ++I)
            {
                const FString Name(UTF8_TO_TCHAR(DorbitFlight::FoundryModuleNames[I]));
                const FString Mode = Lab.finish[I] ? FString::Printf(TEXT("%u s"), Lab.finish[I] - Lab.lastUtc) :
                    !Lab.enabled[I] ? TEXT("Off") : !Grid.admitted[I] ? TEXT("No power") : TEXT("On");
                Label(FString::Printf(TEXT("%s %s    L%u    %s"), I == Index ? TEXT(">") : TEXT(" "),
                    *Name, uint32(Lab.level[I]), *Mode), X + (I / 6) * 396.f, Y + 32.f + (I % 6) * 23.f,
                    I == Index ? Amber : White, LabelFont);
            }
            for (uint32 I = 0; I < 8; ++I)
            {
                Label(FString::Printf(TEXT("%s    %u / %u"), UTF8_TO_TCHAR(DorbitFlight::FoundryResourceNames[I]),
                    Lab.stock[I], Caps[I]), X + 840.f, Y + 32.f + I * 23.f, White, LabelFont);
            }
            if (Lab.finish[Index])
                Label(FString::Printf(TEXT("3    Finish now for %u CR      5    Cancel and forfeit payment"),
                    Lab.rushCost(Index)), X, Y + 180.f, Ice, LabelFont);
            else if (Cost.seconds)
                Label(FString::Printf(TEXT("1    Upgrade    %u CR + %u of each raw ore, %u s      2    Instant    %u CR + ore"),
                    Cost.credits, Cost.ore, Cost.seconds, Cost.credits * 2), X, Y + 180.f, Ice, LabelFont);
            else Label(TEXT("No further upgrades"), X, Y + 180.f, Muted, LabelFont);
            Label(TEXT("4    Toggle power     /     6    24h forecast     /     7    Collector robots"), X, Y + 212.f, Ice, LabelFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Armory)
        {
            const float X = Left, Y = 166.f;
            const uint32 Batches = Pilot->Batches;
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 730 * Scale, 310 * Scale);
            Label(TEXT("ARMORY    /    Tab for Foundry    /    B to close"), X, Y, Ice, KeyFont);
            const uint32 PulsePrices[] = {10, 50, 100, 0};
            Label(Pilot->Pulse == 3 ? FString(TEXT("T    Pulse IV    /    Reward only")) :
                FString::Printf(TEXT("1    T    Pulse %s    x%u    %u CR"), Tiers[Pilot->Pulse], Batches * 100, PulsePrices[Pilot->Pulse] * Batches),
                X, Y + 36, White, LabelFont);
            Label(FString::Printf(TEXT("2    K    Kite %s    x%u    %u CR    /    %u held"), Tiers[Pilot->Kite], Batches * 100,
                DorbitFlight::RocketCatalog[Pilot->Kite].price * Batches, Fight.rockets[Pilot->Kite]), X, Y + 66, White, LabelFont);
            Label(FString::Printf(TEXT("3    O    Rook %s    x%u    %u CR    /    %u free"), RookName, Batches * 100,
                DorbitFlight::RocketCatalog[Pilot->Rook].price * Batches, Available), X, Y + 96, White, LabelFont);
            Label(FString::Printf(TEXT("4    Rook I launcher    500,000 CR    /    %u owned"), Fight.racks[0]), X, Y + 126, White, LabelFont);
            Label(FString::Printf(TEXT("5    Rook II launcher    1,500,000 CR    /    %u owned"), Fight.racks[1]), X, Y + 156, White, LabelFont);
            Label(FString::Printf(TEXT("6  Fit Rook I    7  Fit Rook II    8  Store    /    Fitted    %s"),
                Fight.capacity == 3 ? TEXT("Rook I") : Fight.capacity == 5 ? TEXT("Rook II") : TEXT("None")), X, Y + 186, White, LabelFont);
            Label(TEXT("Arrows change quantity    /    Home resets    /    End selects maximum"), X, Y + 212, Muted, LabelFont);
            if (Fight.racks[0] || Fight.racks[1])
                Label(TEXT("Hold Shift to buy another launcher of a type you own."), X, Y + 236, Amber, LabelFont);
        }
        else if (Pilot->bStation)
        {
            const float X = Left, Y = 166.f;
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 520 * Scale, 310 * Scale);
            Label(TEXT("OUTPOST 01    /    Tab for armory    /    B to close"), X, Y, Ice, KeyFont);
            Label(FString::Printf(TEXT("1    Sell cargo    +%u CR"), Fight.sale), X, Y + 36, White, LabelFont);
            Label(TEXT("2    Buy Tern I laser    10,000 CR"), X, Y + 66, White, LabelFont);
            Label(FString::Printf(TEXT("3    Fit Tern I    %u in storage"), Fight.stored), X, Y + 96, White, LabelFont);
            Label(TEXT("4    Buy 100 Pulse I rounds    10 CR"), X, Y + 126, White, LabelFont);
            Label(Fight.hunt.run ? TEXT("6    Abandon Sentinel hunt") :
                TEXT("5    Hunt 2 Sentinels    +4,500 CR and 2 RP"), X, Y + 156, White, LabelFont);
            Label(FString::Printf(TEXT("Research points    %u"), Fight.points), X, Y + 186, Ice, LabelFont);
            Label(TEXT("Dock or fit within 120 m, at 8 m/s or less, 5 s after a hit."), X, Y + 220, Muted, LabelFont);
        }
        if (!Pilot->bStation)
        {
            Label(FString::Printf(TEXT("T  Pulse %s    /    F  Kite %s  %u    /    G  Rook %s  %u    %u/%u%s"),
                Tiers[Pilot->Pulse], Tiers[Pilot->Kite], Fight.rockets[Pilot->Kite], RookName, Available, Loaded,
                Fight.capacity, Fight.loading ? TEXT(" loading") : TEXT("")), Left, 228, White, LabelFont);
            Label(FString::Printf(TEXT("K and O cycle rockets    U unloads    /    Kite %.1f s     Rook %.1f s"),
                Fight.singleCooldown / 60., Fight.launcherCooldown / 60.), Left, 254, Muted, LabelFont);
            const auto& Reserves = Fight.boosts.groups;
            if (Reserves[DorbitFlight::LaserBoost].remaining || Reserves[DorbitFlight::RocketBoost].remaining ||
                Reserves[DorbitFlight::ShieldBoost].remaining || Reserves[DorbitFlight::EngineBoost].remaining)
                Label(FString::Printf(TEXT("Boosts    Lasers %u    Rockets %u    Shield %u s    Engines %u s"),
                    Reserves[DorbitFlight::LaserBoost].remaining, Reserves[DorbitFlight::RocketBoost].remaining,
                    Reserves[DorbitFlight::ShieldBoost].remaining, Reserves[DorbitFlight::EngineBoost].remaining),
                    Left, 366, Ice, LabelFont);
            if (Fight.hits || Fight.missed)
                Label(FString::Printf(TEXT("Rocket hits %u    /    Missed or lost %u"), Fight.hits, Fight.missed),
                    Left, 310, Muted, LabelFont);
            if (Pilot->WeaponUntil > FPlatformTime::Seconds())
            {
                using DorbitFlight::RocketResult;
                const TCHAR* Status = TEXT("Cannot fire");
                switch (Fight.rocketResult)
                {
                case RocketResult::Idle: Status = TEXT("Launcher ammunition changed"); break;
                case RocketResult::Unloaded: Status = TEXT("Launcher unloaded"); break;
                case RocketResult::Fired: Status = TEXT("Rocket away"); break;
                case RocketResult::Loading: Status = TEXT("Loading launcher"); break;
                case RocketResult::Unfitted: Status = TEXT("No launcher fitted"); break;
                case RocketResult::Cruise: Status = TEXT("Disengage cruise"); break;
                case RocketResult::InvalidTarget: Status = TEXT("Select a live target"); break;
                case RocketResult::Protection: Status = TEXT("Leave the protected area"); break;
                case RocketResult::Range: Status = TEXT("Target out of range"); break;
                case RocketResult::SingleCooldown:
                case RocketResult::LauncherCooldown: Status = TEXT("Weapon cooling down"); break;
                case RocketResult::NoSingleAmmo:
                case RocketResult::NoLauncherAmmo: Status = TEXT("No ammunition"); break;
                default: break;
                }
                Label(Status, Left, 282, Amber, KeyFont);
            }
        }
        if (Fight.hunt.run)
        {
            Label(FString::Printf(TEXT("Sentinels %u / %u    +%u CR    +%u RP%s"), Fight.hunt.progress,
                Fight.hunt.required, Fight.hunt.reward, Fight.hunt.research,
                Fight.hunt.progress == Fight.hunt.required ? TEXT("    Wallet full") : TEXT("")),
                Left, Pilot->bStation ? 460.f : 162.f, Ice, LabelFont);
        }
        if (FPlatformTime::Seconds() < Pilot->PayoutUntil)
            Label(Pilot->HuntReceipt, Left, Pilot->bStation ? 492.f : 194.f, Ice, KeyFont);
        if (FPlatformTime::Seconds() < Pilot->DeliveryUntil)
            Label(FString::Printf(TEXT("Foundry shipment delivered    +%u"), Pilot->DeliveredUnits),
                Left, Pilot->bStation ? 522.f : 338.f, Ice, KeyFont);
        if (Pilot->Action || (Fight.handled && FPlatformTime::Seconds() < Pilot->MessageUntil))
        {
            using DorbitFlight::StationResult;
            const TCHAR* Message = TEXT("Request declined");
            switch (StationResult(Fight.result))
            {
            case StationResult::Ok: Message = TEXT("Confirmed"); break;
            case StationResult::Duplicate: Message = TEXT("Already processed"); break;
            case StationResult::Busy: Message = TEXT("Please try again"); break;
            case StationResult::OutOfService: Message = TEXT("Move closer, stop and wait 5 s after a hit"); break;
            case StationResult::NoStoredLaser: Message = TEXT("No laser in storage"); break;
            case StationResult::SlotsFull: Message = TEXT("No open laser slot"); break;
            case StationResult::InsufficientCredits: Message = TEXT("Insufficient credits"); break;
            case StationResult::CatchingUp: Message = TEXT("Foundry catching up, try again shortly"); break;
            case StationResult::SkillMax: Message = TEXT("Skill complete"); break;
            case StationResult::SkillLocked: Message = TEXT("Complete the preceding skill first"); break;
            case StationResult::ResearchCap: Message = TEXT("30 levels spent. Reset to specialize differently."); break;
            case StationResult::NeedPoint: Message = TEXT("Complete a hunt to earn research points"); break;
            case StationResult::NeedStock: Message = TEXT("Insufficient Foundry materials"); break;
            case StationResult::NoSkills: Message = TEXT("Nothing researched yet"); break;
            case StationResult::InTransit: Message = TEXT("Wait for the shipment to arrive"); break;
            case StationResult::NoShipment: Message = TEXT("No active shipment"); break;
            case StationResult::NoTransport: Message = TEXT("Transport must be enabled and powered"); break;
            case StationResult::NoManifest: Message = TEXT("Select resources to send"); break;
            case StationResult::NoSpace: Message = TEXT("Not enough free cargo space"); break;
            case StationResult::QueueFull: Message = TEXT("Collector robot queue full"); break;
            case StationResult::NeedCargo: Message = TEXT("Not enough of this resource in cargo"); break;
            case StationResult::IncompatibleBoost: Message = TEXT("Select a compatible resource"); break;
            case StationResult::ConfirmBoost: Message = TEXT("Hold Shift with the group key to discard the current reserve"); break;
            case StationResult::ReserveFull: Message = TEXT("Boost reserve limit reached"); break;
            case StationResult::NoRecipe: Message = TEXT("This resource cannot be refined aboard ship"); break;
            case StationResult::NeedIngredients: Message = TEXT("Not enough ingredients in cargo"); break;
            case StationResult::RewardLaser: Message = TEXT("Tern V is a gate reward"); break;
            case StationResult::UnavailableGenerator: Message = TEXT("Unavailable in the shop"); break;
            case StationResult::SlotOccupied: Message = TEXT("Store the installed item first"); break;
            case StationResult::NoGenerator: Message = TEXT("None of this model in storage"); break;
            case StationResult::EmptySlot: Message = TEXT("That slot is empty"); break;
            case StationResult::MissingExtra: Message = TEXT("Equipment unavailable. Check your fitting."); break;
            case StationResult::ExtraFitted: Message = TEXT("Already fitted"); break;
            case StationResult::RobotStarted: Message = TEXT("Manual repair requested"); break;
            case StationResult::RobotStopped: Message = TEXT("Manual repair stopped"); break;
            case StationResult::Repaired: Message = TEXT("Hull is already repaired"); break;
            case StationResult::CombatLock: Message = TEXT("Wait five seconds outside combat"); break;
            case StationResult::HoldFull: Message = TEXT("Sell excess cargo before resetting"); break;
            case StationResult::FixedModule: Message = TEXT("Fixed module"); break;
            case StationResult::Building: Message = TEXT("Upgrade in progress"); break;
            case StationResult::MaxLevel: Message = TEXT("Maximum module level"); break;
            case StationResult::NeedBasic: Message = TEXT("Upgrade Basic first"); break;
            case StationResult::NeedOre: Message = TEXT("Insufficient raw ore"); break;
            case StationResult::NoJob: Message = TEXT("No active upgrade"); break;
            case StationResult::Unbuilt: Message = TEXT("Build this module first"); break;
            case StationResult::RackFitted: Message = TEXT("Already fitted"); break;
            case StationResult::MissingRack: Message = TEXT("Buy a launcher first"); break;
            case StationResult::HuntActive: Message = TEXT("Hunt already active"); break;
            case StationResult::NoHunt: Message = TEXT("No active hunt"); break;
            case StationResult::Docked: Message = TEXT("Launch before requesting repairs"); break;
            case StationResult::Empty: Message = TEXT("Cargo hold empty"); break;
            case StationResult::WalletFull: Message = TEXT("Credit limit reached"); break;
            case StationResult::AmmoFull: Message = TEXT("Ammunition limit reached"); break;
            case StationResult::Dead: Message = TEXT("Wait for rescue"); break;
            default: break;
            }
            Label(Pilot->Action ? TEXT("Sending request") : Message, Left, Pilot->bStation ? 424.f : 132.f, Amber, KeyFont);
        }
    }
    if (Fight.rescue)
        Label(FString::Printf(TEXT("Rescue in %d s"), (Fight.rescue + 59) / 60), W * .5f, 130, Amber, KeyFont, .5f);
    const auto Contact = [&](DorbitFlight::Point Point, const FString& Text, FLinearColor Color)
    {
        const FVector Where(Point.x, Point.y, Point.z);
        FVector2D Pixel;
        if (PC->ProjectWorldLocationToScreen(Where, Pixel, true) && Pixel.X > 0 && Pixel.X < Canvas->SizeX &&
            Pixel.Y > 0 && Pixel.Y < Canvas->SizeY)
            Label(Text, Pixel.X / Scale, Pixel.Y / Scale, Color, KeyFont, .5f);
        else Bearing(Where, Color, 24.f);
    };
    if (Fight.inFlight)
        Contact(Fight.projectile, FString::Printf(TEXT("ROCKET  /  %02u"), Fight.projectileTarget), Ice);
    if (!Combat.bAnchored) return;
    const auto& Focus = Fight.contacts[Combat.Focus - 1];
    bool bVisible = false, bObscured = false;
    for (const auto& Unit : Fight.contacts)
    {
        const auto& Stats = DorbitFlight::MapOneContacts[Unit.id - 1].stats();
        const TCHAR* Attack = Unit.species == DorbitFlight::Species::Scout ? TEXT("CHARGE") :
            Unit.species == DorbitFlight::Species::Heavy ? TEXT("FAN") : TEXT("LANCE");
        if (!Fight.rescue && Unit.warning)
        {
            const bool bLocked = Unit.phase == DorbitFlight::LancePhase::Locked;
            Label(FString::Printf(TEXT("%s %02u   /   %s %s"), UTF8_TO_TCHAR(Stats.model), Unit.id, Attack,
                bLocked ? TEXT("LOCKED   /   X to evade") : TEXT("aiming   /   Wait for lock")),
                W * .5f, 130, Amber, KeyFont, .5f);
        }
        for (int32 I = 0; I < 3; ++I)
            if (Unit.incoming & (1u << I)) Contact(Unit.bolts[I], Attack, Amber);
        if (Unit.loot)
        {
            const FVector Drop(Unit.drop.x, Unit.drop.y, Unit.drop.z);
            Contact(Unit.drop, FString::Printf(TEXT("Cargo %u   %s   /   Fly within 12 m"), Unit.loot,
                *FlightRange(FVector::Distance(Origin, Drop))), Ice);
        }
        if (Unit.respawn) continue;
        FVector2D Screen;
        float Radius;
        const bool bSeen = Pilot->ProjectContact(*PC, Unit.id, Screen, Radius);
        if (Unit.id == Combat.Focus)
        {
            bVisible = bSeen;
            bObscured = !bSeen && Radius > 0.f;
        }
        if (!bSeen) continue;
        const bool bLocked = Unit.id == Combat.Selected;
        const bool bHostile = Unit.target == Drive.Ship.id;
        const auto Color = bHostile ? FLinearColor(1.f, .31f, .12f) : Unit.id == Combat.Focus ? Amber : Muted;
        const FVector2D Centre = Screen / Scale;
        const float R = Radius / Scale + (bLocked ? 10.f : 5.f);
        const float Arm = bLocked ? 15.f : 9.f;
        for (int32 DX : {-1, 1})
        {
            for (int32 DY : {-1, 1})
            {
                const FVector2D Corner = Centre + FVector2D(DX * R, DY * R);
                Stroke(Corner, Corner - FVector2D(DX * Arm, 0), Color, 2.f);
                Stroke(Corner, Corner - FVector2D(0, DY * Arm), Color, 2.f);
            }
            if (bLocked)
                Stroke(Centre + FVector2D(DX * R, 0), Centre + FVector2D(DX * (R + 9), 0), Amber, 2.f);
        }
        Label(FString::Printf(TEXT("%s %02u"), UTF8_TO_TCHAR(Stats.model), Unit.id),
            Centre.X, Centre.Y - R - 14, Color, LabelFont, .5f);
    }

    const auto& Stats = DorbitFlight::MapOneContacts[Combat.Focus - 1].stats();
    const FString ContactName = FString::Printf(TEXT("%s %02u"), UTF8_TO_TCHAR(Stats.model), Combat.Focus).ToUpper();
    if (Focus.respawn)
    {
        Label(ContactName + TEXT(" DESTROYED") + (Focus.share ? FString::Printf(TEXT("   +%u CR"), Focus.share) : FString()),
            Right, Base - 29, Amber, KeyFont, 1.f);
        Label(FString::Printf(TEXT("Respawn %u s    Kills %u    /    Tab for next"), (Focus.respawn + 59) / 60,
            Fight.kills), Right, Base, White, LabelFont, 1.f);
        return;
    }
    const FVector Target = Pilot->Sector->TargetPosition(Combat.Focus);
    if (!bVisible && !bObscured) Bearing(Target, Amber, bNavigating ? 36.f : 0.f);
    const float ContactX = Right - 310;
    const float Heading = Base - (Combat.Selected ? 82 : 29);
    Label(Combat.Selected ? ContactName + TEXT("   /   LOCK") : ContactName, ContactX, Heading, Amber, KeyFont);
    Label(FlightRange(FVector::Distance(Target, Origin)), Right, Heading, White, KeyFont, 1.f);
    if (!Combat.Selected)
    {
        const TCHAR* Action = bVisible ? TEXT("Tab or click to lock    /    Y to browse") :
            (bObscured ? TEXT("Obscured    /    Y to browse") : TEXT("Turn toward contact    /    Y to browse"));
        Label(Action, ContactX, Base, White, LabelFont);
        return;
    }

    const auto Health = [&](const TCHAR* Name, float Y, float Value, float Max, FLinearColor Color)
    {
        Label(Name, ContactX, Y, Color, LabelFont);
        Meter(ContactX + 68, Y, 160, Value / Max, Color);
        Label(FString::Printf(TEXT("%.0f"), Value), Right, Y, Color, KeyFont, 1.f);
    };
    Health(TEXT("Shield"), Base - 54, Focus.shield, float(Stats.shield), Ice);
    Health(TEXT("Hull"), Base - 30, Focus.hull, float(Stats.hull), White);
    Label(TEXT("Space"), ContactX, Base, White, KeyFont);
    Label(LaserStatus(Fight.volley), ContactX + 68, Base, Combat.bAuto ? Amber : Muted, LabelFont);
}
