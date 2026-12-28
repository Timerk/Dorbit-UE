#include "FlightPilot.h"

#include "FlightCore.h"
#include "CampaignGuide.h"
#include "AssaultHUD.h"
#include "RollCallHUD.h"
#include "EngineeringHUD.h"
#include "GateNavigation.h"
#include "PilotAccount.h"
#include "FlightLink.h"
#include "IssuedFlightCheck.h"
#include "MenuSessionCheck.h"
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
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"

namespace
{
constexpr int32 StoryDestination = 10000;
constexpr int32 JobDestination = 10001;
constexpr int32 RiftWaypoint = 10002;
constexpr int32 FieldWaypoint = 100;
constexpr int32 EmitterWaypoint = 200;
bool IsEmitter(int32 Id) { return Id >= EmitterWaypoint && Id < EmitterWaypoint + 3; }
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
    const bool bOnline = FParse::Value(FCommandLine::Get(), TEXT("FlightServer="), Server);
#if WITH_EDITOR
    FString Mode;
    if (FParse::Value(FCommandLine::Get(), TEXT("DorbitSession="), Mode))
    {
        SessionCheck = MakeShared<FMenuSessionCheck>();
        if (!SessionCheck->Start(Mode, bOnline)) return;
    }
    if (FParse::Value(FCommandLine::Get(), TEXT("DorbitIssued="), Mode))
    {
        IssuedCheck = MakeShared<FIssuedFlightCheck>();
        if (!IssuedCheck->Start(Mode, Server)) return;
    }
#endif
    if (bOnline) Link = MakeShared<FFlightLink>(Server);
    if (FFlightLink::IsWingman()) return;
    Menu.Load(FFlightMenu::SettingsPath());
    // The editor import commandlet creates this asset after module startup.
    HullMesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Trial/Waymark.Waymark")));
    bTrial = FParse::Param(FCommandLine::Get(), TEXT("DorbitSmoke")) ||
        FParse::Param(FCommandLine::Get(), TEXT("DorbitTour"));
    const bool bJourney = FParse::Param(FCommandLine::Get(), TEXT("DorbitJourney")) ||
        FParse::Param(FCommandLine::Get(), TEXT("DorbitReturn"));
    bCrewCheck = FParse::Param(FCommandLine::Get(), TEXT("DorbitCrew")) ||
        FParse::Param(FCommandLine::Get(), TEXT("DorbitCrewReturn"));
    const bool bPair = FParse::Param(FCommandLine::Get(), TEXT("DorbitPairTest"));
    bCampaign = !bTrial && !bJourney && !bPair;
    MainMenu.bProbe = FParse::Param(FCommandLine::Get(), TEXT("DorbitMenu"));
    if (!Link && bCampaign && !bCrewCheck && FApp::CanEverRender() &&
        (IsMenuCheck() || (!FApp::IsUnattended() && GetWorld()->WorldType == EWorldType::Game)))
    {
        MainMenu.Load(Menu.Path.IsEmpty() ? FString() : FFlightLink::ProfileRoot(false) / TEXT("Server.txt"));
        TourPose(FVector::ZeroVector, FRotator::ZeroRotator);
        return;
    }
    if (!Link && !bTrial) OpenGuest();
    ResetFlight();
}

bool AFlightPilot::IsMenuCheck() const
{
#if WITH_EDITOR
    if (SessionCheck) return true;
#endif
    return MainMenu.bProbe;
}

void AFlightPilot::OpenGuest()
{
    const bool bJourney = FParse::Param(FCommandLine::Get(), TEXT("DorbitJourney")) ||
        FParse::Param(FCommandLine::Get(), TEXT("DorbitReturn"));
    const bool bAutomation = bCrewCheck || bJourney || IsMenuCheck();
    FString Root = FFlightLink::ProfileRoot(bAutomation) /
        (bAutomation ? TEXT("Automation") : TEXT("Offline"));
    if (bCrewCheck) Root /= TEXT("Crew");
    if (IsMenuCheck()) Root /= TEXT("Menu");
    // Two editor launches share a fresh profile without touching an earlier run.
    uint64 JourneyId = 0;
    if (bAutomation && FParse::Value(FCommandLine::Get(), TEXT("DorbitJourneyId="), JourneyId))
        Root /= LexToString(JourneyId);
    const FString Path = Root / TEXT("guest.profile");
    Guest = MakeShared<DorbitFlight::PilotAccount>();
    bSaveError = !IFileManager::Get().MakeDirectory(*Root, true) ||
        !Guest->open(TCHAR_TO_UTF8(*Path), DorbitFlight::ProfileKind::Offline);
    // The packaged hunt and its return/route check use the original solo script.
    if (!bJourney && !bSaveError)
    {
        EscortMesh = NewObject<UStaticMeshComponent>(this);
        EscortMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        EscortMesh->SetStaticMesh(HullMesh->GetStaticMesh());
        EscortMesh->SetVisibility(false);
        EscortMesh->RegisterComponent();
    }
}

void AFlightPilot::EndPlay(const EEndPlayReason::Type Reason)
{
    if (Guest && Solo && !bSaveError && !Guest->settle(Solo->pilot(0), true))
    {
        UE_LOG(LogTemp, Error, TEXT("Cannot save remaining guest ammunition and boosts on exit"));
    }
    Joining.Reset();
#if WITH_EDITOR
    IssuedCheck.Reset();
    SessionCheck.Reset();
#endif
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
    bRadioReady = false;
    if (!Link)
    {
        Solo = MakeUnique<DorbitFlight::SectorWorld>();
        if (EscortMesh)
        {
            Escort = MakeUnique<DorbitFlight::OfflineWingman>();
            if (!Menu.Path.IsEmpty()) GConfig->GetBool(TEXT("Dorbit.Offline"), TEXT("Wingman"), Escort->enabled, GGameUserSettingsIni);
            EscortShots = 0;
            bEscortPulse = false;
            EscortMesh->SetVisibility(false);
        }
        // The packaged journey needs a repeatable drop to fund the third
        // laser, repair, ammunition and a collector robot in one hunt.
        Solo->seed(FParse::Param(FCommandLine::Get(), TEXT("DorbitJourney")) ? 5489u : FPlatformTime::Cycles());
        Solo->setGallery(FParse::Param(FCommandLine::Get(), TEXT("DorbitSmoke")) ||
            FParse::Param(FCommandLine::Get(), TEXT("DorbitTour")));
        Solo->bind(0, 1);
        if (Guest) Guest->equip(Solo->pilot(0), true);
        Combat.View = Solo->view(0);
        if (Guest) Guest->describe(Combat.View);
    }
    Waypoint = DestinationIndex = INDEX_NONE;
    DisplayedMap = 0;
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
    Drive.Ship.model = Combat.View.yard.active;
    if (Guest) Drive.Ship.speed = Solo->pilot(0).generators.speedCm();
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
    if (Sector.IsValid() && Id && Id <= Combat.View.contactCount(Drive.Ship.map) && !Combat.View.contacts[Id - 1].respawn)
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
    const double Size = 375.0 * DorbitFlight::ContactCatalog[uint32(Combat.View.contacts[Id - 1].species)].scale / 1.15;
    Radius = FMath::Clamp(Size * FocalLength / Depth, 12.0, Height * 0.25);
    return ClearSight(Eye, Target);
}

// M cycles the connected sectors. Keep the final destination selected
// across jumps, with P guiding only to the next physical gate.
void AFlightPilot::ChooseGate()
{
    using namespace DorbitFlight::SectorRoutes;
    Drive.CancelRoute();
    Waypoint = INDEX_NONE;
    if (DorbitFlight::GalaxyGates::find(Drive.Ship.map))
    {
        Waypoint = RiftWaypoint;
        return;
    }
    if (DestinationIndex == INDEX_NONE) return;
    const auto* Hop = firstHop(Drive.Ship.map, Sectors[DestinationIndex].id);
    if (!Hop)
    {
        DestinationIndex = INDEX_NONE;
        return;
    }
    Waypoint = int32(UE_ARRAY_COUNT(Waypoints)) + int32(Hop - Gates.data());
}

FVector AFlightPilot::WaypointPosition() const
{
    if (Waypoint == RiftWaypoint)
    {
        const auto* Portal = DorbitFlight::GalaxyGates::portal(Drive.Ship.map, Combat.View.gate.openMap());
        if (!Portal) return Drive.Position();
        const auto& P = Portal->position;
        return FVector(P.x, P.y, P.z);
    }
    if (IsEmitter(Waypoint))
    {
        const auto V = DorbitFlight::Assault::Emitters[Waypoint - EmitterWaypoint].point;
        return FVector(V.x, V.y, V.z);
    }
    if (Waypoint >= FieldWaypoint)
    {
        const auto V = DorbitFlight::Expedition::location(Drive.Ship.map, Waypoint - FieldWaypoint);
        return FVector(V.x, V.y, V.z);
    }
    const int32 RouteIndex = Waypoint - int32(UE_ARRAY_COUNT(Waypoints));
    if (RouteIndex < 0) return AFlightSector::MapPoint(Waypoints[Waypoint].GodotMetres);
    const auto& Point = DorbitFlight::SectorRoutes::Gates[RouteIndex].position;
    return FVector(Point.x, Point.y, Point.z);
}

FString AFlightPilot::WaypointName() const
{
    using namespace DorbitFlight::SectorRoutes;
    if (Waypoint == RiftWaypoint)
    {
        if (Drive.Ship.map) return TEXT("Exit to M1");
        const auto* Gate = DorbitFlight::GalaxyGates::find(Combat.View.gate.openMap());
        return Gate ? FString(UTF8_TO_TCHAR(Gate->name)) : FString();
    }
    if (IsEmitter(Waypoint))
        return FString(TEXT("Emitter ")) + UTF8_TO_TCHAR(DorbitFlight::Assault::Emitters[Waypoint - EmitterWaypoint].name);
    if (Waypoint >= FieldWaypoint)
    {
        const auto* Name = DorbitFlight::Expedition::name(Drive.Ship.map, Waypoint - FieldWaypoint);
        return UTF8_TO_TCHAR(Name);
    }
    const int32 RouteIndex = Waypoint - int32(UE_ARRAY_COUNT(Waypoints));
    if (RouteIndex < 0) return Waypoints[Waypoint].Name;
    const auto* Next = find(Gates[RouteIndex].destination);
    return FString::Printf(TEXT("Gate to %s"), UTF8_TO_TCHAR(Next->name));
}

void AFlightPilot::StationInput(APlayerController& PC)
{
    using namespace DorbitFlight;
    if (bTrial && !Link) return;
    if (Link && !Link->Ready()) return;
    if (bCampaign && PC.WasInputKeyJustPressed(EKeys::PageUp))
    {
        bStation = !bStation || Panel != EServicePanel::RollCall;
        Panel = EServicePanel::RollCall;
        JobBoard.select(Combat.View.jobs.state.tracked < 0 ? JobBoard.selected : Combat.View.jobs.state.tracked);
        Combat.bAuto = false;
    }
    if (bCampaign && PC.WasInputKeyJustPressed(EKeys::L))
    {
        bStation = !bStation || Panel != EServicePanel::Journal;
        Panel = EServicePanel::Journal;
        JournalPage = Combat.View.campaign.state.step;
        ConfirmChapter = INDEX_NONE;
        Combat.bAuto = false;
    }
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
        Panel = Panel >= EServicePanel::Count ? EServicePanel::Services :
            EServicePanel((uint8(Panel) + 1) % uint8(EServicePanel::Count));
        if (Panel == EServicePanel::Journal && !bCampaign) Panel = EServicePanel::Services;
        if (Panel == EServicePanel::RollCall)
            JobBoard.select(Combat.View.jobs.state.tracked < 0 ? JobBoard.selected : Combat.View.jobs.state.tracked);
        JournalPage = Combat.View.campaign.state.step;
        ConfirmChapter = INDEX_NONE;
    }
    if (bStation && PC.WasInputKeyJustPressed(EKeys::Zero))
    {
        Workshop = {};
        const auto Active = Combat.View.yard.active;
        Workshop.selected = Engineering::key({1, Active, 0});
        if (Panel == EServicePanel::Lasers || Panel == EServicePanel::Generators)
        {
            const bool bLaser = Panel == EServicePanel::Lasers;
            const auto Fit = shipLoadout(ownerProfile(Combat.View), Active);
            const auto Slot = bLaser ? LaserSlot : SlotIndex;
            const auto Model = bLaser ? Fit.lasers[Slot] : Fit.generators[Slot];
            if (bLaser ? Model != 0 : Model != Generators::Empty)
                Workshop.selected = Engineering::key({Engineering::modelId(bLaser, Model), Active, Slot});
        }
        Panel = EServicePanel::Engineering;
        return;
    }
    if (bStation && Panel == EServicePanel::Services && PC.WasInputKeyJustPressed(EKeys::Seven))
        Panel = EServicePanel::Shipyard;
    if (bStation && Panel == EServicePanel::Services && PC.WasInputKeyJustPressed(EKeys::Eight))
        Panel = EServicePanel::Hunts;
    if (bStation && Panel == EServicePanel::Services && PC.WasInputKeyJustPressed(EKeys::Nine))
        Panel = EServicePanel::Galaxy;
    if (PC.WasInputKeyJustPressed(EKeys::Enter)) Action = Drive.Ship.docked ? Launch : Dock;
    else if (PC.WasInputKeyJustPressed(EKeys::R)) Action = Repair;
    else if (!bStation && PC.WasInputKeyJustPressed(EKeys::J))
        Action = uint32(StationAction::Jump);
    else if (bStation && Panel == EServicePanel::Engineering)
    {
        const auto Inventory = ownerProfile(Combat.View);
        const int Direction = PC.WasInputKeyJustPressed(EKeys::Up) ? -1 : PC.WasInputKeyJustPressed(EKeys::Down) ? 1 : 0;
        const auto Item = Workshop.find(Inventory, Direction);
        if (!Item.model) return;
        Workshop.selected = Engineering::key(Item);
        if (Direction)
        {
            Workshop.preview = Engineering::MaxLevel;
            Workshop.alternate = false;
            return;
        }
        if (!Item.grade)
        {
            if (PC.WasInputKeyJustPressed(EKeys::Left)) Workshop.alternate = false;
            if (PC.WasInputKeyJustPressed(EKeys::Right)) Workshop.alternate = true;
        }
        const auto Current = Engineering::level(Item.grade);
        if (PC.WasInputKeyJustPressed(EKeys::Three))
            Workshop.preview = Workshop.rank(Item) == Engineering::MaxLevel ? Current + 1 : Workshop.rank(Item) + 1;
        if (PC.WasInputKeyJustPressed(EKeys::One) && Current < Engineering::MaxLevel)
        {
            Action = uint32(StationAction::Engineer);
            WorkshopOrder = Item.order(Workshop.target(Item));
        }
        else if (PC.WasInputKeyJustPressed(EKeys::Two) && Item.ship == Engineering::Storage)
        {
            const auto Free = Workshop.freeSlot(Inventory, Item);
            if (Free == Engineering::Slots) return;
            Action = uint32(StationAction::FitCopy);
            WorkshopOrder = Item.order(Free);
        }
    }
    else if (bStation && Panel == EServicePanel::Galaxy)
    {
        if (PC.WasInputKeyJustPressed(EKeys::Up)) GateIndex = (GateIndex + 2) % 3;
        if (PC.WasInputKeyJustPressed(EKeys::Down)) GateIndex = (GateIndex + 1) % 3;
        if (PC.WasInputKeyJustPressed(EKeys::One)) Action = uint32(StationAction::GateSignal) + GateIndex;
        else if (PC.WasInputKeyJustPressed(EKeys::Two)) Action = uint32(StationAction::GateAssemble) + GateIndex;
        else if (PC.WasInputKeyJustPressed(EKeys::Three) && Combat.View.gate.openMap())
        {
            bStation = false;
            DestinationIndex = Drive.Ship.map ? 0 : INDEX_NONE;
            ChooseGate();
            if (!Drive.Ship.map) Waypoint = RiftWaypoint;
        }
    }
    else if (bStation && Panel == EServicePanel::Shipyard)
    {
        constexpr uint32 Models = uint32(ShipCatalog.size());
        if (PC.WasInputKeyJustPressed(EKeys::Up)) ShipIndex = (ShipIndex + Models - 1) % Models;
        if (PC.WasInputKeyJustPressed(EKeys::Down)) ShipIndex = (ShipIndex + 1) % Models;
        if (PC.WasInputKeyJustPressed(EKeys::Left) || PC.WasInputKeyJustPressed(EKeys::Right))
            ShipIndex = (ShipIndex + Models / 2) % Models;
        if (PC.WasInputKeyJustPressed(EKeys::Home)) ShipIndex = Combat.View.yard.active;
        if (PC.WasInputKeyJustPressed(EKeys::One)) Action = uint32(StationAction::BuyShip) + ShipIndex;
        else if (PC.WasInputKeyJustPressed(EKeys::Two)) Action = uint32(StationAction::SwitchShip) + ShipIndex;
    }
    else if (bStation && Panel == EServicePanel::Hunts)
    {
        if (PC.WasInputKeyJustPressed(EKeys::Up)) HuntBoard.move(-1);
        if (PC.WasInputKeyJustPressed(EKeys::Down)) HuntBoard.move(1);
        if (PC.WasInputKeyJustPressed(EKeys::Right)) HuntBoard.nextActive(Combat.View);
        if (PC.WasInputKeyJustPressed(EKeys::Five)) Action = HuntBoard.action(false);
        else if (PC.WasInputKeyJustPressed(EKeys::Six)) Action = HuntBoard.action(true);
    }
    else if (bStation && Panel == EServicePanel::RollCall)
    {
        if (PC.WasInputKeyJustPressed(EKeys::Up)) JobBoard.select(JobBoard.selected - 1);
        if (PC.WasInputKeyJustPressed(EKeys::Down)) JobBoard.select(JobBoard.selected + 1);
        const int32 Key = PC.WasInputKeyJustPressed(EKeys::One) ? 1 :
            PC.WasInputKeyJustPressed(EKeys::Two) ? 2 : PC.WasInputKeyJustPressed(EKeys::Three) ? 3 : 0;
        if (Key) Action = JobBoard.press(Combat.View.jobs.state, Key);
    }
    else if (bStation && Panel == EServicePanel::Journal)
    {
        const auto Story = Combat.View.campaign.state;
        if (PC.WasInputKeyJustPressed(EKeys::Up)) JournalPage = FMath::Max(0, FMath::Min(JournalPage, Campaign::Count - 1) - 1);
        if (PC.WasInputKeyJustPressed(EKeys::Down)) JournalPage = FMath::Min(int32(Story.step), JournalPage + 1);
        if (PC.WasInputKeyJustPressed(EKeys::End)) JournalPage = Story.step;
        if (JournalPage != Story.step || !Story.current())
        {
            ConfirmChapter = INDEX_NONE;
            return;
        }
        if (Story.current()->type == Campaign::Type::Deliver && PC.WasInputKeyJustPressed(EKeys::One))
            Action = uint32(StationAction::DeliverStory);
        if (Story.canSkip() && PC.WasInputKeyJustPressed(EKeys::Two))
        {
            const int32 Chapter = Campaign::chapter(Story.step);
            if (ConfirmChapter == Chapter && (PC.IsInputKeyDown(EKeys::LeftShift) || PC.IsInputKeyDown(EKeys::RightShift)))
            {
                Action = uint32(Chapter ? StationAction::SkipGroundwork : StationAction::SkipFoothold);
                ConfirmChapter = INDEX_NONE;
            }
            else ConfirmChapter = Chapter;
        }
    }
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
        const auto CapacityUnits = shipHold(View);
        const uint32 Space = CapacityUnits - FMath::Min(Used, CapacityUnits);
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
        const auto Slots = ShipCatalog[Combat.View.yard.active].lasers;
        if (PC.WasInputKeyJustPressed(EKeys::Left)) LaserSlot = (LaserSlot + Slots - 1) % Slots;
        if (PC.WasInputKeyJustPressed(EKeys::Right)) LaserSlot = (LaserSlot + 1) % Slots;
        if (PC.WasInputKeyJustPressed(EKeys::One))
            Action = uint32(StationAction::BuyLaser) + LaserIndex;
        if (PC.WasInputKeyJustPressed(EKeys::Two))
            Action = uint32(slotAction(true, LaserSlot, false, LaserIndex));
        if (PC.WasInputKeyJustPressed(EKeys::Three))
            Action = uint32(slotAction(true, LaserSlot, true));
    }
    else if (bStation && Panel == EServicePanel::Generators)
    {
        if (PC.WasInputKeyJustPressed(EKeys::Up)) GeneratorIndex = (GeneratorIndex + 13) % 14;
        if (PC.WasInputKeyJustPressed(EKeys::Down)) GeneratorIndex = (GeneratorIndex + 1) % 14;
        const auto Slots = ShipCatalog[Combat.View.yard.active].generators;
        if (PC.WasInputKeyJustPressed(EKeys::Left)) SlotIndex = (SlotIndex + Slots - 1) % Slots;
        if (PC.WasInputKeyJustPressed(EKeys::Right)) SlotIndex = (SlotIndex + 1) % Slots;
        if (PC.WasInputKeyJustPressed(EKeys::One))
            Action = uint32(StationAction::BuyGenerator) + GeneratorIndex;
        if (PC.WasInputKeyJustPressed(EKeys::Two))
            Action = uint32(slotAction(false, SlotIndex, false, GeneratorIndex));
        if (PC.WasInputKeyJustPressed(EKeys::Three))
            Action = uint32(slotAction(false, SlotIndex, true));
    }
    else if (bStation && Panel == EServicePanel::Extras)
    {
        const auto& Kit = Combat.View.kit;
        const bool bConfirm = PC.IsInputKeyDown(EKeys::LeftShift) || PC.IsInputKeyDown(EKeys::RightShift);
        if (PC.WasInputKeyJustPressed(EKeys::Left) || PC.WasInputKeyJustPressed(EKeys::Right))
            bUtilities = !bUtilities;
        if (bUtilities)
        {
            if (PC.WasInputKeyJustPressed(EKeys::Up)) UtilityIndex = (UtilityIndex + 3) % 4;
            if (PC.WasInputKeyJustPressed(EKeys::Down)) UtilityIndex = (UtilityIndex + 1) % 4;
            const auto& Stock = Combat.View.utilities;
            const auto& Fit = Stock.hulls[Combat.View.yard.active];
            if (PC.WasInputKeyJustPressed(EKeys::One) && (bConfirm || !Stock.owned[UtilityIndex]))
                Action = uint32(StationAction::BuyUtility) + UtilityIndex;
            else if (PC.WasInputKeyJustPressed(EKeys::Two)) Action = uint32(StationAction::FitUtility) + UtilityIndex;
            else if (PC.WasInputKeyJustPressed(EKeys::Three)) Action = uint32(StationAction::StoreUtility) + UtilityIndex;
            else if (PC.WasInputKeyJustPressed(EKeys::Four))
            {
                if (UtilityIndex == 2) Action = uint32((Fit.enabled & Utilities::Ammo) ?
                    StationAction::DisableAmmo : StationAction::EnableAmmo);
                if (UtilityIndex == 3) Action = uint32((Fit.enabled & Utilities::Boost) ?
                    StationAction::DisableBoost : StationAction::EnableBoost);
            }
            else if (PC.WasInputKeyJustPressed(EKeys::Five) && UtilityIndex == 2)
                Action = uint32(StationAction::SelectPulseI) + (Fit.pulse + 1) % 3;
        }
        else
        {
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
    if (abandonHunt(StationAction(Action)))
    {
        const auto* Run = Hunts::find(Combat.View, Hunts::offer(StationAction(Action)).species);
        if (!Run)
        {
            Action = 0;
            return;
        }
        OrderedBatches = Run->run;
    }
    if (Action == uint32(StationAction::Jump))
    {
        const auto* Gate = GalaxyGates::departure(Drive.Ship, Combat.View.gate.openMap());
        if (!Gate && (!bCampaign || Expedition::endpoint(Drive.Ship) < 0))
        {
            Action = 0;
            return;
        }
        // The same sector ID requests a local relay. The authority picks
        // the other endpoint and formation slot from the current pose.
        OrderedBatches = 1 + (Gate ? Gate->destination : Drive.Ship.map);
    }
    Request = Combat.View.handled + 1;
    Transaction = Combat.View.revision + 1;
}

void AFlightPilot::PollInput(APlayerController& PC, float Seconds)
{
    Menu.SampleFrames(FPlatformTime::Seconds());
    const bool bLaunching = MainMenu.bEnabled && PollLaunch(PC, Seconds);
    // Keep draining a withdrawal even when a pending invite is acknowledged
    // after the main menu opens. Only the menu may consume input then.
    const bool bTrading = Link && Link->Ready() && (!Menu.bOpen || bLaunching) && TradeInput(PC, bLaunching);
    const bool bIdle = bLaunching || bTrading || Menu.Poll(PC, !bStation && !Drive.Navigator.enabled());
    const bool bDrag = !bIdle && PC.IsInputKeyDown(EKeys::RightMouseButton);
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
        PendingLook += Menu.Look(PC.PlayerInput->GetRawKeyValue(EKeys::MouseX),
            PC.PlayerInput->GetRawKeyValue(EKeys::MouseY));
    }
    if (bIdle)
    {
        Drive.CancelRoute();
        Drive.EvadeRequest = 0;
        Combat.bAuto = false;
        PendingLook = FVector2D::ZeroVector;
        if (bLaunching && !Link) return;
        DorbitFlight::Input Idle;
        Idle.yaw = Drive.Ship.yaw;
        Idle.pitch = Drive.Ship.pitch;
        Fly(Idle, Seconds);
        HullMesh->SetRelativeRotation(FRotator::ZeroRotator);
        HullMesh->SetWorldLocation(GetActorLocation() + Drive.Presentation());
        if (Sector.IsValid()) Sector->SetDrive(HullMesh->GetComponentTransform(), 0, false);
        return;
    }

    if (PC.WasInputKeyJustPressed(EKeys::H)) bHideHUD = !bHideHUD;
    if (Escort && PC.WasInputKeyJustPressed(EKeys::BackSpace))
    {
        Escort->enabled = !Escort->enabled;
        if (!Menu.Path.IsEmpty())
        {
            GConfig->SetBool(TEXT("Dorbit.Offline"), TEXT("Wingman"), Escort->enabled, GGameUserSettingsIni);
            GConfig->Flush(false, GGameUserSettingsIni);
        }
    }
    if (PC.WasInputKeyJustPressed(EKeys::C))
    {
        bInspect = !bInspect;
        OrbitYaw = 28.f;
    }
    if (bDrag) bInspect = false;
    if (bInspect && !Menu.bReducedMotion) OrbitYaw = FMath::Fmod(OrbitYaw + 15.f * Seconds, 360.f);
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
    if (!bTrial && !bStation && PC.WasInputKeyJustPressed(EKeys::M))
    {
        const auto& Sectors = DorbitFlight::SectorRoutes::Sectors;
        ++DestinationIndex;
        if (DestinationIndex < int32(Sectors.size()) && Sectors[DestinationIndex].id == Drive.Ship.map)
            ++DestinationIndex;
        if (DestinationIndex >= int32(Sectors.size())) DestinationIndex = INDEX_NONE;
        ChooseGate();
    }
    if (PC.WasInputKeyJustPressed(EKeys::N))
    {
        Drive.CancelRoute();
        DestinationIndex = INDEX_NONE;
        const int32 FirstGate = int32(UE_ARRAY_COUNT(Waypoints));
        if (DorbitFlight::GalaxyGates::find(Drive.Ship.map))
            Waypoint = Waypoint == RiftWaypoint ? INDEX_NONE : RiftWaypoint;
        else if (!bCampaign && !Drive.Ship.map)
        {
            if (Waypoint == RiftWaypoint) Waypoint = 0;
            else if (Waypoint == INDEX_NONE && Combat.View.gate.openMap()) Waypoint = RiftWaypoint;
            else Waypoint = Waypoint + 1 >= FirstGate ? INDEX_NONE : Waypoint + 1;
        }
        else
        {
            namespace Field = DorbitFlight::Expedition;
            const auto Map = Drive.Ship.map;
            TArray<int32, TInlineAllocator<12>> Stops;
            if (!Map)
            {
                if (Combat.View.assault.visible(Combat.View.campaign.state.step))
                    for (int32 I = 0; I < 3; ++I) Stops.Add(EmitterWaypoint + I);
                if (Combat.View.gate.openMap()) Stops.Add(RiftWaypoint);
                Stops.Append({0, 1, 2, 3});
            }
            else
            {
                const auto& Gates = DorbitFlight::SectorRoutes::Gates;
                for (int32 I = 0; I < int32(Gates.size()); ++I)
                    if (Gates[I].source == Map) Stops.Add(FirstGate + I);
            }
            if (bCampaign)
            {
                const auto& Log = Combat.View.expedition;
                Stops.Add(FieldWaypoint + Field::Hub);
                if (Log.stages[Map] >= 2) Stops.Add(FieldWaypoint + Field::Beacon);
                for (int32 I = 0; I < Field::Hub; ++I)
                    if (Log.state.located(Field::index(Map), I)) Stops.Add(FieldWaypoint + I);
                if (Log.state.search(Field::index(Map))) Stops.Add(FieldWaypoint + Field::Search);
            }
            const int32 Next = Stops.Find(Waypoint) + 1;
            Waypoint = Stops.IsValidIndex(Next) ? Stops[Next] : INDEX_NONE;
        }
    }
    const bool bTab = PC.WasInputKeyJustPressed(EKeys::Tab);
    const bool bClick = !bDrag && PC.WasInputKeyJustPressed(EKeys::LeftMouseButton);
    if (!bStation && !Drive.Ship.docked && (!Link || Link->Ready()) && !Combat.View.rescue)
    {
        const uint32 Count = Combat.View.contactCount(Drive.Ship.map);
        if (PC.WasInputKeyJustPressed(EKeys::Y))
        {
            // Browse even off-screen bearings, without granting a firing lock.
            Combat.Selected = 0;
            Combat.bAuto = false;
            for (uint32 I = 0; I < Count; ++I)
            {
                Combat.Focus = Combat.Focus % Count + 1;
                if ((!DorbitFlight::GalaxyGates::find(Drive.Ship.map) && Combat.Focus <= DorbitFlight::ContactCount) ||
                    !Combat.View.contacts[Combat.Focus - 1].respawn) break;
            }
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
    else if (bCampaign && PC.WasInputKeyJustPressed(EKeys::PageDown))
    {
        const auto Goal = DorbitFlight::RollCall::instruments(Combat.View.jobs, Drive.Ship);
        if (Drive.Navigator.enabled()) Drive.CancelRoute();
        else if (Goal.plot)
        {
            Waypoint = DestinationIndex = INDEX_NONE;
            Drive.Destination = JobDestination;
            Drive.Target = Goal.position;
            Drive.EvadeRequest = 0;
            const auto& Jobs = Combat.View.jobs.state;
            Drive.Navigator.start(Drive.Ship, JobDestination, !Drive.Ship.map && Jobs.ready(Jobs.tracked));
            PendingLook = FVector2D::ZeroVector;
            bInspect = false;
        }
    }
    else if (bCampaign && PC.WasInputKeyJustPressed(EKeys::Z))
    {
        const auto Goal = DorbitFlight::Campaign::marker(Combat.View, Drive.Ship);
        if (Drive.Navigator.enabled()) Drive.CancelRoute();
        else if (Goal.plot)
        {
            Waypoint = DestinationIndex = INDEX_NONE;
            Drive.Destination = StoryDestination;
            Drive.Target = Goal.position;
            Drive.EvadeRequest = 0;
            Drive.Navigator.start(Drive.Ship, StoryDestination,
                Combat.View.campaign.state.current()->type == DorbitFlight::Campaign::Type::Deliver,
                FMath::Min(2000., Goal.radius * .6));
            PendingLook = FVector2D::ZeroVector;
            bInspect = false;
        }
    }
    else if (PC.WasInputKeyJustPressed(EKeys::P))
    {
        if (Drive.Navigator.enabled()) Drive.CancelRoute();
        else
        {
            if (Waypoint == INDEX_NONE)
            {
                if (Drive.Ship.map)
                {
                    DestinationIndex = 0;
                    ChooseGate();
                }
                else Waypoint = 0;
            }
            const auto Stop = WaypointPosition();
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
    if (MainMenu.Visible()) return; // A lost connection may have restored a parked guest.
    if (bGuided && (!Link || Link->Ready())) SetActorRotation(FRotator(Drive.Ship.pitch, Drive.Ship.yaw, 0.));
    const double Bank = FMath::FInterpTo(HullMesh->GetRelativeRotation().Roll, Input.Y * FMath::RadiansToDegrees(0.23), Seconds, 5.0);
    HullMesh->SetRelativeRotation(FRotator(0, 0, Menu.bReducedMotion ? 0. : Bank));
    VerticalFov = Menu.bReducedMotion ? 65.f :
        FMath::FInterpTo(VerticalFov, (Drive.Ship.boost || Drive.Ship.cruising) ? 73.f : 65.f, Seconds, 3.f);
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
    if (DorbitFlight::tradeAction(Action)) Command.manifest = TradePayload;
    if (DorbitFlight::engineeringOrder(DorbitFlight::StationAction(Action))) Command.manifest = WorkshopOrder;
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
            if (Combat.bAnchored && Sector.IsValid())
            {
                Sector->ResetTargets();
                Sector->ShowMemory(FVector::ZeroVector, false);
            }
            Combat = {};
            Trade = {};
            TradeNoticeUntil = 0.;
            bRadioReady = false;
            Action = Request = Transaction = Weapon = Press = 0;
            WeaponUntil = 0.;
            PayoutUntil = 0.;
            SurveyUntil = 0.;
            DeliveryUntil = 0.;
            bStation = false;
            if (MainMenu.bEnabled) LeaveServer(TEXT("Connection lost. Check the server and reconnect."));
        }
        else if (!FFlightLink::IsWingman()) PresentCombat(Link->Encounter());
        return;
    }
    for (int32 Step = Drive.Steps(Seconds); Step > 0; --Step)
    {
        Command.evade = Drive.ConsumeEvade();
        Drive.Guide(Command, Drive.Ship, DorbitFlight::sectorField(Drive.Ship.map, Field));
        const FVector Before = Drive.Position();
        DorbitFlight::Ship Ships[DorbitFlight::Capacity]{Drive.Ship};
        DorbitFlight::Input Inputs[DorbitFlight::Capacity]{Command};
        if (Guest && !Guest->request(Command, Ships[0], Solo->pilot(0), 0, Guest->now(), &Solo->gates))
        {
            bSaveError = true;
            return;
        }
        if (Escort) Escort->advance(*Solo, Ships, Inputs, Field);
        else Solo->advance(Ships, Inputs, Field);
        if (Guest && bCampaign) Guest->progress(Ships[0], Solo->pilot(0), Solo->campaignTick());
        if (Guest && !Guest->settle(Solo->pilot(0)))
        {
            bSaveError = true;
            return;
        }
        Drive.Ship = Ships[0];
        Drive.StepDelta = Drive.Ship.life == Command.life ? Drive.Position() - Before : FVector::ZeroVector;
    }
    SetActorLocation(Drive.Position());
    if (Escort) UpdateEscort(Seconds);
    auto View = Solo->view(0);
    if (Guest) Guest->describe(View);
    PresentCombat(View);
}

void AFlightPilot::UpdateJournal(const DorbitFlight::EncounterView& View)
{
    using namespace DorbitFlight;
    const auto Before = Combat.View.campaign.state;
    const auto After = View.campaign.state;
    const auto& Chart = View.expedition.state;
    const auto& Previous = Combat.View.expedition.state;
    const auto Map = Drive.Ship.map;
    const int32 Local = Expedition::index(Map);
    if (Local >= 0 && bRadioReady && Chart != Previous)
    {
        SurveyReceipt = TEXT("New signal located    /    L for local survey");
        if (Chart.recovered(Local) && !Previous.recovered(Local))
        {
            SurveyReceipt = FString::Printf(TEXT("%s    /    Memory recovered    /    L for log"),
                UTF8_TO_TCHAR(Expedition::Memories[Local].title));
            if (Waypoint == FieldWaypoint + Expedition::Search)
            {
                Drive.CancelRoute();
                Waypoint = INDEX_NONE;
            }
        }
        else if (Chart.repairs[Local] != Previous.repairs[Local]) SurveyReceipt = TEXT("Relay recalibrated    /    Service restored");
        else if (Chart.legs[Local] != Previous.legs[Local])
        {
            const auto Next = Chart.route(Map, View.expedition.stages[Map]);
            SurveyReceipt = Chart.legs[Local] % Expedition::Legs && Next >= 0 ?
                FString::Printf(TEXT("Next stop    /    %s"), UTF8_TO_TCHAR(Expedition::name(Map, Next))) :
                FString(TEXT("Field circuit complete"));
        }
        else if (Chart.archive != Previous.archive)
            for (int32 Slot = 0; Slot < Expedition::Hub; ++Slot)
                if ((Chart.archive ^ Previous.archive) & Expedition::State::bit(Local, Slot))
                    SurveyReceipt = FString::Printf(TEXT("Archived    /    %s"), UTF8_TO_TCHAR(Expedition::name(Map, Slot)));
        SurveyUntil = FPlatformTime::Seconds() + 4.;
    }
    const auto& Jobs = View.jobs.state;
    if (Drive.Destination == JobDestination && Drive.Navigator.enabled() &&
        (Jobs != Combat.View.jobs.state || !RollCall::instruments(View.jobs, Drive.Ship).plot)) Drive.CancelRoute();
    if (Drive.Destination == StoryDestination && Drive.Navigator.enabled() &&
        (After != Before || !Campaign::marker(View, Drive.Ship).plot)) Drive.CancelRoute();
    if (bRadioReady && Before.step == After.step) return;
    JournalPage = After.step;
    ConfirmChapter = INDEX_NONE;
    const bool bSkipped = (Action == uint32(StationAction::SkipFoothold) || Action == uint32(StationAction::SkipGroundwork)) &&
        View.handled == Request && View.result == uint32(StationResult::Ok);
    const auto Message = Campaign::radio(Before, After, !bRadioReady, bSkipped);
    Transmission = UTF8_TO_TCHAR(Message.c_str());
    RadioUntil = FPlatformTime::Seconds() + FMath::Clamp(Transmission.Len() * .065, 7., 35.);
    bRadioReady = true;
}

void AFlightPilot::UpdateEscort(float Seconds)
{
    const auto& Ship = Escort->ship;
    const bool bFlying = Escort->enabled && Escort->flying() && Ship.map == Drive.Ship.map;
    EscortMesh->SetVisibility(bFlying);
    if (!bFlying) return;
    const auto P = Escort->previous + (Ship.position() - Escort->previous) * (Drive.Remainder / DorbitFlight::TickSeconds);
    EscortMesh->SetWorldLocationAndRotation(FVector(P.x, P.y, P.z), FRotator(Ship.pitch, Ship.yaw, 0.));
    if (!bHideHUD && !bStation && !Drive.Ship.rescue && !Drive.Ship.locked && !Escort->receiptTicks)
        EscortNotice += Seconds;
}

void AFlightPilot::PresentCombat(const DorbitFlight::EncounterView& View)
{
    const bool bTransit = View.life != Combat.View.life && Drive.Ship.jumpCooldown;
    if (DisplayedMap != Drive.Ship.map || bTransit)
    {
        DisplayedMap = Drive.Ship.map;
        if (Sector.IsValid())
        {
            Sector->ShowSector(DisplayedMap);
            if (bTransit) Sector->ResetTargets();
        }
        bTrackPulse = Combat.bAuto = Combat.bAnchored = false;
        Combat.Selected = 0;
        Combat.Focus = 1;
        PendingLook = FVector2D::ZeroVector;
        SetActorRotation(FRotator(Drive.Ship.pitch, Drive.Ship.yaw, 0.));
        ChooseGate();
    }
    if (Sector.IsValid()) Sector->ShowRift(Drive.Ship.map ? 0 : View.gate.openMap());
    if ((IsEmitter(Waypoint) && !View.assault.visible(View.campaign.state.step)) ||
        (!Drive.Ship.map && Waypoint == RiftWaypoint && View.gate.openMap() != Combat.View.gate.openMap()))
    {
        Drive.CancelRoute();
        Waypoint = INDEX_NONE;
    }
    if (bCampaign) UpdateJournal(View);
    if (Sector.IsValid())
    {
        Sector->UpdateConstruction(View.expedition, View.campaign.state.beaconLit());
        const bool bReceiving = bCampaign && View.expedition.state.receiving(Drive.Ship);
        const auto Point = bReceiving ? DorbitFlight::Expedition::memory(Drive.Ship.map) : DorbitFlight::Vector{};
        Sector->ShowMemory(FVector(Point.x, Point.y, Point.z), bReceiving);
    }
    const auto Old = Combat.View;
    Combat.View = View;
    Trade.refresh(View.trade);
    if (!View.trade.partner && View.trade.result != DorbitFlight::TradeResult::Ok &&
        (Old.trade.partner || View.trade.result != Old.trade.result))
        TradeNoticeUntil = FPlatformTime::Seconds() + 6.;
    if (View.handledPress != Old.handledPress) WeaponUntil = FPlatformTime::Seconds() + 2.;
    if (Weapon && (View.handledPress >= Press || View.life != Old.life)) Weapon = 0;
    if (View.handled != Old.handled)
        MessageUntil = DorbitFlight::tradeAction(Action) ? 0. : FPlatformTime::Seconds() + 3.;
    namespace Hunts = DorbitFlight::Hunts;
    const auto Order = DorbitFlight::StationAction(Action);
    const bool bConfirmed = Action && View.handled == Request && View.result == uint32(DorbitFlight::StationResult::Ok);
    if (bConfirmed && DorbitFlight::engineeringOrder(Order))
    {
        auto Item = DorbitFlight::Engineering::Item::read(WorkshopOrder);
        if (Order == DorbitFlight::StationAction::Engineer) Item.grade = WorkshopOrder[5];
        else
        {
            Item.ship = View.yard.active;
            Item.slot = WorkshopOrder[5];
        }
        Workshop.selected = DorbitFlight::Engineering::key(Item);
    }
    if (Combat.bAnchored && View.revision == Old.revision && View.yard.active == Old.yard.active)
    {
        const auto& Fit = View.utilities.hulls[View.yard.active];
        const bool bRestocked = (Fit.enabled & DorbitFlight::Utilities::Ammo) &&
            (Fit.pulse ? View.pulse[Fit.pulse - 1] > Old.pulse[Fit.pulse - 1] : View.rounds > Old.rounds);
        const bool bRefilled = (Fit.enabled & DorbitFlight::Utilities::Boost) &&
            (View.boosts.groups[DorbitFlight::ShieldBoost].remaining > Old.boosts.groups[DorbitFlight::ShieldBoost].remaining ||
             View.boosts.groups[DorbitFlight::EngineBoost].remaining > Old.boosts.groups[DorbitFlight::EngineBoost].remaining);
        if ((bRestocked || bRefilled) && FPlatformTime::Seconds() >= PayoutUntil)
        {
            HuntReceipt = bRestocked ? FString::Printf(TEXT("Quartermaster    +10,000 rounds    -%u CR"),
                DorbitFlight::Utilities::refillPrice(Fit.pulse)) : FString{};
            if (bRefilled) HuntReceipt += TEXT("    Regulator applied cargo boosts");
            PayoutUntil = FPlatformTime::Seconds() + 4.;
        }
    }
    FString Paid;
    uint32 Credits = 0, Points = 0;
    for (const auto& Offer : Hunts::Offers)
    {
        if (Hunts::find(View, Offer.species)) continue;
        if (bConfirmed && DorbitFlight::abandonHunt(Order) && Hunts::offer(Order).species == Offer.species) continue;
        const auto* Before = Hunts::find(Old, Offer.species);
        // A one-kill hunt can start and pay between two snapshots.
        const bool bNewRun = bConfirmed && DorbitFlight::acceptHunt(Order) && Hunts::offer(Order).species == Offer.species;
        if (!Before && !bNewRun) continue;
        if (View.kills <= Old.kills && !(Before && Before->ready())) continue;
        if (!Paid.IsEmpty()) Paid += TEXT(", ");
        Paid += UTF8_TO_TCHAR(Offer.target().model);
        Credits += Before ? Before->reward : Offer.reward;
        Points += Before ? Before->research : Offer.research;
    }
    if (!Paid.IsEmpty())
    {
        HuntReceipt = FString::Printf(TEXT("%s paid    +%u CR    +%u RP"), *Paid, Credits,
            FMath::Min(Points, 1000000u - Old.points));
        PayoutUntil = FPlatformTime::Seconds() + 5.;
    }
    namespace G = DorbitFlight::GalaxyGates;
    if (Combat.bAnchored)
    {
        for (uint32 I = 0; I < 3; ++I)
        {
            const auto& Stock = View.gate.progress.gates[I];
            const auto& Before = Old.gate.progress.gates[I];
            if (Stock.parts <= Before.parts) continue;
            const auto& Gate = G::Catalog[I];
            HuntReceipt = FString::Printf(TEXT("%s    +%u parts    /    %u of %u"),
                UTF8_TO_TCHAR(Gate.name), Stock.parts - Before.parts, Stock.parts, Gate.cost);
            if (Stock.signal == G::SignalState::Done && Before.signal == G::SignalState::Active)
                HuntReceipt += FString::Printf(TEXT("    +%u CR    +%u RP"), Gate.signal.credits, Gate.signal.research);
            PayoutUntil = FPlatformTime::Seconds() + 5.;
        }
        if (View.gate.entered && View.gate.phase == G::Phase::Victory && Old.gate.phase != G::Phase::Victory)
        {
            HuntReceipt = FString::Printf(TEXT("Gate victory    +%u CR    +%u RP    +%u Pulse IV"),
                View.credits - FMath::Min(Old.credits, View.credits), View.points - FMath::Min(Old.points, View.points),
                View.pulse[2] - FMath::Min(Old.pulse[2], View.pulse[2]));
            if (View.bay.owned.back() > Old.bay.owned.back()) HuntReceipt += TEXT("    +Tern V");
            constexpr auto Ward = DorbitFlight::Generators::WardIV;
            if (View.generators.owned[Ward] > Old.generators.owned[Ward]) HuntReceipt += TEXT("    +Ward IV");
            PayoutUntil = FPlatformTime::Seconds() + 8.;
        }
    }
    uint32 Delivered = Old.shipment.deliveredUnits(View.shipment);
    const bool bExpress = Action == uint32(DorbitFlight::StationAction::Express) &&
        View.handled == Request && View.result == uint32(DorbitFlight::StationResult::Ok);
    if (bExpress || (Action == uint32(DorbitFlight::StationAction::Dispatch) &&
        View.handled == Request && View.result == uint32(DorbitFlight::StationResult::Ok)))
    {
        if (bExpress) Delivered += uint32(DorbitFlight::cargoUnits(Manifest));
        Manifest = {};
    }
    if (Delivered)
    {
        DeliveryModel = bExpress ? View.yard.active : Old.yard.recipient;
        DeliveredUnits = Delivered;
        DeliveryUntil = FPlatformTime::Seconds() + 5.;
    }
    if (Action && (View.handled >= Request || View.life != Old.life)) Action = 0;
    const auto& Model = DorbitFlight::ShipCatalog[View.yard.active];
    LaserSlot %= Model.lasers;
    SlotIndex %= Model.generators;
    if (View.yard.active != Old.yard.active)
    {
        Manifest = {};
        CargoAmount = BoostAmount = 1;
        Drive.EvadeRequest = 0;
    }
    else if (View.life != Old.life)
    {
        bStation = Drive.Ship.docked != 0;
        Panel = EServicePanel::Services;
        Drive.EvadeRequest = 0;
    }
    // Outpost reinforcements leave the roster at the end of an assault.
    const uint32 NewCount = View.contactCount(Drive.Ship.map);
    if (Combat.Focus > NewCount) Combat.Focus = 1;
    if (HasTarget() && (Combat.Selected > NewCount || View.rescue || View.life != Old.life ||
        View.contacts[Combat.Selected - 1].respawn ||
        View.contacts[Combat.Selected - 1].life != Old.contacts[Combat.Selected - 1].life))
    {
        Combat.Selected = 0;
        Combat.bAuto = false;
    }
    // Point at a new arrival without taking a lock or changing an existing one.
    if (!HasTarget() && View.campaign.intercept && View.campaign.intercept != Old.campaign.intercept)
        for (uint32 I = DorbitFlight::ContactCount; I < DorbitFlight::WorldContacts; ++I)
            if (!View.contacts[I].respawn && View.contacts[I].target == Drive.Ship.id)
            {
                Combat.Focus = View.contacts[I].id;
                break;
            }
    // Interceptors and assault ships retire instead of respawning on patrol.
    // Keep the payout visible briefly without locking the next target.
    const bool bArena = DorbitFlight::GalaxyGates::find(Drive.Ship.map) != nullptr;
    const bool bRetired = !bArena && Combat.Focus > DorbitFlight::ContactCount &&
        View.contacts[Combat.Focus - 1].respawn;
    if (!bRetired) Combat.InterceptReceiptUntil = 0.;
    else if (!Old.contacts[Combat.Focus - 1].respawn && View.contacts[Combat.Focus - 1].share)
        Combat.InterceptReceiptUntil = FPlatformTime::Seconds() + 2.5;
    if ((bArena || (bRetired && FPlatformTime::Seconds() >= Combat.InterceptReceiptUntil)) &&
        View.contacts[Combat.Focus - 1].respawn)
        for (const auto& Unit : View.contacts)
            if (Unit.id && !Unit.respawn) { Combat.Focus = Unit.id; break; }
    HullMesh->SetVisibility(!View.rescue && !Drive.Ship.docked);
    if (!Sector.IsValid()) return;

    const bool bNew = !Combat.bAnchored;
    Combat.bAnchored = true;
    Sector->ShowAssault(View, bNew || Old.assault.wave != View.assault.wave ||
        Old.assault.stage != View.assault.stage || Old.contacts[DorbitFlight::WorldContacts].id != View.contacts[DorbitFlight::WorldContacts].id);
    // The existing effect pool displays one strike. Give the local shot
    // priority and keep its beam on the actual victim across lock changes.
    const bool bPulse = View.shots > Old.shots;
    if (!bNew && View.life == Old.life)
    {
        // A generator swap or expiring boost can clamp a full shield to
        // the new capacity. Neither event is a hit.
        const bool bShieldHit = View.pilotShield < Old.pilotShield && View.pilotShield <
            float(View.boosts.stats(DorbitFlight::shipStats(DorbitFlight::ownerProfile(View)).generators).shield);
        if (!Drive.Ship.docked && (View.pilotHull < Old.pilotHull || bShieldHit))
            Menu.Play(this, FFlightMenu::ECue::Damage);
        else if (bPulse) Menu.Play(this, FFlightMenu::ECue::Pulse);
    }
    uint32 ImpactId = bPulse ? View.shotTarget : (View.hits > Old.hits ? View.hitTarget : 0);
    const bool bWingShot = !ImpactId && Escort && EscortMesh->IsVisible() && Escort->shots != EscortShots;
    if (Escort) EscortShots = Escort->shots;
    if (bWingShot) ImpactId = Escort->shotTarget;
    for (const auto& Unit : View.contacts)
    {
        if (!Unit.id) continue;
        const auto& Previous = Old.contacts[Unit.id - 1];
        const FVector Target(Unit.position.x, Unit.position.y, Unit.position.z);
        const FVector End = bNew || Unit.respawn || Unit.life != Previous.life ? Target :
            FMath::VInterpTo(Sector->TargetPosition(Unit.id), Target, GetWorld()->GetDeltaSeconds(), 20.f);
        Sector->MoveTarget(Unit.id, End, FVector(Unit.facing.x, Unit.facing.y, Unit.facing.z), !Unit.respawn);
        if (!ImpactId && !Previous.respawn && Unit.respawn && Unit.life == Previous.life) ImpactId = Unit.id;
    }
    if (bNew) bTrackPulse = bEscortPulse = false;
    if (ImpactId) bEscortPulse = bWingShot;
    if (bEscortPulse && !EscortMesh->IsVisible()) bTrackPulse = bEscortPulse = false;
    const FVector Muzzle = bEscortPulse ? EscortMesh->GetComponentLocation() + EscortMesh->GetForwardVector() * 70. :
        GetActorLocation() + Drive.Presentation() + GetActorForwardVector() * 70.;
    if (!bNew && ImpactId && ImpactId <= Combat.View.contactCount(Drive.Ship.map))
    {
        const auto& Unit = View.contacts[ImpactId - 1];
        const EFlightImpact Impact = Unit.respawn ? EFlightImpact::Destruction :
            Unit.shield > 0 ? EFlightImpact::Shield :
            Old.contacts[ImpactId - 1].shield > 0 ? EFlightImpact::ShieldBreak : EFlightImpact::Hull;
        bTrackPulse = bPulse || bWingShot;
        Sector->FireLaser(ImpactId, Muzzle, Sector->TargetPosition(ImpactId), Impact, bTrackPulse);
    }
    if (bTrackPulse) Sector->TrackLaser(Muzzle, bEscortPulse ? EscortMesh->GetRightVector() : HullMesh->GetRightVector());
}

void AFlightPilot::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
#if WITH_EDITOR
    if (IssuedCheck)
    {
        IssuedCheck->Tick(*this, DeltaSeconds);
        return;
    }
#endif
    if (FFlightLink::IsWingman())
    {
        if (Link) Fly({}, DeltaSeconds);
        return;
    }
    FindSector();
    if (APlayerController* PC = Cast<APlayerController>(GetController()); PC && PC->IsLocalController())
    {
        PollInput(*PC, DeltaSeconds);
#if WITH_EDITOR
        if (SessionCheck) SessionCheck->Tick(*this, *PC);
#endif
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
    case Volley::Unfitted: return TEXT("No laser fitted");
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
    MenuFont = MakeFont(TEXT("Regular"), 22);
}

void AFlightHUD::DrawHUD()
{
    Super::DrawHUD();
    APlayerController* PC = GetOwningPlayerController();
    AFlightPilot* Pilot = PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    if (!Canvas || !Pilot || !LabelFont) return;

    const float Scale = FMath::Min(Canvas->SizeX / 1920.f, Canvas->SizeY / 1080.f);
    if (Scale <= 0.f) return;
    if (Pilot->Menu.bOpen)
    {
        DrawFlightMenu(*Pilot);
        return;
    }
    if (Pilot->MainMenu.Visible())
    {
        DrawLaunch(*Pilot);
        return;
    }
    if (Pilot->bHideHUD || !Pilot->Sector.IsValid()) return;
    if (Pilot->Trade.open)
    {
        DrawTrade(*Pilot, Scale);
        return;
    }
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
    // A projected contact can cross any instrument. Reserve the actual glyph
    // runs so we can place its name on a clear side of the bracket.
    TArray<FBox2D, TInlineAllocator<64>> Labels;
    const auto Label = [&](const FString& Text, float X, float Y, FLinearColor Color, UFont* Font, float Align = 0.f)
    {
        float Width = 0.f, Height = 0.f;
        Canvas->TextSize(Font, Text, Width, Height);
        const FVector2D Position(FMath::RoundToFloat((X - Align * Width) * Scale),
                                 FMath::RoundToFloat((Y - Height * .5f) * Scale));
        const FVector2D TopLeft = Position / Scale;
        Labels.Emplace(TopLeft - FVector2D(3, 2), TopLeft + FVector2D(Width + 3, Height + 2));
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
    const auto& ActiveHull = DorbitFlight::ShipCatalog[Pilot->Combat.View.yard.active];
    Label(UTF8_TO_TCHAR(ActiveHull.name), Left + 273, Base - 54, Ice, KeyFont, 1.f);
    if (Drive.Ship.cruising || Drive.Ship.boost)
        Label(Drive.Ship.cruising ? TEXT("CRUISE") : TEXT("BOOSTING"), Left + 292, Base - 54, Amber, KeyFont);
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
    RightHint(TEXT("F6"), TEXT("Help / settings"));
    if (Pilot->MainMenu.bEnabled) RightHint(TEXT("F7"), TEXT("Main menu"));
    RightHint(TEXT("H"), TEXT("HUD"));
    if (!Pilot->Link && Pilot->bTrial) RightHint(TEXT("R"), TEXT("Reset"));
    RightHint(TEXT("C"), TEXT("Orbit"));
    if (!Pilot->Link && Pilot->bTrial) RightHint(TEXT("1\u20135"), TEXT("Tour"));
    RightHint(TEXT("N"), TEXT("Waypoint"));
    if (!Pilot->bTrial) RightHint(TEXT("M"), TEXT("Sector"));
    RightHint(TEXT("P"), Drive.Navigator.enabled() ? TEXT("Cancel route") : TEXT("Autopilot"));
    if (Pilot->Menu.bPerformance && Pilot->Menu.FPS)
        Label(FString::Printf(TEXT("%d FPS"), Pilot->Menu.FPS), W * .5f, Footer, Ice, KeyFont, .5f);

    const FVector Origin = Pilot->GetActorLocation();
    namespace Galaxy = DorbitFlight::GalaxyGates;
    const auto* Arena = Galaxy::find(Drive.Ship.map);
    const auto& GateRun = Pilot->Combat.View.gate;
    const double Outside = FVector::Distance(Origin, AFlightSector::MapPoint(FVector::ZeroVector)) -
        (Arena ? Galaxy::ArenaRadius : DorbitFlight::MapOneRadius);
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
    if (!Pilot->bStation && !Pilot->bTrial && Outside <= 0.)
    {
        using namespace DorbitFlight::SectorRoutes;
        FString Route = UTF8_TO_TCHAR(Galaxy::locationName(Drive.Ship.map));
        if (Pilot->DestinationIndex != INDEX_NONE)
            Route += FString::Printf(TEXT("    >    %s"), UTF8_TO_TCHAR(Sectors[Pilot->DestinationIndex].name));
        Label(Route, W * .5f, 46, Ice, KeyFont, .5f);
        if (const auto* Gate = Galaxy::departure(Drive.Ship, GateRun.openMap()))
        {
            const FString Prompt = Arena && GateRun.phase == Galaxy::Phase::Fighting ? FString(TEXT("Exit sealed until wave clear")) :
                Drive.Ship.jumpCooldown ?
                FString::Printf(TEXT("Gate stabilizing   %.1f s"), Drive.Ship.jumpCooldown * DorbitFlight::TickSeconds) :
                FString::Printf(TEXT("J   /   Jump to %s"), UTF8_TO_TCHAR(Galaxy::locationName(Gate->destination)));
            Label(Prompt, W * .5f, 74, White, KeyFont, .5f);
        }
        else if (!Arena && Pilot->bCampaign && !Drive.Ship.docked && !Drive.Ship.rescue)
        {
            namespace Field = DorbitFlight::Expedition;
            const auto& Log = Pilot->Combat.View.expedition;
            const auto Map = Drive.Ship.map;
            const int32 Stage = Log.stages[Map];
            const int32 At = Field::endpoint(Drive.Ship);
            const int32 Sample = Log.state.nearby(Drive.Ship, Stage);
            FString Prompt;
            if (Log.state.receiving(Drive.Ship))
            {
                const auto V = Field::memory(Map);
                const FVector Cache(V.x, V.y, V.z);
                const double Distance = FVector::Distance(Origin, Cache);
                const FLinearColor MemoryGold(1.f, .79f, .22f);
                Prompt = FString::Printf(TEXT("LOST MEMORY    /    %s    /    Pass within 20 m of the gold fragments"),
                    *FlightRange(Distance));
                if (Distance < 13500.)
                {
                    FVector2D Pixel;
                    if (PC->ProjectWorldLocationToScreen(Cache, Pixel, true) &&
                        Pixel.X >= 64 * Scale && Pixel.X <= (W - 64) * Scale &&
                        Pixel.Y >= 96 * Scale && Pixel.Y <= (H - 184) * Scale)
                        Label(TEXT("MEMORY"), Pixel.X / Scale, Pixel.Y / Scale + 24, MemoryGold, KeyFont, .5f);
                    else Bearing(Cache, MemoryGold, 46.f);
                }
            }
            else if (Log.ticks)
                Prompt = FString::Printf(TEXT("%s    %.1f / 3 s    Hold within 42 m"),
                    Log.slot == Field::Beacon ? TEXT("Recalibrating") : TEXT("Sampling"), Log.ticks / 60.);
            else if (Sample >= 0)
                Prompt = Sample == 2 ? TEXT("Cut fire and slow to 3 m/s") : Sample == 1 || Sample == 3 ?
                    TEXT("Slow to 15 m/s and aim at the signal source") : TEXT("Slow to 15 m/s within 42 m");
            else if (At >= 0 && !Map && Pilot->Combat.View.assault.jam)
                Prompt = TEXT("Outpost relay jammed    /    Repair the three emitters");
            else if (At >= 0 && Stage == 3) Prompt = TEXT("Relay jammed    /    Hold within 42 m of the local beacon");
            else if (At >= 0 && Stage == 2)
            {
                const auto* To = Field::name(Map, At == Field::Hub ? Field::Beacon : Field::Hub);
                Prompt = Drive.Ship.locked ? FString(TEXT("Relay locked    /    Wait five seconds outside combat")) :
                    Drive.Ship.jumpCooldown ? FString(TEXT("Relay stabilizing")) :
                    FString::Printf(TEXT("J    /    Local relay to %s"), UTF8_TO_TCHAR(To));
            }
            if (!Prompt.IsEmpty()) Label(Prompt, W * .5f, 74, White, KeyFont, .5f);
            if (Sample == 1 || Sample == 3)
            {
                const auto V = DorbitFlight::Campaign::flightPoint(Field::source(Map, Sample));
                const FVector Source(V.x, V.y, V.z);
                FVector2D Pixel;
                if (PC->ProjectWorldLocationToScreen(Source, Pixel, true) &&
                    Pixel.X > 60 * Scale && Pixel.X < (W - 60) * Scale &&
                    Pixel.Y > 90 * Scale && Pixel.Y < (H - 184) * Scale)
                    Label(TEXT("AIM"), Pixel.X / Scale, Pixel.Y / Scale, Ice, KeyFont, .5f);
                else Bearing(Source, Ice, 42.f);
            }
            if (FPlatformTime::Seconds() < Pilot->SurveyUntil)
                Label(Pilot->SurveyReceipt, W * .5f, 110, Ice, LabelFont, .5f);
        }
    }
    const auto GateMarker = [&](const DorbitFlight::SectorRoutes::Gate& Gate)
    {
        if (Gate.source != Drive.Ship.map) return;
        const FVector GateLabel(Gate.position.x, Gate.position.y, Gate.position.z + 2700.);
        FVector2D GateScreen;
        if (FVector::DistSquared(GateLabel, Origin) < FMath::Square(140000.) &&
            PC->ProjectWorldLocationToScreen(GateLabel, GateScreen, true) &&
            Pilot->ClearSight(Origin, GateLabel) && GateScreen.Y > Scale * 100.f && GateScreen.Y < Scale * (H - 175.f))
        {
            Label(FString::Printf(TEXT("GATE    %s"), UTF8_TO_TCHAR(Galaxy::locationName(Gate.destination))),
                GateScreen.X / Scale, GateScreen.Y / Scale, Ice, LabelFont, .5f);
        }
    };
    for (const auto& Gate : DorbitFlight::SectorRoutes::Gates) GateMarker(Gate);
    if (const auto* Portal = Galaxy::portal(Drive.Ship.map, GateRun.openMap())) GateMarker(*Portal);
    if (bNavigating)
    {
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
        const FVector Point = Pilot->WaypointPosition();
        const FString Range = FlightRange(FVector::Distance(Origin, Point));
        Label(Pilot->WaypointName(), W * .5f - 10, Base, Ice, KeyFont, 1.f);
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
        const auto& WorldState = Pilot->Link->Snapshot();
        const auto& Trade = WorldState.encounter.trade;
        if (Trade.partner && !Trade.invitation && !Trade.joined)
            Label(FString::Printf(TEXT("Pilot %u invites you to trade    /    F8 to review"), Trade.partner),
                W * .5f, 18.f, Amber, KeyFont, .5f);
        else if (!Trade.partner && FPlatformTime::Seconds() < Pilot->TradeNoticeUntil)
            Label(TradeMessage(Trade.result), W * .5f, 18.f, Ice, KeyFont, .5f);
        if (!Pilot->bStation)
            for (const auto& Remote : WorldState.ships)
            {
                if (!Remote.id || Remote.id == WorldState.owner || Remote.docked || Remote.rescue) continue;
                FVector2D Pixel;
                const FVector Where(Remote.x, Remote.y, Remote.z + 340.);
                if (PC->ProjectWorldLocationToScreen(Where, Pixel, true) && Pixel.Y > 0 && Pixel.Y < Canvas->SizeY &&
                    Pixel.X > 0 && Pixel.X < Canvas->SizeX)
                    Label(FString::Printf(TEXT("Pilot %u    %s"), Remote.id,
                        UTF8_TO_TCHAR(DorbitFlight::ShipCatalog[Remote.model].name)), Pixel.X / Scale, Pixel.Y / Scale, Ice, KeyFont, .5f);
            }
    }
    if (Pilot->Escort)
    {
        const auto& Wing = *Pilot->Escort;
        const FLinearColor Violet(.51f, .42f, 1.f);
        const bool bShown = Pilot->EscortMesh->IsVisible();
        FString Status = !Wing.enabled ? TEXT("Off") : Arena ? TEXT("Waiting on M1") :
            Drive.Ship.docked ? TEXT("Docked") : TEXT("Waiting to launch");
        if (Wing.relaunch) Status = FString::Printf(TEXT("Destroyed    /    Relaunch in %d s"), (Wing.relaunch + 59) / 60);
        if (bShown)
        {
            const auto& Bot = Pilot->Solo->pilot(Wing.Slot);
            const FVector Where = Pilot->EscortMesh->GetComponentLocation();
            Status = FString::Printf(TEXT("%s    Hull %.0f    Shield %.0f    Rounds %d"),
                *FlightRange(FVector::Distance(Origin, Where)), Bot.hull, Bot.shield, Bot.rounds);
            FVector2D Pixel;
            if (!Pilot->bStation)
            {
                if (PC->ProjectWorldLocationToScreen(Where, Pixel, true) && Pixel.X > 95 * Scale &&
                    Pixel.X < (W - 95) * Scale && Pixel.Y > 158 * Scale && Pixel.Y < (H - 184) * Scale)
                {
                    if (Pilot->ClearSight(Origin, Where))
                        Label(TEXT("WINGMAN-BOT / AI"), Pixel.X / Scale, Pixel.Y / Scale - 34, Violet, KeyFont, .5f);
                }
                else Bearing(Where, Violet, 60.f);
            }
        }
        // Leave the upper-right journal and job instruments unobstructed.
        const float WingY = Pilot->bStation ? 44.f : 412.f;
        Label(TEXT("AI WINGMAN    /    Backspace to toggle"), Right, WingY, Violet, KeyFont, 1.f);
        Label(Status, Right, WingY + 28, Wing.enabled ? White : Muted, LabelFont, 1.f);
        if (Wing.receiptTicks)
            Label(Wing.reward ? FString::Printf(TEXT("AI assist    +%d CR"), Wing.reward) :
                FString(TEXT("Bot kill alone    /    Deal damage to earn credits and loot")), Right, WingY + 58, Violet, LabelFont, 1.f);
        else if (bShown && Pilot->EscortNotice >= 5.f && Pilot->EscortNotice < 15.f &&
            !Pilot->bStation && !Drive.Ship.locked && !Drive.Ship.rescue)
            Label(TEXT("Your wingman is a bot. Join multiplayer to fly with other pilots."), Right, WingY + 58, Violet, LabelFont, 1.f);
    }
    const FSentinelCombat& Combat = Pilot->Combat;
    const auto& Fight = Combat.View;
    const auto MaximumHull = Fight.skills.hull(ActiveHull.hull);
    Label(FString::Printf(TEXT("%s     Hull %.0f / %.0f     Shield %.0f     Rounds %d"),
        UTF8_TO_TCHAR(ActiveHull.name), Fight.pilotHull, MaximumHull,
        Fight.pilotShield, Pilot->Pulse ? int32(Fight.pulse[Pilot->Pulse - 1]) : Fight.rounds), Left, 44, White, KeyFont);
    Label(FString::Printf(TEXT("%u CR     Cargo %d / %u     Lasers %d"), Fight.credits, Fight.cargo,
        DorbitFlight::shipHold(Fight), Fight.lasers), Left, 72, Ice, LabelFont);
    if (Fight.cargo > int32(DorbitFlight::shipHold(Fight)))
        Label(TEXT("Over capacity    /    Sell cargo to resume pickups"), Left + 470, 72, Amber, KeyFont);
    if (Pilot->bSaveError)
    {
        Label(TEXT("Guest save unavailable   /   Flight paused"), W * .5f, 130, Amber, KeyFont, .5f);
        return;
    }
    if (!Pilot->bTrial || Pilot->Link)
    {
        const bool bAway = Drive.Ship.map || (Drive.Ship.position() - DorbitFlight::Outpost01).squared() >
            DorbitFlight::OutpostRadius * DorbitFlight::OutpostRadius;
        Label(Drive.Ship.docked ? TEXT("Docked   /   Enter to launch   /   B for services") :
            bAway && Fight.repairing ? (Fight.kit.automatic() ? TEXT("Watchdog repairing hull   /   B for services") :
                TEXT("Mender repairing hull   /   R to stop outside Outpost 01")) :
            bAway && Fight.kit.model && Fight.pilotHull >= MaximumHull ? TEXT("Hull full   /   B for services") :
            bAway && Fight.kit.model && Drive.Ship.locked ? TEXT("Mender waiting for combat to end   /   B for services") :
            bAway ? (Fight.kit.model ? TEXT("R for Mender   /   B for services") : TEXT("B for services   /   Return to Outpost 01 for repairs")) :
            FString::Printf(TEXT("Enter to dock   /   B for services   /   R repair %u CR"),
                DorbitFlight::repairCost(Fight.pilotHull, Fight.credits, MaximumHull)), Left, 102, White, KeyFont);
        const auto& Assault = Fight.assault;
        if (Assault.visible(Fight.campaign.state.step))
        {
            Label(DorbitFlight::Assault::headline(Assault), Left, 130, Amber, KeyFont);
            if (!Pilot->bStation && !Drive.Ship.map && Assault.phase <= DorbitFlight::Assault::Phase::Interval)
            {
                Label(DorbitFlight::Assault::strengths(Assault), Left, 158, White, LabelFont);
                Label(Assault.jam ? TEXT("N then P    /    Hold within 70 m at 15 m/s or less for 6 s") :
                    TEXT("> Attack lane    /    N emitter    P approach    Tab lock"), Left, 186, Ice, LabelFont);
            }
        }
        static const TCHAR* const Tiers[] = {TEXT("I"), TEXT("II"), TEXT("III"), TEXT("IV")};
        const TCHAR* const RookName = Pilot->Rook == 4 ? TEXT("S") : TEXT("H");
        const auto Loaded = Fight.launcherType == Pilot->Rook ? Fight.loaded : 0u;
        const auto Available = Fight.rockets[Pilot->Rook] - FMath::Min(Loaded, Fight.rockets[Pilot->Rook]);
        const auto Inventory = Pilot->bStation ? DorbitFlight::ownerProfile(Fight) : DorbitFlight::StationProfile{};
        DorbitFlight::ShipStock StoredGear;
        if (Pilot->bStation) StoredGear.load(Inventory);
        namespace Hunts = DorbitFlight::Hunts;
        const auto* ActiveGate = Galaxy::find(GateRun.map);
        if (Pilot->bStation && Pilot->Panel == EServicePanel::Engineering)
        {
            DrawRect(Ink, (Left - 18) * Scale, 142 * Scale, 1320 * Scale, 334 * Scale);
            DorbitFlight::Engineering::DrawEngineering(Inventory, Pilot->Workshop, Left, LabelFont, KeyFont, Label);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Galaxy)
        {
            const float X = Left, Y = 166.f, Detail = X + 345.f;
            const auto Index = Pilot->GateIndex;
            const auto& Gate = Galaxy::Catalog[Index];
            const auto& Signal = Gate.signal;
            const auto& Stock = GateRun.progress.gates[Index];
            const auto& Reward = Gate.reward;
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 1120 * Scale, 330 * Scale);
            Label(TEXT("GALAXY GATES    /    Up and Down to select    /    Tab for services"), X, Y, Ice, KeyFont);
            for (uint32 I = 0; I < 3; ++I)
            {
                const auto& Option = Galaxy::Catalog[I];
                const auto Color = I == Index ? Amber : White;
                const float Row = Y + 45 + I * 36;
                Label(FString::Printf(TEXT("%s %s"), I == Index ? TEXT(">") : TEXT(" "),
                    UTF8_TO_TCHAR(Option.name)), X, Row, Color, KeyFont);
                Label(FString::Printf(TEXT("%u / %u parts"), GateRun.progress.gates[I].parts, Option.cost),
                    X + 290, Row, Color, LabelFont, 1.f);
            }
            Label(FString::Printf(TEXT("%s    /    %s"), UTF8_TO_TCHAR(Signal.title),
                UTF8_TO_TCHAR(Galaxy::locationName(Signal.map))), Detail, Y + 45, Ice, KeyFont);
            Label(Stock.signal == Galaxy::SignalState::Done ? FString(TEXT("Complete    /    Assemble to reset the operation")) :
                FString::Printf(TEXT("%s    /    Recover %u of %u parts from local kills"),
                    Stock.signal == Galaxy::SignalState::Active ? TEXT("Active") : TEXT("1    Accept operation"),
                    Stock.progress, Signal.required), Detail, Y + 75, White, LabelFont);
            Label(FString::Printf(TEXT("Operation    +%u parts    +%u CR    +%u RP"), Signal.cache,
                Signal.credits, Signal.research), Detail, Y + 105, Muted, LabelFont);
            Label(FString::Printf(TEXT("2    Assemble for %u parts    /    %s    /    %u waves    /    3 lives"),
                Gate.cost, UTF8_TO_TCHAR(Gate.arena), Gate.waves), Detail, Y + 152, Amber, KeyFont);
            Label(FString::Printf(TEXT("Victory    +%u CR    +%u RP    +%u Pulse IV    /    %u%% %s"),
                Reward.credits, Reward.research, Reward.pulseIV, Reward.percent,
                Reward.item == Galaxy::Item::TernV ? TEXT("Tern V") : TEXT("Ward IV")), Detail, Y + 182, White, LabelFont);
            Label(TEXT("Fly within 12 m of drops. Parts use no cargo space. Active operations guarantee a part per qualifying kill."),
                X, Y + 236, Muted, LabelFont);
            Label(GateRun.openMap() ? FString::Printf(TEXT("3    Mark %s on M1    /    P for autopilot    /    J within 50 m"),
                UTF8_TO_TCHAR(ActiveGate->name)) : ActiveGate ? FString(TEXT("Victory    /    Wait for the arena to close")) :
                FString(TEXT("A gate opens on M1. Two minutes without pilots inside ends the run. Spent parts are lost.")),
                X, Y + 272, Ice, KeyFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Hunts)
        {
            const int32 Selected = Pilot->HuntBoard.selected;
            const int32 Active = Hunts::count(Fight);
            DrawRect(Ink, (Left - 18) * Scale, 142 * Scale, 1050 * Scale, 625 * Scale);
            Label(FString::Printf(TEXT("HUNT BOARD    /    %d of 3 active    /    %u research points"),
                Active, Fight.points), Left, 172, Ice, KeyFont);
            Label(TEXT("Up / Down    Select        Right    Next active        Tab    Services        B    Close"),
                Left, 204, Muted, LabelFont);
            Label(TEXT("TARGET"), Left + 24, 246, Muted, LabelFont);
            Label(TEXT("SECTOR"), Left + 200, 246, Muted, LabelFont);
            Label(TEXT("KILLS"), Left + 440, 246, Muted, LabelFont);
            Label(TEXT("REWARD"), Left + 580, 246, Muted, LabelFont);
            Label(TEXT("STATUS"), Left + 844, 246, Muted, LabelFont);
            for (int32 I = 0; I < Hunts::Count; ++I)
            {
                const auto& Offer = Hunts::Offers[I];
                const auto* Run = Hunts::find(Fight, Offer.species);
                const auto Color = I == Selected ? Ice : Run ? White : Muted;
                const float Row = 278.f + 31.f * I;
                if (I == Selected)
                {
                    DrawRect(FLinearColor(.04f, .22f, .29f, .7f), (Left - 6) * Scale, (Row - 15) * Scale, 1026 * Scale, 30 * Scale);
                    Label(TEXT(">"), Left, Row, Color, KeyFont);
                }
                Label(UTF8_TO_TCHAR(Offer.target().model), Left + 24, Row, Color, KeyFont);
                Label(UTF8_TO_TCHAR(DorbitFlight::SectorRoutes::find(Offer.map)->name), Left + 200, Row, Color, LabelFont);
                Label(FString::Printf(TEXT("%u / %u"), Run ? Run->progress : 0u, Run ? Run->required : Offer.required),
                    Left + 440, Row, Color, LabelFont);
                Label(FString::Printf(TEXT("%u CR    +%u RP"), Run ? Run->reward : Offer.reward,
                    Run ? Run->research : Offer.research), Left + 580, Row, Color, LabelFont);
                Label(!Run ? TEXT("Available") : Run->ready() ? TEXT("Wallet full") : TEXT("Active"),
                    Left + 844, Row, Run && Run->ready() ? Amber : Color, LabelFont);
            }
            const auto& Pick = Hunts::Offers[Selected];
            const auto* Current = Hunts::find(Fight, Pick.species);
            Label(FString::Printf(TEXT("%s    /    %.0f damage per shot    /    %.0f m range    /    %d CR shared bounty"),
                UTF8_TO_TCHAR(Pick.target().model), Pick.target().damage, Pick.target().range * .01, Pick.target().reward),
                Left, 670, White, LabelFont);
            Label(Current && Current->ready() ? TEXT("Payment pending. Make room in your wallet or press 6 to forfeit the reward.") :
                Current ? TEXT("6    Abandon this hunt and lose its progress") :
                Active == Hunts::Limit ? TEXT("Complete or abandon a hunt to free a slot.") : TEXT("5    Accept this hunt"),
                Left, 706, Ice, KeyFont);
            Label(TEXT("Damage the target to earn full hunt progress. Rewards pay automatically. Abandoning is free."),
                Left, 738, Muted, LabelFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Shipyard)
        {
            const float X = Left, Y = 166.f, Detail = X + 635.f;
            const auto& Catalog = DorbitFlight::ShipCatalog;
            const uint32 Selected = Pilot->ShipIndex;
            const auto& Spec = Catalog[Selected];
            const bool bOwned = Fight.yard.owns(Selected);
            const auto Fit = DorbitFlight::shipLoadout(Inventory, Selected);
            const auto Stats = DorbitFlight::shipStats(Inventory, Selected);
            const auto Fitted = Fit.boosts.stats(Stats.generators);
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 1330 * Scale, 300 * Scale);
            Label(Pilot->bCampaign ? TEXT("SHIPYARD    /    Arrows select    /    Home shows active ship    /    Tab for journal") :
                TEXT("SHIPYARD    /    Arrows select    /    Home shows active ship    /    Tab for services"), X, Y, Ice, KeyFont);
            for (uint32 I = 0; I < Catalog.size(); ++I)
            {
                const float Column = X + (I / 6) * 302.f, Row = Y + 38 + (I % 6) * 27.f;
                const bool bHere = I == Fight.yard.active;
                const FLinearColor Color = I == Selected ? Amber : bHere ? Ice : White;
                Label(FString::Printf(TEXT("%s %s"), I == Selected ? TEXT(">") : TEXT(" "),
                    UTF8_TO_TCHAR(Catalog[I].name)), Column, Row, Color, LabelFont);
                const FString Status = bHere ? TEXT("ACTIVE") : Fight.yard.owns(I) ? TEXT("Parked") :
                    FString::Printf(TEXT("%u CR"), Catalog[I].price);
                Label(Status, Column + 270, Row, Color, LabelFont, 1.f);
            }
            Label(FString::Printf(TEXT("%s    /    %s"), UTF8_TO_TCHAR(Spec.name),
                Selected == Fight.yard.active ? TEXT("Active") : bOwned ? TEXT("Parked") : TEXT("Empty hull")), Detail, Y + 38, Amber, KeyFont);
            Label(FString::Printf(TEXT("Hull %.0f    /    Hold %u of %u    /    Base speed %u m/s"),
                Fight.skills.hull(Spec.hull), uint32(DorbitFlight::cargoUnits(Fit.cargo)), DorbitFlight::shipHold(Fight, Selected),
                Spec.speed), Detail, Y + 65, White, LabelFont);
            const auto Used = uint32(std::count_if(Fit.generators.begin(), Fit.generators.end(),
                [](uint32 Item) { return Item != DorbitFlight::Generators::Empty; }));
            const auto& Extras = Fight.utilities.hulls[Selected];
            Label(FString::Printf(TEXT("Lasers %u/%u    Generators %u/%u    Extras %u/%u    Launcher %u/1"),
                Stats.lasers, Spec.lasers, Used, Spec.generators, DorbitFlight::Utilities::count(Extras.occupied(Fit.robot, Fit.controller)),
                Extras.capacity(Spec.extras), Fit.rack ? 1u : 0u),
                Detail, Y + 92, White, LabelFont);
            Label(FString::Printf(TEXT("Speed %.1f m/s    Shift %.1f m/s    Shield %.0f"),
                bOwned ? Fitted.speed : double(Spec.speed), bOwned ? Fitted.boost : Spec.speed + 42., Fitted.shield),
                Detail, Y + 119, White, LabelFont);
            Label(FString::Printf(TEXT("Pulse I vs Sentinel    %.1f damage    /    %s"),
                DorbitFlight::LaserBay::damage(Fit.lasers, Fight.skills.bonus(DorbitFlight::Skill::Targeting),
                    Fit.boosts, Fight.engineering.fitted[Selected].lasers),
                Fit.rack ? (Fit.rack == 1 ? TEXT("Rook I") : TEXT("Rook II")) : TEXT("No launcher")),
                Detail, Y + 146, White, LabelFont);
            Label(Fight.shipment.sequence && Fight.yard.recipient == Selected ? TEXT("Foundry shipment inbound") :
                TEXT("Cargo, boosts and fitted items stay aboard. Ammunition is shared."), Detail, Y + 173, Ice, LabelFont);
            Label(TEXT("1  Buy empty hull    /    2  Switch at Outpost 01    /    Switching keeps hull points up to capacity and unloads rockets"),
                X, Y + 218, Ice, KeyFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Boosts)
        {
            const float X = Left, Y = 166.f;
            const uint32 Selected = BoostResources[Pilot->BoostIndex], Amount = Pilot->BoostAmount;
            const bool bEnough = Amount <= Fight.hold[Selected];
            static const TCHAR* const Groups[] = {TEXT("Lasers"), TEXT("Rockets"), TEXT("Shields"), TEXT("Engines")};
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 1280 * Scale, 310 * Scale);
            Label(TEXT("RESOURCE BOOSTS    /    Up or Down to select cargo    /    Tab for shipyard"), X, Y, Ice, KeyFont);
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
            Label(FString::Printf(TEXT("Transport %s    /    %u units selected    /    %u s trip    /    To %s in %u s"),
                bPower ? TEXT("online") : TEXT("offline"), Units, Units ? DorbitFlight::Shipment::duration(Units) : 0u,
                UTF8_TO_TCHAR(DorbitFlight::ShipCatalog[Order.sequence ? Fight.yard.recipient : Fight.yard.active].name),
                Order.sequence ? Order.arrival - Lab.lastUtc : 0u), X, Y + 158, Ice, LabelFont);
            Label(TEXT("Home clears all    /    End fills with selected ore    /    Express and finish each cost 125,000 CR"),
                X, Y + 191, Muted, LabelFont);
            Label(TEXT("1  Send    /    Shift+2  Express    /    Shift+3  Finish current delivery"), X, Y + 224, Ice, KeyFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Lasers)
        {
            const auto Fit = DorbitFlight::shipLoadout(Inventory, Fight.yard.active);
            const auto& Catalog = DorbitFlight::LaserCatalog;
            const float X = Left, Y = 166.f;
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 1200 * Scale, 302 * Scale);
            Label(TEXT("LASERS    /    Up or Down for model    /    Left or Right for slot    /    Tab for shipping"),
                X, Y, Ice, KeyFont);
            for (uint32 I = 0; I < 5; ++I)
            {
                const auto& Item = Catalog[I];
                const uint32 Stored = StoredGear.lasers[I];
                const FString Price = Item.price ? FString::Printf(TEXT("%u CR"), Item.price) : TEXT("Gate reward");
                Label(FString::Printf(TEXT("%s %s    %.0f damage    %s    /    %u stored"), I == Pilot->LaserIndex ? TEXT(">") : TEXT(" "),
                    UTF8_TO_TCHAR(Item.name), Item.damage, *Price, Stored), X, Y + 40 + I * 26.f,
                    I == Pilot->LaserIndex ? Amber : White, LabelFont);
            }
            for (uint32 I = 0; I < ActiveHull.lasers; ++I)
            {
                const auto Model = Fit.lasers[I];
                FString Name = Model ? UTF8_TO_TCHAR(Catalog[Model-1].name) : TEXT("Empty");
                if (auto Grade = Fight.engineering.fitted[Fight.yard.active].lasers[I])
                    Name += FString::Printf(TEXT(" +%u"), DorbitFlight::Engineering::level(Grade));
                Label(FString::Printf(TEXT("%s Slot %u    %s"), I == Pilot->LaserSlot ? TEXT(">") : TEXT(" "), I + 1, *Name),
                    X + 600.f + (I / 5) * 186.f, Y + 40 + (I % 5) * 26.f, I == Pilot->LaserSlot ? Amber : White, LabelFont);
            }
            Label(TEXT("Tern IV deals 15% extra damage against aliens. Each equipped laser spends one round."), X, Y + 174, Muted, LabelFont);
            Label(FString::Printf(TEXT("Selected ammunition    Pulse %s    /    %.2f damage per volley against aliens"),
                Tiers[Pilot->Pulse], DorbitFlight::LaserBay::damage(Fit.lasers, Fight.skills.bonus(DorbitFlight::Skill::Targeting),
                    Fight.boosts, Fight.engineering.fitted[Fight.yard.active].lasers) * (1 + Pilot->Pulse)),
                X, Y + 201, White, LabelFont);
            Label(TEXT("1  Buy    /    2  Fit highest level    /    3  Store    /    0  Engineering and individual copies"), X, Y + 240, Ice, KeyFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Generators)
        {
            const auto Fit = DorbitFlight::shipLoadout(Inventory, Fight.yard.active);
            const auto Stats = Fight.boosts.stats(DorbitFlight::shipStats(Inventory).generators);
            const auto& Catalog = DorbitFlight::GeneratorCatalog;
            const float X = Left, Y = 166.f;
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 1470 * Scale, 340 * Scale);
            Label(TEXT("GENERATORS    /    Up or Down for model    /    Left or Right for slot    /    Tab for lasers"),
                X, Y, Ice, KeyFont);
            for (uint32 I = 0; I < 14; ++I)
            {
                const auto& Spec = Catalog[I];
                const FString Price = Spec.price ? FString::Printf(TEXT("%u CR"), Spec.price) :
                    (I == DorbitFlight::Generators::Ion ? TEXT("Starter") : TEXT("Gate reward"));
                Label(FString::Printf(TEXT("%s %s    %s    /    %u stored"), I == Pilot->GeneratorIndex ? TEXT(">") : TEXT(" "),
                    UTF8_TO_TCHAR(Spec.name), *Price, StoredGear.generators[I]), X + (I / 7) * 395.f,
                    Y + 40 + (I % 7) * 24.f, I == Pilot->GeneratorIndex ? Amber : White, LabelFont);
            }
            for (uint32 I = 0; I < ActiveHull.generators; ++I)
            {
                const auto Model = Fit.generators[I];
                FString Name = Model == DorbitFlight::Generators::Empty ? TEXT("Empty") : UTF8_TO_TCHAR(Catalog[Model].name);
                if (auto Grade = Fight.engineering.fitted[Fight.yard.active].generators[I])
                    Name += FString::Printf(TEXT(" +%u"), DorbitFlight::Engineering::level(Grade));
                Label(FString::Printf(TEXT("%s Slot %u    %s"), I == Pilot->SlotIndex ? TEXT(">") : TEXT(" "), I + 1, *Name),
                    X + 800.f + (I / 5) * 212.f, Y + 40 + (I % 5) * 24.f, I == Pilot->SlotIndex ? Amber : White, LabelFont);
            }
            const auto& Item = Catalog[Pilot->GeneratorIndex];
            Label(FString::Printf(TEXT("Selected    +%.0f m/s    +%.0f shield    %.0f%% absorption    +%.2f%% regeneration"),
                Item.speed, Item.shield, 100. * Item.absorption, 100. * Item.regenBonus), X, Y + 220, Ice, LabelFont);
            Label(FString::Printf(TEXT("Fitted    %.1f m/s    %.1f boosted    %.0f shield    %.1f%% absorption    %.1f shield/s"),
                Stats.speed, Stats.boost, Stats.shield, 100. * Stats.absorption, Stats.regenPerSecond()), X, Y + 246, White, LabelFont);
            Label(TEXT("1  Buy    /    2  Fit highest level    /    3  Store    /    0  Engineering and individual copies"), X, Y + 280, Ice, KeyFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Extras && Pilot->bUtilities)
        {
            namespace U = DorbitFlight::Utilities;
            const auto& Fit = Fight.utilities.hulls[Fight.yard.active];
            const float X = Left, Y = 166.f;
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 1160 * Scale, 360 * Scale);
            Label(FString::Printf(TEXT("UTILITIES    /    %u of %u slots    /    Up and Down select    /    Left or Right for repairs"),
                U::count(Fit.occupied(Fight.kit.model, Fight.kit.controller)), Fit.capacity(ActiveHull.extras)), X, Y, Ice, KeyFont);
            for (uint32 I = 0; I < U::Catalog.size(); ++I)
            {
                const auto& Spec = U::Catalog[I];
                const uint32 Bit = 1u << I;
                const bool bSelected = I == Pilot->UtilityIndex;
                const float Row = Y + 40 + I * 30;
                const auto Color = bSelected ? Amber : White;
                Label(FString::Printf(TEXT("%s %s"), bSelected ? TEXT(">") : TEXT(" "), UTF8_TO_TCHAR(Spec.name)),
                    X, Row, Color, LabelFont);
                Label(FString::Printf(TEXT("%u CR    /    %u owned    %u stored"), Spec.price, Fight.utilities.owned[I],
                    StoredGear.extras[3 + I]), X + 220, Row, Color, LabelFont);
                Label(!(Fit.fitted & Bit) ? TEXT("UNFITTED") : I < 2 ? TEXT("FITTED") :
                    (Fit.enabled & Bit) ? TEXT("ON") : TEXT("OFF"), X + 650, Row, Color, LabelFont);
                if (Fit.expanded & Bit) Label(TEXT("Junction slot"), X + 795, Row, Ice, LabelFont);
            }
            Label(TEXT("1  Buy (Shift for duplicates)    /    2  Fit    /    3  Store    /    4  Toggle selected controller"),
                X, Y + 174, Ice, LabelFont);
            Label(TEXT("Stowaway doubles cargo space. Junction adds two slots and occupies one."),
                X, Y + 207, White, LabelFont);
            Label(FString::Printf(TEXT("Storing Junction also stores %u items in its slots. Controllers start off."),
                U::count(Fit.expanded)), X, Y + 234, White, LabelFont);
            Label(FString::Printf(TEXT("Quartermaster    /    5  Cycle Pulse %s    /    Below 1,000 buy 10,000 for %u CR"),
                Tiers[Fit.pulse], U::refillPrice(Fit.pulse)), X, Y + 261, White, LabelFont);
            Label(TEXT("Regulator spends one strongest ore per empty boost, shields before engines."),
                X, Y + 288, White, LabelFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Extras)
        {
            const auto& Kit = Fight.kit;
            const float X = Left, Y = 166.f;
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 1160 * Scale, 276 * Scale);
            Label(FString::Printf(TEXT("REPAIRS    /    %u slots    /    Shift buys duplicates    /    Left or Right for utilities"),
                Fight.utilities.hulls[Fight.yard.active].capacity(ActiveHull.extras)), X, Y, Ice, KeyFont);
            const TCHAR* Names[] = {TEXT("Mender I"), TEXT("Mender II"), TEXT("Watchdog")};
            for (uint32 I = 0; I < 3; ++I)
            {
                const bool bFitted = I < 2 ? Kit.model == I + 1 : Kit.controller != 0;
                Label(FString::Printf(TEXT("%u  Buy %s    %u CR    /    %u owned    %u stored    /    %u  Fit    %s"),
                    I + 1, Names[I], Kit.Price[I], Kit.owned[I], StoredGear.extras[I], I + 4, bFitted ? TEXT("FITTED") : TEXT("")),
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
            Label(FString::Printf(TEXT("4    Rook I launcher    500,000 CR    /    %u owned    %u stored"), Fight.racks[0], StoredGear.racks[0]), X, Y + 126, White, LabelFont);
            Label(FString::Printf(TEXT("5    Rook II launcher    1,500,000 CR    /    %u owned    %u stored"), Fight.racks[1], StoredGear.racks[1]), X, Y + 156, White, LabelFont);
            Label(FString::Printf(TEXT("6  Fit Rook I    7  Fit Rook II    8  Store    /    Fitted    %s"),
                Fight.capacity == 3 ? TEXT("Rook I") : Fight.capacity == 5 ? TEXT("Rook II") : TEXT("None")), X, Y + 186, White, LabelFont);
            Label(TEXT("Arrows change quantity    /    Home resets    /    End selects maximum"), X, Y + 212, Muted, LabelFont);
            if (Fight.racks[0] || Fight.racks[1])
                Label(TEXT("Hold Shift to buy another launcher of a type you own."), X, Y + 236, Amber, LabelFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Services)
        {
            const float X = Left, Y = 166.f;
            DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 520 * Scale, 348 * Scale);
            Label(TEXT("OUTPOST 01    /    Tab for armory    /    B to close"), X, Y, Ice, KeyFont);
            Label(FString::Printf(TEXT("1    Sell cargo    +%u CR"), Fight.sale), X, Y + 36, White, LabelFont);
            Label(TEXT("2    Buy Tern I laser    10,000 CR"), X, Y + 66, White, LabelFont);
            Label(FString::Printf(TEXT("3    Fit Tern I    %u in storage"), Fight.stored), X, Y + 96, White, LabelFont);
            Label(TEXT("4    Buy 100 Pulse I rounds    10 CR"), X, Y + 126, White, LabelFont);
            Label(DorbitFlight::Hunts::find(Fight, DorbitFlight::Species::Sentinel) ? TEXT("6    Abandon Sentinel hunt") :
                TEXT("5    Hunt 2 Sentinels    +4,500 CR and 2 RP"), X, Y + 156, White, LabelFont);
            Label(FString::Printf(TEXT("7    Shipyard    /    Research points    %u"), Fight.points), X, Y + 186, Ice, LabelFont);
            Label(TEXT("8  Hunts    /    9  Gates    /    0  Engineering"), X, Y + 216, Ice, LabelFont);
            Label(TEXT("Dock or fit within 120 m, at 8 m/s or less, 5 s after a hit."), X, Y + 246, Muted, LabelFont);
            if (Pilot->bCampaign) Label(TEXT("L    Campaign     /     PgUp    Roll Call"), X, Y + 270, Ice, KeyFont);
            if (Pilot->Link) Label(TEXT("F8    Trade with a pilot"), X, Y + 296, Ice, KeyFont);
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
        if (!Pilot->bStation && ActiveGate)
        {
            const bool bVictory = GateRun.phase == Galaxy::Phase::Victory;
            const bool bFighting = GateRun.phase == Galaxy::Phase::Fighting;
            const uint32 Seconds = (GateRun.ticks + 59) / 60;
            FString Stage;
            if (bVictory) Stage = FString::Printf(TEXT("Victory    /    Closing in %u s"), Seconds);
            else if (!GateRun.pilots) Stage = TEXT("Paused    /    Enter on M1");
            else if (bFighting) Stage = FString::Printf(TEXT("Wave %u / %u"), GateRun.wave, ActiveGate->waves);
            else Stage = FString::Printf(TEXT("Wave %u / %u in %u s"), GateRun.wave + 1, ActiveGate->waves, Seconds);
            Label(FString::Printf(TEXT("%s    /    %s    /    %u %s    /    %u %s"),
                UTF8_TO_TCHAR(ActiveGate->name), *Stage, GateRun.pilots, GateRun.pilots == 1 ? TEXT("pilot") : TEXT("pilots"),
                GateRun.lives, GateRun.lives == 1 ? TEXT("life") : TEXT("lives")), W * .5f, 104, Ice, KeyFont, .5f);
            if (Arena && bFighting && GateRun.bossPhase && !Fight.contacts[Arena->size() - 1].respawn)
            {
                Galaxy::Boss Boss;
                Boss.phase = GateRun.bossPhase;
                Label(FString::Printf(TEXT("Phase %u    /    %s"), Boss.phase, UTF8_TO_TCHAR(Boss.warning(GateRun.map))),
                    W * .5f, 158, Amber, KeyFont, .5f);
            }
            else if (!Arena && !bVictory && GateRun.lives)
                Label(TEXT("B then 9    /    3 to mark the gate"), W * .5f, 158, Ice, LabelFont, .5f);
        }
        if (Pilot->bCampaign && (!Arena || Pilot->bStation))
        {
            namespace Story = DorbitFlight::Campaign;
            const auto State = Fight.campaign.state;
            const auto* Current = State.current();
            const auto Goal = Story::marker(Fight, Drive.Ship);
            const FLinearColor Gold(1.f, .79f, .22f);
            const auto Wrap = [&](const FString& Text, float Width) -> const TArray<FString>&
            {
                const FString Key = FString::FromInt(int32(Width)) + TEXT("/") + Text;
                if (const auto* Cached = CampaignLines.Find(Key)) return *Cached;
                if (CampaignLines.Num() >= 24) CampaignLines.Reset();
                TArray<FString> Rows, Paragraphs;
                Text.ParseIntoArrayLines(Paragraphs);
                for (const FString& Paragraph : Paragraphs)
                {
                    TArray<FString> Words;
                    Paragraph.ParseIntoArrayWS(Words);
                    FString Row;
                    for (const FString& Word : Words)
                    {
                        const FString Candidate = Row.IsEmpty() ? Word : Row + TEXT(" ") + Word;
                        float LineWidth = 0.f, Height = 0.f;
                        Canvas->TextSize(LabelFont, Candidate, LineWidth, Height);
                        if (!Row.IsEmpty() && LineWidth > Width)
                        {
                            Rows.Add(Row);
                            Row = Word;
                        }
                        else Row = Candidate;
                    }
                    Rows.Add(Row);
                }
                return CampaignLines.Add(Key, MoveTemp(Rows));
            };
            const auto Lines = [&](const FString& Text, float X, float Y, float Width, FLinearColor Color)
            {
                for (const FString& Row : Wrap(Text, Width))
                {
                    Label(Row, X, Y, Color, LabelFont);
                    Y += 24.f;
                }
                return Y;
            };
            const auto Objective = Story::objective(State, Fight.campaign.scanning * DorbitFlight::TickSeconds);
            const auto Guide = Current ? Story::instructions(*Current, int32(Drive.Ship.map)) : std::string();
            namespace Side = DorbitFlight::RollCall;
            const auto& Jobs = Fight.jobs.state;
            const auto Info = Side::instruments(Fight.jobs, Drive.Ship);
            if (Pilot->bStation && Pilot->Panel == EServicePanel::RollCall)
            {
                DrawRect(Ink, (Left - 18) * Scale, 142 * Scale, 1400 * Scale, 658 * Scale);
                Side::DrawBoard(Jobs, Pilot->JobBoard, Left, LabelFont, KeyFont, Label, Lines);
            }
            else if (Pilot->bStation && Pilot->Panel == EServicePanel::Journal)
            {
                const int32 Entry = FMath::Clamp(Pilot->JournalPage, 0, FMath::Min(int32(State.step), Story::Count - 1));
                const bool bActive = Entry == State.step && Current;
                const auto& Mission = Story::Steps[Entry];
                const auto& Chapter = Story::Chapters[Story::chapter(Entry)];
                const float X = Left, Y = 166.f;
                DrawRect(Ink, (X - 18) * Scale, (Y - 24) * Scale, 778 * Scale, 658 * Scale);
                Label(TEXT("CAMPAIGN    /    Up and Down for radio log    /    End for latest    /    L to close"),
                    X, Y, Ice, KeyFont);
                Label(FString::Printf(TEXT("%s    /    %s    /    %02d of 64"),
                    UTF8_TO_TCHAR(Chapter.label), UTF8_TO_TCHAR(Chapter.title), Entry + 1), X, Y + 40, Muted, LabelFont);
                Label(FString::Printf(TEXT("%s    /    %s"), UTF8_TO_TCHAR(Mission.title),
                    UTF8_TO_TCHAR(Mission.contact.name)), X, Y + 72, Gold, KeyFont);
                float Row = Lines(UTF8_TO_TCHAR(Mission.briefing), X, Y + 112, 730, White);
                if (bActive)
                {
                    Row = Lines(UTF8_TO_TCHAR(Objective.c_str()), X, Row + 16, 730, Gold);
                    Row = Lines(UTF8_TO_TCHAR(Guide.c_str()), X, Row + 8, 730, White);
                    if (Goal.plot) Row = Lines(TEXT("Close the journal and press Z in flight to plot this route."),
                        X, Row + 8, 730, Ice);
                }
                else
                {
                    const auto Debrief = Story::debrief(Mission, State);
                    Row = Lines(UTF8_TO_TCHAR(Debrief.c_str()), X, Row + 16, 730, Ice);
                }
                const auto Reward = Story::rewardText(Mission.reward);
                Lines(UTF8_TO_TCHAR(Reward.c_str()), X, Row + 16, 730, Muted);
                if (bActive && Mission.type == Story::Type::Deliver)
                    Label(FString::Printf(TEXT("1    Deliver 5 Cinderite    /    %u in hold"), Fight.hold[0]),
                        X, Y + 410, Gold, KeyFont);
                if (bActive && State.canSkip())
                {
                    const auto Remaining = Story::rewardText(Story::remaining(State));
                    Label(Pilot->ConfirmChapter == Story::chapter(Entry) ?
                        TEXT("Shift + 2    Confirm skip    /    L to cancel") : TEXT("2    Review chapter skip"),
                        X, Y + 458, Gold, KeyFont);
                    Lines(FString::Printf(TEXT("Skip the rest of %s and receive %s, subject to storage limits."),
                        UTF8_TO_TCHAR(Chapter.title), UTF8_TO_TCHAR(Remaining.c_str())), X, Y + 488, 730, Muted);
                }
                if (State.complete() && Entry == Story::Count - 1)
                    Label(State.channel == Story::Channel::Private ? TEXT("STORY COMPLETE    /    Private call") :
                        TEXT("STORY COMPLETE    /    Public broadcast"), X, Y + 494, Gold, KeyFont);
                namespace Field = DorbitFlight::Expedition;
                const auto& Log = Fight.expedition;
                const auto Map = Drive.Ship.map;
                const int32 SectorSlot = Field::index(Map);
                const int32 Target = Log.state.route(Map, Log.stages[Map]);
                Label(State.beaconLit() ? TEXT("Your approach beacon is online") : TEXT("Your approach beacon is offline"),
                    X, Y + 584, Ice, LabelFont);
                const float Board = X + 828;
                DrawRect(Ink, (Board - 18) * Scale, (Y - 24) * Scale, 584 * Scale, 658 * Scale);
                Label(TEXT("RECLAMATION    /    Shared facilities"), Board, Y, Ice, KeyFont);
                for (int32 I = 0; I < Field::Count; ++I)
                {
                    const auto Stage = Log.stages[DorbitFlight::SectorRoutes::Sectors[I].id];
                    Label(FString::Printf(TEXT("M%d    %s"), I + 1, UTF8_TO_TCHAR(Field::Sites[I].name)),
                        Board, Y + 50 + 34 * I, I == SectorSlot ? Gold : White, LabelFont);
                    Label(UTF8_TO_TCHAR(Field::Status[Stage]), Board + 540, Y + 50 + 34 * I,
                        Stage == 2 ? Ice : Stage == 0 ? Muted : Amber, LabelFont, 1.f);
                }
                if (Arena)
                    Label(TEXT("Return to a sector to resume surveying."), Board, Y + 250, Muted, LabelFont);
                else
                {
                    Label(TEXT("Your local survey    /    N select    P plot"), Board, Y + 250, Ice, KeyFont);
                    for (int32 I = 0; I < Field::Hub; ++I)
                    {
                        const bool bKnown = (Log.state.archive & Field::State::bit(SectorSlot, I)) != 0;
                        const auto* Title = Log.state.located(SectorSlot, I) ? Field::name(Map, I) : "Unknown signal";
                        Label(UTF8_TO_TCHAR(Title), Board, Y + 290 + 32 * I, bKnown ? Ice : White, LabelFont);
                        Label(bKnown ? TEXT("Archived") : TEXT("Pending"), Board + 540, Y + 290 + 32 * I, Muted, LabelFont, 1.f);
                    }
                    if (Target >= 0)
                        Label(FString::Printf(TEXT("%s    /    %s"), Target == Field::Beacon ? TEXT("Repair") : TEXT("Next stop"),
                            UTF8_TO_TCHAR(Field::name(Map, Target))), Board, Y + 440, Gold, KeyFont);
                    const auto& Memory = Field::Memories[SectorSlot];
                    if (Log.state.recovered(SectorSlot))
                    {
                        Label(UTF8_TO_TCHAR(Memory.title), Board, Y + 474, Gold, KeyFont);
                        Label(FString::Printf(TEXT("Engineering    -%d%%"), Log.state.discount()),
                            Board + 540, Y + 474, Ice, LabelFont, 1.f);
                        Lines(UTF8_TO_TCHAR(Memory.log), Board, Y + 506, 540, White);
                    }
                    else if (Log.state.search(SectorSlot))
                    {
                        Label(TEXT("Lost memory    /    N select search area    P plot"), Board, Y + 474, Gold, KeyFont);
                        Lines(UTF8_TO_TCHAR(Memory.hint), Board, Y + 508, 540, White);
                        Label(TEXT("Pass within 20 m of the gold fragments."), Board, Y + 590, Muted, LabelFont);
                    }
                    else
                    {
                        Lines(TEXT("Hold within 42 m for 3 seconds to scan. Two archives reveal a memory search area. Survey four signals for repeat circuits at an online facility."), Board, Y + 482, 540, Muted);
                        Label(TEXT("J    Jump within 65 m of either online endpoint"), Board, Y + 596, Ice, LabelFont);
                    }
                }
            }
            else if (!Pilot->bStation && Jobs.tracked >= 0)
            {
                const float X = Right - 475.f;
                DrawRect(Ink, (X - 16) * Scale, 78 * Scale, 508 * Scale, 284 * Scale);
                const bool bPlotting = Drive.Destination == JobDestination && Drive.Navigator.enabled();
                Side::DrawGuide(Fight.jobs, Info, Drive.Ship, X, bPlotting, LastRescuePulse, KeyFont, Label, Lines, Meter);
                if (Drive.Destination == JobDestination &&
                    Drive.Navigator.status() == DorbitFlight::FlightAutopilot::Status::Blocked)
                    Label(TEXT("Route blocked    /    Steer clear and try again"), X, 378, Amber, KeyFont);
            }
            else if (!Pilot->bStation)
            {
                const float X = Right - 475.f;
                Label(TEXT("PgUp    /    Roll Call"), X, 360.f, Side::Tint, KeyFont);
                DrawRect(Ink, (X - 16) * Scale, 78 * Scale, 508 * Scale, (Current ? 218 : 48) * Scale);
                Label(Current ? FString::Printf(TEXT("L    /    %02d of 64    /    %s"), int32(State.step) + 1,
                    UTF8_TO_TCHAR(Current->title)) : FString(TEXT("L    /    Campaign complete    /    Radio log")),
                    X, 103, Gold, KeyFont);
                if (Current)
                {
                    float Row = Lines(UTF8_TO_TCHAR(Objective.c_str()), X, 132, 472, White);
                    Row = Lines(UTF8_TO_TCHAR(Guide.c_str()), X, Row + 4, 472, Muted);
                    if (Fight.campaign.scanning)
                    {
                        const auto Channel = Fight.campaign.channel;
                        Label(Channel == Story::Channel::Private ? TEXT("PRIVATE") :
                            Channel == Story::Channel::Public ? TEXT("PUBLIC") : TEXT("SCANNING"), X, Row + 7, Gold, KeyFont);
                        Meter(X + 112, Row + 7, 344, Fight.campaign.scanning / (60.f * Current->required), Gold);
                    }
                    else if (Goal.name)
                    {
                        const auto Range = FlightRange(FMath::Sqrt((Goal.position - Drive.Ship.position()).squared()));
                        const TCHAR* Route = Drive.Destination == StoryDestination && Drive.Navigator.enabled() ?
                            TEXT("    /    Z cancel") : Goal.plot && !Drive.Ship.docked ? TEXT("    /    Z plot") : TEXT("");
                        Label(FString::Printf(TEXT("%s    %s%s"), UTF8_TO_TCHAR(Goal.name), *Range, Route),
                            X, Row + 7, Gold, KeyFont);
                    }
                    else if (Current->type == Story::Type::Kill && int32(Drive.Ship.map) == Story::destination(*Current))
                        Label(std::string_view(Current->kind) == "Scout" ?
                            TEXT("Leave protection and release cruise for a Scout") : TEXT("Waiting for patrol to respawn"),
                            X, Row + 7, Gold, KeyFont);
                    if (Drive.Destination == StoryDestination &&
                        Drive.Navigator.status() == DorbitFlight::FlightAutopilot::Status::Blocked)
                        Label(TEXT("Route blocked    /    Steer clear and try again"), X, 304, Amber, KeyFont);
                    if (Story::carryingSpores(State, int32(Drive.Ship.map), Drive.Ship))
                        Label(TEXT("Quarantine    /    Spores aboard"), X, 330, Gold, KeyFont);
                    if (Goal.name && !Drive.Ship.docked && !Fight.rescue)
                    {
                        const auto Mark = [&](DorbitFlight::Vector V, const TCHAR* Text, float Offset)
                        {
                            const FVector World(V.x, V.y, V.z);
                            FVector2D Pixel;
                            if (!PC->ProjectWorldLocationToScreen(World, Pixel, true) ||
                                Pixel.X < 42 * Scale || Pixel.X > (W - 42) * Scale ||
                                Pixel.Y < 68 * Scale || Pixel.Y > (H - 184) * Scale)
                            {
                                Bearing(World, Gold, Offset);
                                return;
                            }
                            const FVector2D At = Pixel / Scale;
                            for (int32 I = 0; I < 24; ++I)
                            {
                                const double A = I * 2. * UE_PI / 24.;
                                const double B = (I + 1) * 2. * UE_PI / 24.;
                                Stroke(At + FVector2D(FMath::Cos(A), FMath::Sin(A)) * 16.,
                                    At + FVector2D(FMath::Cos(B), FMath::Sin(B)) * 16., Gold, 2.f);
                            }
                            // Keep the marker caption clear of the mission and Roll Call text.
                            if (At.X > X - 110 && At.Y < 366)
                                Label(Text, FMath::Min(float(At.X) - 25.f, X - 28.f), At.Y, Gold, KeyFont, 1.f);
                            else
                                Label(Text, At.X, At.Y + 34, Gold, KeyFont, .5f);
                        };
                        const bool bInside = (Goal.position - Drive.Ship.position()).squared() <= Goal.radius * Goal.radius;
                        if (!bInside || Current->site.drift) Mark(Goal.position, UTF8_TO_TCHAR(Goal.name), 54.f);
                        if (bInside && (Current->site.align || Current->site.choice))
                        {
                            Mark(Story::flightPoint(Story::Hubs[Current->map]),
                                Current->site.choice ? TEXT("PRIVATE") : TEXT("AIM"), 68.f);
                            if (Current->site.choice) Mark(Story::flightPoint(Story::ReturnGate), TEXT("PUBLIC"), 84.f);
                        }
                    }
                }
            }
            if (!Pilot->bStation)
            {
                if (!Drive.Ship.docked && !Fight.rescue)
                    Side::DrawSites(Jobs, Info, Drive.Ship, *PC, Scale, W, H, KeyFont, Label, Stroke, Bearing);
                if (Fight.campaign.intercept)
                {
                    const auto& Alert = Story::Steps[Fight.campaign.intercept - 1];
                    DrawRect(Ink, (Left - 16) * Scale, 404 * Scale, 602 * Scale, 142 * Scale);
                    Label(TEXT("INTERCEPT    /    Tab to lock    Space to fire"), Left, 430, Amber, KeyFont);
                    const auto* Warning = Alert.site.intercept ? Alert.site.warning : "Scout inbound. Follow the gold bearing.";
                    Lines(UTF8_TO_TCHAR(Warning), Left, 464, 564, White);
                }
                else if (FPlatformTime::Seconds() < Pilot->RadioUntil && !Pilot->Transmission.IsEmpty())
                {
                    const auto& Rows = Wrap(Pilot->Transmission, 564.f);
                    DrawRect(Ink, (Left - 16) * Scale, 404 * Scale, 602 * Scale, (62 + Rows.Num() * 24) * Scale);
                    Label(TEXT("RADIO    /    L for log"), Left, 430, Gold, KeyFont);
                    for (int32 I = 0; I < Rows.Num(); ++I)
                        Label(Rows[I], Left, 462 + I * 24, White, LabelFont);
                }
            }
        }
        const bool bJournal = Pilot->bStation &&
            (Pilot->Panel == EServicePanel::Journal || Pilot->Panel == EServicePanel::RollCall ||
             Pilot->Panel == EServicePanel::Hunts);
        if (!bJournal)
        {
            float Row = Pilot->bStation ? 538.f : 156.f;
            for (const auto& Offer : Hunts::Offers)
                if (const auto* Run = Hunts::find(Fight, Offer.species))
                {
                    Label(FString::Printf(TEXT("%.2s    %s    %u / %u    +%u CR    +%u RP%s"),
                        UTF8_TO_TCHAR(DorbitFlight::SectorRoutes::find(Offer.map)->name), UTF8_TO_TCHAR(Offer.target().model),
                        Run->progress, Run->required, Run->reward, Run->research, Run->ready() ? TEXT("    Wallet full") : TEXT("")),
                        Left, Row, Run->ready() ? Amber : Ice, LabelFont);
                    Row += 23.f;
                }
        }
        if (FPlatformTime::Seconds() < Pilot->PayoutUntil)
            Label(Pilot->HuntReceipt, Left, bJournal ? 890.f : Pilot->bStation ? 612.f : 390.f, Ice, KeyFont);
        if (FPlatformTime::Seconds() < Pilot->DeliveryUntil)
            Label(FString::Printf(TEXT("Foundry delivery to %s    +%u"),
                UTF8_TO_TCHAR(DorbitFlight::ShipCatalog[Pilot->DeliveryModel].name), Pilot->DeliveredUnits),
                Left, bJournal ? 916.f : Pilot->bStation ? 640.f : 338.f, Ice, KeyFont);
        if (!DorbitFlight::tradeAction(Pilot->Action) &&
            (Pilot->Action || (Fight.handled && FPlatformTime::Seconds() < Pilot->MessageUntil)))
        {
            using DorbitFlight::StationResult;
            const TCHAR* Message = TEXT("Request declined");
            switch (StationResult(Fight.result))
            {
            case StationResult::Ok: Message = TEXT("Confirmed"); break;
            case StationResult::ShipOwned: Message = TEXT("You already own this ship"); break;
            case StationResult::ShipMissing: Message = TEXT("Buy this hull before switching"); break;
            case StationResult::ShipActive: Message = TEXT("Already flying this ship"); break;
            case StationResult::Duplicate: Message = TEXT("Already processed"); break;
            case StationResult::Busy: Message = TEXT("Please try again"); break;
            case StationResult::OutOfRange: Message = TEXT("Approach within 50 m of the gate"); break;
            case StationResult::Stabilizing: Message = TEXT("Wait two seconds between jumps"); break;
            case StationResult::RelayOffline: Message = TEXT("Commission the local facility in the campaign"); break;
            case StationResult::RelayJammed: Message = !Drive.Ship.map && Assault.jam ?
                TEXT("Relay jammed. Repair the three emitters") : TEXT("Relay jammed. Hold within 42 m of the local beacon"); break;
            case StationResult::RelayRange: Message = TEXT("Approach within 65 m of the facility or local beacon"); break;
            case StationResult::OutOfService: Message = TEXT("Move closer, stop and wait 5 s after a hit"); break;
            case StationResult::NoStoredLaser: Message = TEXT("No laser in storage"); break;
            case StationResult::SlotsFull: Message = TEXT("No open laser slot"); break;
            case StationResult::InsufficientCredits: Message = TEXT("Insufficient credits"); break;
            case StationResult::CatchingUp: Message = TEXT("Foundry catching up, try again shortly"); break;
            case StationResult::SkillMax: Message = TEXT("Skill complete"); break;
            case StationResult::SkillLocked: Message = TEXT("Complete the preceding skill first"); break;
            case StationResult::ResearchCap: Message = TEXT("30 levels spent. Reset to specialize differently."); break;
            case StationResult::NeedPoint: Message = TEXT("Complete a hunt to earn research points"); break;
            case StationResult::CopyChanged: Message = TEXT("Item or level changed. Review the copy."); break;
            case StationResult::PathLocked: Message = TEXT("This copy already has a specialization"); break;
            case StationResult::GradeMax: Message = TEXT("Maximum equipment level reached"); break;
            case StationResult::NeedSurveys: Message = TEXT("Survey three hidden sites to unlock +6 and above"); break;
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
            case StationResult::HoldFull: Message = TEXT("Sell excess cargo before reducing hold capacity"); break;
            case StationResult::FixedModule: Message = TEXT("Fixed module"); break;
            case StationResult::Building: Message = TEXT("Upgrade in progress"); break;
            case StationResult::MaxLevel: Message = TEXT("Maximum module level"); break;
            case StationResult::NeedBasic: Message = TEXT("Upgrade Basic first"); break;
            case StationResult::NeedOre: Message = TEXT("Insufficient raw ore"); break;
            case StationResult::NoJob: Message = TEXT("No active upgrade"); break;
            case StationResult::Unbuilt: Message = TEXT("Build this module first"); break;
            case StationResult::RackFitted: Message = TEXT("Already fitted"); break;
            case StationResult::MissingRack: Message = TEXT("No launcher of this model in storage"); break;
            case StationResult::HuntActive: Message = TEXT("Hunt already active"); break;
            case StationResult::NoHunt: Message = TEXT("No active hunt for that target"); break;
            case StationResult::HuntsFull: Message = TEXT("Complete or abandon one of your three hunts first"); break;
            case StationResult::HuntChanged: Message = TEXT("Hunt changed. Check the board for the current run."); break;
            case StationResult::Docked: Message = TEXT("Launch before requesting repairs"); break;
            case StationResult::Empty: Message = TEXT("Cargo hold empty"); break;
            case StationResult::StoryChanged: Message = TEXT("Campaign objective changed. Check L for orders."); break;
            case StationResult::JobChanged: Message = TEXT("Check Roll Call for the current job status."); break;
            case StationResult::RewardFull: Message = TEXT("Make room for both credits and research points before deciding."); break;
            case StationResult::SignalActive: Message = TEXT("Operation already active"); break;
            case StationResult::SignalDone: Message = TEXT("Operation complete. Assemble the gate to repeat it."); break;
            case StationResult::GateBusy: Message = Assault.phase != DorbitFlight::Assault::Phase::Idle ?
                TEXT("Wait for the Outpost assault to end") : TEXT("Another gate run is still active"); break;
            case StationResult::NeedParts: Message = TEXT("Collect more gate parts"); break;
            case StationResult::GateClosed: Message = TEXT("This gate is closed"); break;
            case StationResult::NoLives: Message = TEXT("No lives left in this run"); break;
            case StationResult::Sealed: Message = TEXT("Clear the wave to unlock the exit"); break;
            case StationResult::WalletFull: Message = TEXT("Credit limit reached"); break;
            case StationResult::AmmoFull: Message = TEXT("Ammunition limit reached"); break;
            case StationResult::Dead: Message = TEXT("Wait for rescue"); break;
            default: break;
            }
            Label(Pilot->Action ? TEXT("Sending request") : Message, Left, bJournal ? 838.f : Pilot->bStation ? 506.f : 132.f, Amber, KeyFont);
        }
    }
    if (Fight.rescue)
        Label(FString::Printf(TEXT("Rescue in %d s"), (Fight.rescue + 59) / 60), W * .5f, 130, Amber, KeyFont, .5f);
    if (Pilot->bStation && (Pilot->Panel == EServicePanel::RollCall || Pilot->Panel == EServicePanel::Journal ||
        Pilot->Panel == EServicePanel::Hunts)) return;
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
    // The speed gauge and target readout also use lines and meters.
    Labels.Emplace(FVector2D(Left - 8, Base - 70), FVector2D(Left + 280, Base + 10));
    Labels.Emplace(FVector2D(Right - 320, Base - (Combat.Selected ? 98 : 45)), FVector2D(Right + 8, Base + 12));
    const auto Clear = [&](FVector2D At, FVector2D Half)
    {
        const FBox2D Bounds(At - Half, At + Half);
        return !Labels.ContainsByPredicate([&](const FBox2D& Used) { return Used.Intersect(Bounds); });
    };
    bool bVisible = false, bObscured = false;
    int32 WarningRow = 0;
    for (const auto& Unit : Fight.contacts)
    {
        if (!Unit.id) continue;
        const auto& Stats = DorbitFlight::ContactCatalog[uint32(Unit.species)];
        using AttackKind = DorbitFlight::AttackKind;
        const TCHAR* Attack = Stats.attack == AttackKind::Charge ? TEXT("CHARGE") :
            Stats.attack == AttackKind::Fan ? TEXT("FAN") : Stats.attack == AttackKind::Burst ? TEXT("BURST") :
            Stats.attack == AttackKind::Laser ? TEXT("LASER") : TEXT("LANCE");
        if (!Fight.rescue && Unit.warning)
        {
            const bool bLocked = Unit.phase == DorbitFlight::LancePhase::Locked;
            Label(FString::Printf(TEXT("%s %02u   /   %s %s"), UTF8_TO_TCHAR(Stats.model), Unit.id, Attack,
                bLocked ? TEXT("LOCKED   /   X to evade") : TEXT("aiming   /   Wait for lock")),
                W * .5f, 130 + 24 * WarningRow++, Amber, KeyFont, .5f);
        }
        for (int32 I = 0; I < 3; ++I)
            if (Unit.incoming & (1u << I)) Contact(Unit.bolts[I], Attack, Amber);
        if (Unit.loot)
        {
            const FVector Drop(Unit.drop.x, Unit.drop.y, Unit.drop.z);
            Contact(Unit.drop, FString::Printf(TEXT("Loot %u   %s   /   Fly within 12 m"), Unit.loot,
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
                if (!Clear(Corner, FVector2D(Arm + 1, Arm + 1))) continue;
                Stroke(Corner, Corner - FVector2D(DX * Arm, 0), Color, 2.f);
                Stroke(Corner, Corner - FVector2D(0, DY * Arm), Color, 2.f);
            }
            if (bLocked && Clear(Centre + FVector2D(DX * R, 0), FVector2D(10, 2)))
                Stroke(Centre + FVector2D(DX * R, 0), Centre + FVector2D(DX * (R + 9), 0), Amber, 2.f);
        }
        const FString Name = FString::Printf(TEXT("%s %02u"), UTF8_TO_TCHAR(Stats.model), Unit.id);
        float Width = 0.f, Height = 0.f;
        Canvas->TextSize(LabelFont, Name, Width, Height);
        const FVector2D Half(Width * .5f + 2.f, Height * .5f + 2.f);
        for (const FVector2D Offset : {FVector2D(0, -R - Half.Y - 3), FVector2D(0, R + Half.Y + 3),
            FVector2D(R + Half.X + 12, 0), FVector2D(-R - Half.X - 12, 0)})
        {
            const FVector2D At = Centre + Offset;
            if (At.X < Half.X || At.Y < Half.Y || At.X + Half.X > W || At.Y + Half.Y > H || !Clear(At, Half))
                continue;
            Label(Name, At.X, At.Y, Color, LabelFont, .5f);
            break;
        }
    }

    const auto& Stats = DorbitFlight::ContactCatalog[uint32(Focus.species)];
    const FString ContactName = FString::Printf(TEXT("%s %02u"), UTF8_TO_TCHAR(Stats.model), Combat.Focus).ToUpper();
    if (Focus.respawn && Arena)
    {
        Label(TEXT("No hostiles    /    P to approach the exit    /    J to return"), Right, Base, Ice, KeyFont, 1.f);
        return;
    }
    if (Focus.respawn)
    {
        if (Combat.Focus > DorbitFlight::ContactCount)
        {
            if (FPlatformTime::Seconds() < Combat.InterceptReceiptUntil)
                Label(FString::Printf(TEXT("%s DESTROYED    +%u CR"), *ContactName, Focus.share),
                    Right, Base - 29, Amber, KeyFont, 1.f);
            Label(TEXT("Target down    /    Tab for next"), Right, Base, White, LabelFont, 1.f);
            return;
        }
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
    const double Factor = Focus.species == DorbitFlight::Species::Harbinger ?
        DorbitFlight::Assault::durability(Fight.assault.pilots) : 1.;
    Health(TEXT("Shield"), Base - 54, Focus.shield, float(Stats.shield * Factor), Ice);
    Health(TEXT("Hull"), Base - 30, Focus.hull, float(Stats.hull * Factor), White);
    Label(TEXT("Space"), ContactX, Base, White, KeyFont);
    Label(LaserStatus(Fight.volley), ContactX + 68, Base, Combat.bAuto ? Amber : Muted, LabelFont);
}
