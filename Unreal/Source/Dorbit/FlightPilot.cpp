#include "FlightPilot.h"
#include "FlightLayout.h"
#include "Misc/ScopeExit.h"

#include "FlightCore.h"
#include "FlightReports.h"
#include "FlightContactHUD.h"
#include "FlightEquipmentFX.h"
#include "CampaignGuide.h"
#include "AssaultHUD.h"
#include "RollCallHUD.h"
#include "EngineeringHUD.h"
#include "StationComparisonHUD.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GateNavigation.h"
#include "PilotAccount.h"
#include "GuestStore.h"
#include "FlightLink.h"
#include "IssuedFlightCheck.h"
#include "CampaignCockpitCheck.h"
#include "MenuSessionCheck.h"
#include "FlightSector.h"
#include "Camera/CameraTypes.h"
#include "CanvasItem.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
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

UStaticMesh* AFlightPilot::LoadHull(uint32 Model)
{
    if (!ensure(Model < DorbitFlight::ShipCatalog.size())) return nullptr;
    const FString Name = UTF8_TO_TCHAR(DorbitFlight::ShipCatalog[Model].name);
    return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Trial/%s.%s"), *Name, *Name));
}

void AFlightPilot::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
    Super::SetupPlayerInputComponent(PlayerInputComponent);
    const auto* PC = Cast<APlayerController>(GetController());
    if (!PC || !PC->PlayerInput) return;
    // BaseInput also runs debug commands on map, cockpit, job and boost keys.
    // Disable those defaults on this player only. Leave custom chords intact.
    for (FKeyBind& Bind : PC->PlayerInput->DebugExecBindings)
    {
        if (Bind.Control || Bind.Shift || Bind.Alt || Bind.Cmd) continue;
        if ((Bind.Key == EKeys::F4 && Bind.Command == TEXT("viewmode lit_detaillighting")) ||
            (Bind.Key == EKeys::F5 && Bind.Command == TEXT("viewmode shadercomplexity")) ||
            (Bind.Key == EKeys::PageUp && Bind.Command == TEXT("NextDebugTarget")) ||
            (Bind.Key == EKeys::PageDown && Bind.Command == TEXT("PreviousDebugTarget")) ||
            (Bind.Key == EKeys::LeftShift && Bind.Command == TEXT("DebugManager.CycleToPreviousColumn")) ||
            (Bind.Key == EKeys::RightShift && Bind.Command == TEXT("DebugManager.CycleToNextColumn")))
            Bind.bDisabled = true;
    }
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
#endif
#if !UE_BUILD_SHIPPING
    FString IssuedMode;
    if (FParse::Value(FCommandLine::Get(), TEXT("DorbitIssued="), IssuedMode))
    {
        IssuedCheck = MakeShared<FIssuedFlightCheck>();
        if (!IssuedCheck->Start(IssuedMode, Server)) return;
    }
#endif
    if (bOnline) Link = MakeShared<FFlightLink>(Server);
    if (FFlightLink::IsWingman()) return;
    Menu.Load(FFlightMenu::SettingsPath());
    if (!Menu.Path.IsEmpty() && GetWorld()->WorldType == EWorldType::Game) FlightReports::Begin();
    Radio.Load(!Menu.Path.IsEmpty(), Menu.bMuted);
    Deck.Load(Menu.Path);
    // The editor import commandlet creates this asset after module startup.
#if WITH_EDITOR
    if (!AFlightSector::MenuPreviewRun())
#endif
    {
        HullMesh->SetStaticMesh(LoadHull(VisibleHull));
    }
    bTrial = FParse::Param(FCommandLine::Get(), TEXT("DorbitSmoke")) ||
        FParse::Param(FCommandLine::Get(), TEXT("DorbitTour"));
    const bool bJourney = FParse::Param(FCommandLine::Get(), TEXT("DorbitJourney")) ||
        FParse::Param(FCommandLine::Get(), TEXT("DorbitReturn"));
    bCrewCheck = FParse::Param(FCommandLine::Get(), TEXT("DorbitCrew")) ||
        FParse::Param(FCommandLine::Get(), TEXT("DorbitCrewReturn"));
    const bool bPair = FParse::Param(FCommandLine::Get(), TEXT("DorbitPairTest"));
    bCampaign = !bTrial && !bJourney && !bPair;
    MainMenu.bProbe = FParse::Param(FCommandLine::Get(), TEXT("DorbitMenu"));
#if !UE_BUILD_SHIPPING
    FString CockpitRoute;
    if (FParse::Value(FCommandLine::Get(), TEXT("DorbitCockpit="), CockpitRoute))
    {
        CockpitCheck = MakeShared<FCampaignCockpitCheck>();
        if (!bCrewCheck || !bCampaign || Link || MainMenu.bProbe || !CockpitCheck->Start(CockpitRoute))
        {
            UE_LOG(LogTemp, Error, TEXT("Invalid campaign cockpit check"));
            FPlatformMisc::RequestExit(false);
            return;
        }
    }
#endif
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

bool AFlightPilot::IsCockpitCheck() const
{
#if !UE_BUILD_SHIPPING
    return CockpitCheck.IsValid();
#else
    return false;
#endif
}

bool AFlightPilot::IsMenuCheck() const
{
#if WITH_EDITOR
    if (SessionCheck) return true;
#endif
    return MainMenu.bProbe;
}

bool AFlightPilot::CanResetGuest() const
{
    return !Link && !Joining && Solo && Guest && GuestSave && GuestSave->writable() && !bSaveError;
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
    const bool bDirectory = IFileManager::Get().MakeDirectory(*Root, true);
    GuestWarning.Reset();
    const bool bRecoveryProbe = MainMenu.bProbe && IsMenuCheck() && FApp::IsUnattended() && JourneyId;
    if (bAutomation && !bRecoveryProbe && !IsCockpitCheck())
    {
        // Scripted restarts require a durable save and a dedicated run directory.
        bSaveError = !bDirectory || !Guest->open(TCHAR_TO_UTF8(*Path), DorbitFlight::ProfileKind::Offline,
            bJourney || bCrewCheck ? DorbitFlight::PilotStart::Automation : DorbitFlight::PilotStart::Standard);
    }
    else
    {
        using GuestMode = DorbitFlight::GuestStore::Mode;
        GuestSave = MakeShared<DorbitFlight::GuestStore>();
        switch (GuestSave->start(*Guest, TCHAR_TO_UTF8(*Path)))
        {
        case GuestMode::Writer: break;
        case GuestMode::ReadOnly: GuestWarning = TEXT("Read-only guest. Progress is not saved."); break;
        case GuestMode::InvalidSave: GuestWarning = TEXT("Invalid guest. Temporary flight is not saved."); break;
        case GuestMode::Unavailable: GuestWarning = TEXT("Save unavailable. Progress is not saved."); break;
        }
    }
    // The packaged hunt and its return/route check use the original solo script.
    if (!bJourney && !bSaveError)
    {
        EscortMesh = NewObject<UStaticMeshComponent>(this);
        EscortMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        EscortMesh->SetStaticMesh(LoadHull(DorbitFlight::Waymark));
        EscortMesh->SetVisibility(false);
        EscortMesh->RegisterComponent();
    }
}

void AFlightPilot::EndPlay(const EEndPlayReason::Type Reason)
{
    Radio.Clear();
    if (Guest && Solo && !bSaveError && !Guest->settle(Solo->pilot(0), true))
    {
        UE_LOG(LogTemp, Error, TEXT("Cannot save remaining guest ammunition and boosts on exit"));
    }
    Joining.Reset();
#if !UE_BUILD_SHIPPING
    IssuedCheck.Reset();
#endif
#if WITH_EDITOR
    SessionCheck.Reset();
#endif
    Link.Reset();
    Guest.Reset();
    GuestSave.Reset();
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
    Radio.Clear();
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
        Solo->seed(IsCockpitCheck() ? 701u :
            FParse::Param(FCommandLine::Get(), TEXT("DorbitJourney")) ? 5489u : FPlatformTime::Cycles());
        Solo->setGallery(FParse::Param(FCommandLine::Get(), TEXT("DorbitSmoke")) ||
            FParse::Param(FCommandLine::Get(), TEXT("DorbitTour")));
        if (IsCockpitCheck() || (bCampaign && !bCrewCheck && !IsMenuCheck()))
            Solo->startPatrols({Shapes.GetData(), Shapes.Num()});
        Solo->bind(0, 1);
        if (Guest) Guest->equip(Solo->pilot(0), true);
        Combat.View = Solo->view(0);
        if (Guest) Guest->describe(Combat.View);
    }
    Waypoint = DestinationIndex = INDEX_NONE;
    bSuggestedWaypoint = false;
    Chart.Reset();
    DisplayedMap = 0;
    ArrivalSeconds = 0.f;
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
    if (VisibleHull != Drive.Ship.model)
    {
        VisibleHull = Drive.Ship.model;
        HullMesh->SetStaticMesh(LoadHull(VisibleHull));
    }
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
        Sector->SetDrive(*HullMesh, VisibleHull, 0.f, false);
    }
}

void AFlightPilot::SelectTarget(uint32 Id)
{
    FindSector();
    if (Sector.IsValid() && Combat.CanLock(Drive.Ship.map, Id))
    {
        if (Combat.Selected != Id)
        {
            if (Chart.Selection.Key.kind == DorbitFlight::Navigation::Kind::Hostile) ClearTracking();
            Combat.bAuto = false;
        }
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

bool AFlightPilot::ProjectContact(APlayerController& PC, uint32 Id, FVector2D& Screen, float& Radius,
    float* ApparentRadius) const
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
    const double ProjectedRadius = Size * FocalLength / Depth;
    if (ApparentRadius) *ApparentRadius = float(ProjectedRadius);
    Radius = FMath::Clamp(ProjectedRadius, 12.0, Height * 0.25);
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

TArray<int32, TInlineAllocator<16>> AFlightPilot::LocalStops() const
{
    namespace Field = DorbitFlight::Expedition;
    const auto Map = Drive.Ship.map;
    TArray<int32, TInlineAllocator<16>> Stops;
    const int32 FirstGate = int32(UE_ARRAY_COUNT(Waypoints));
    if (DorbitFlight::GalaxyGates::find(Map)) return {RiftWaypoint};
    if (!bCampaign && !Map)
    {
        if (Combat.View.gate.openMap()) Stops.Add(RiftWaypoint);
        for (int32 I = 0; I < FirstGate; ++I) Stops.Add(I);
        return Stops;
    }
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
    if (bCampaign && Field::index(Map) >= 0)
    {
        const auto& Log = Combat.View.expedition;
        Stops.Add(FieldWaypoint + Field::Hub);
        if (Log.stages[Map] >= 2) Stops.Add(FieldWaypoint + Field::Beacon);
        for (int32 I = 0; I < Field::Hub; ++I)
            if (Log.state.located(Field::index(Map), I)) Stops.Add(FieldWaypoint + I);
        if (Log.state.search(Field::index(Map))) Stops.Add(FieldWaypoint + Field::Search);
    }
    return Stops;
}

FVector AFlightPilot::WaypointPosition(int32 Id) const
{
    if (Id == FFlightChart::Dynamic) return Chart.Selection.Point;
    if (Id == RiftWaypoint)
    {
        const auto* Portal = DorbitFlight::GalaxyGates::portal(Drive.Ship.map, Combat.View.gate.openMap());
        if (!Portal) return Drive.Position();
        const auto& P = Portal->position;
        return FVector(P.x, P.y, P.z);
    }
    if (IsEmitter(Id))
    {
        const auto V = DorbitFlight::Assault::Emitters[Id - EmitterWaypoint].point;
        return FVector(V.x, V.y, V.z);
    }
    if (Id >= FieldWaypoint)
    {
        const auto V = DorbitFlight::Expedition::location(Drive.Ship.map, Id - FieldWaypoint);
        return FVector(V.x, V.y, V.z);
    }
    const int32 RouteIndex = Id - int32(UE_ARRAY_COUNT(Waypoints));
    if (RouteIndex < 0) return AFlightSector::MapPoint(Waypoints[Id].GodotMetres);
    const auto& Point = DorbitFlight::SectorRoutes::Gates[RouteIndex].position;
    return FVector(Point.x, Point.y, Point.z);
}

FString AFlightPilot::WaypointName(int32 Id) const
{
    if (Id == FFlightChart::Dynamic) return Chart.Selection.Label;
    using namespace DorbitFlight::SectorRoutes;
    if (Id == RiftWaypoint)
    {
        if (Drive.Ship.map) return TEXT("Exit to M1");
        const auto* Gate = DorbitFlight::GalaxyGates::find(Combat.View.gate.openMap());
        return Gate ? FString(UTF8_TO_TCHAR(Gate->name)) : FString();
    }
    if (IsEmitter(Id))
        return FString(TEXT("Emitter ")) + UTF8_TO_TCHAR(DorbitFlight::Assault::Emitters[Id - EmitterWaypoint].name);
    if (Id >= FieldWaypoint)
    {
        const auto* Name = DorbitFlight::Expedition::name(Drive.Ship.map, Id - FieldWaypoint);
        return UTF8_TO_TCHAR(Name);
    }
    const int32 RouteIndex = Id - int32(UE_ARRAY_COUNT(Waypoints));
    if (RouteIndex < 0) return Waypoints[Id].Name;
    const auto* Next = find(Gates[RouteIndex].destination);
    return FString::Printf(TEXT("Gate to %s"), UTF8_TO_TCHAR(Next->name));
}

// Quickslot ammunition activates the current lock. Selecting a launcher
// magazine never fires it. The simulation still authorizes each shot.
bool FSentinelCombat::SelectAmmo(FFlightDeck::EShortcut Quick, uint32 Map, uint32& Pulse, uint32& Kite)
{
    using D = FFlightDeck;
    const bool bLive = CanLock(Map, Selected);
    if (Quick >= D::Pulse1 && Quick <= D::Pulse4)
    {
        Pulse = Quick - D::Pulse1;
        bAuto = bLive;
    }
    else if (Quick >= D::Kite1 && Quick <= D::Kite4)
    {
        Kite = Quick - D::Kite1;
        return bLive;
    }
    return false;
}

void AFlightPilot::QueueRocket(uint32 Round)
{
    Weapon = Round + 1;
    Press = Combat.View.handledPress + 1;
    AimTarget = HasTarget() ? Combat.Selected : 0;
    AimLife = AimTarget ? Combat.View.contacts[AimTarget - 1].life : 0;
}

// Services already expose numbered orders on each panel. Translate only
// inside this context so a numbered order never activates a quickslot.
namespace
{
struct FServiceInput
{
    APlayerController& Player;
    const FFlightGamepad& Pad;
    bool bPanel, bRadio, bArmory;
    FKey PointerKey{};
    bool bPointerShift = false;
    using G = DorbitFlight::Gamepad;

    bool IsInputKeyDown(FKey Key) const
    {
        if (PointerKey.IsValid()) return bPointerShift && Key == EKeys::LeftShift;
        return Player.IsInputKeyDown(Key) || (bPanel && Key == EKeys::LeftShift && Pad.Down(G::L3));
    }

    bool WasInputKeyJustPressed(FKey Key) const
    {
        if (PointerKey.IsValid()) return PointerKey == Key;
        if (Player.WasInputKeyJustPressed(Key)) return true;
        if (!bPanel) return false;
        if (Key == EKeys::Enter) return Pad.Tap(G::View);
        if (Pad.Navigate(Key)) return true;
        if (Key == EKeys::Tab) return Pad.Tap(G::LB) || Pad.Tap(G::RB);
        if (Key == EKeys::Home) return Pad.Tap(G::X);
        if (Key == EKeys::End) return Pad.Tap(G::Y);
        if (Key == EKeys::Hyphen) return bRadio && Pad.ScrollX < 0;
        if (Key == EKeys::Equals) return bRadio && Pad.ScrollX > 0;
        if (Key == EKeys::T) return bArmory && Pad.ScrollX < 0;
        if (Key == EKeys::K) return bArmory && Pad.ScrollX > 0;
        if (Key == EKeys::O) return bArmory && Pad.ScrollY < 0;
        if (Key == EKeys::U) return bArmory && Pad.ScrollY > 0;
        static const FKey Numbers[] = {EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four,
            EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine};
        return Pad.Tap(G::A) && Key == Numbers[Pad.Digit];
    }
};
}

void AFlightPilot::StationInput(APlayerController& Player)
{
    using namespace DorbitFlight;
    using G = Gamepad;
    auto& Pad = Menu.Pad;
    if (!bStation || bHideHUD || Panel != EServicePanel::Engineering || Action || Weapon || Combat.View.rescue)
        DisplayedUpgrade = {};
    if (!bStation || Pad.Tap(G::LB) || Pad.Tap(G::RB)) Pad.Digit = 1;
    else Pad.Digit = (Pad.Digit + 10 + int32(Pad.Tap(G::RT)) - int32(Pad.Tap(G::LT))) % 10;
    FServiceInput PC{Player, Pad, bStation,
        Panel == EServicePanel::Journal || Panel == EServicePanel::RollCall, Panel == EServicePanel::Armory};
    bBarClick = false;
    const bool bWasStation = bStation;
    if (bTrial && !Link) return;
    if (Link && !Link->Ready()) return;
    if (!bStation || Pad.bActive || bHideHUD || Action || Weapon || Combat.View.rescue)
        ServicePointer = {};
    if (bStation && !Pad.bActive && !bHideHUD &&
        (Player.WasInputKeyJustPressed(EKeys::LeftMouseButton) || Player.WasInputKeyJustReleased(EKeys::LeftMouseButton)))
    {
        bBarClick = true;
        PC.PointerKey = ClickService(Player, PC.bPointerShift);
        if (!PC.PointerKey.IsValid()) return;
    }
    else if (!Player.IsInputKeyDown(EKeys::LeftMouseButton))
        ServicePointer.drag = ServiceControls::Kind::None;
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
    if (bStation && bCampaign && (Panel == EServicePanel::Journal || Panel == EServicePanel::RollCall))
    {
        const bool bJob = Panel == EServicePanel::RollCall;
        if (PC.WasInputKeyJustPressed(EKeys::Home))
            Radio.Replay(Combat.View, bJob ? JobBoard.selected : FMath::Min(JournalPage, Campaign::Count - 1), bJob);
        if (PC.WasInputKeyJustPressed(EKeys::Hyphen) || PC.WasInputKeyJustPressed(EKeys::Subtract)) Radio.Adjust(-10);
        if (PC.WasInputKeyJustPressed(EKeys::Equals) || PC.WasInputKeyJustPressed(EKeys::Add)) Radio.Adjust(10);
        if (!bJob)
        {
            const FKey Records[] = {EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine};
            for (int32 I = 0; I < 5; ++I)
                if (PC.WasInputKeyJustPressed(Records[I])) Radio.Record(Combat.View, Drive.Ship.map, I);
        }
    }
    if (FirstFlight.InConsole() && !bStation) return;
    if (!bStation || Panel != EServicePanel::Foundry || PC.WasInputKeyJustPressed(EKeys::Tab))
        bForecast = bCollectors = false;
    // Consume quickslot clicks even while the previous order is pending.
    using QuickAction = FFlightDeck;
    auto Quick = QuickAction::Empty;
    if (!bTrial && !bWasStation && !bStation && !FirstFlight.InConsole() && !Drive.Ship.docked)
    {
        const auto Slots = FlightSlots();
        Quick = Deck.Pressed(Player, Slots, !bHideHUD, bBarClick);
        for (int32 I = 0; !bBarClick && I < 10; ++I)
            if (Pad.Hit(G::Slot1 + I)) { Quick = Deck.Shortcut(I, Slots); break; }
    }
    if (Action || Weapon || Combat.View.rescue) return;
    const bool bFireKite = Combat.SelectAmmo(Quick, Drive.Ship.map, Pulse, Kite);
    // Services reserve the number row for orders, even after a binding swap.
    const auto ArmoryKey = [&](FKey Key) { return bStation ? Key : Deck.Key(Key); };
    if (PC.WasInputKeyJustPressed(ArmoryKey(EKeys::T))) Pulse = (Pulse + 1) % 4;
    if (PC.WasInputKeyJustPressed(ArmoryKey(EKeys::K))) Kite = (Kite + 1) % 4;
    if (Quick == QuickAction::Unload || PC.WasInputKeyJustPressed(ArmoryKey(EKeys::U)))
    {
        Weapon = 9;
        Press = Combat.View.handledPress + 1;
        AimTarget = AimLife = 0;
        return;
    }
    if (Quick == QuickAction::RookS || Quick == QuickAction::RookH || PC.WasInputKeyJustPressed(ArmoryKey(EKeys::O)))
    {
        Rook = Quick == QuickAction::RookS ? 4 : Quick == QuickAction::RookH ? 5 : Rook == 4 ? 5 : 4;
        Weapon = Rook + 3;
        Press = Combat.View.handledPress + 1;
        AimTarget = AimLife = 0;
        return;
    }
    if (!bStation || (Panel != EServicePanel::Lasers && Panel != EServicePanel::Generators))
        EquipmentQuantity = 1;
    const auto BuySelected = [&](bool bChanged, uint32 Price)
    {
        if (bChanged || PC.WasInputKeyJustPressed(EKeys::Tab))
        {
            EquipmentQuantity = 1;
            return false;
        }
        // Submit only the last displayed quantity, even during stick repeat.
        if (PC.WasInputKeyJustPressed(EKeys::One)) return true;
        const int32 Step = PC.IsInputKeyDown(EKeys::LeftShift) || PC.IsInputKeyDown(EKeys::RightShift) ? 10 : 1;
        const bool bLess = PC.WasInputKeyJustPressed(EKeys::Hyphen) || PC.WasInputKeyJustPressed(EKeys::Subtract);
        const bool bMore = PC.WasInputKeyJustPressed(EKeys::Equals) || PC.WasInputKeyJustPressed(EKeys::Add);
        const int32 Delta = (int32(bMore) - int32(bLess)) * Step + Pad.ScrollX - 10 * Pad.ScrollY;
        EquipmentQuantity = Equipment::select(EquipmentQuantity, Delta, Price, Combat.View.credits,
            PC.PointerKey == EKeys::Home || (!PC.PointerKey.IsValid() &&
            (Player.WasInputKeyJustPressed(EKeys::Home) || Pad.Tap(G::R3))), PC.WasInputKeyJustPressed(EKeys::End));
        return false;
    };
    if (bStation && PC.WasInputKeyJustPressed(EKeys::Tab))
    {
        Panel = Panel >= EServicePanel::Count ? EServicePanel::Services :
            EServicePanel((uint8(Panel) + uint8(EServicePanel::Count) + (Pad.Tap(G::LB) ? -1 : 1)) %
                uint8(EServicePanel::Count));
        if (Panel >= EServicePanel::Journal && !bCampaign)
            Panel = Pad.Tap(G::LB) ? EServicePanel::Shipyard : EServicePanel::Services;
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
    else if (Pad.Hit(G::RepairHull) || Quick == QuickAction::Repair || PC.WasInputKeyJustPressed(ArmoryKey(EKeys::R))) Action = Repair;
    else if (Quick == QuickAction::Quartermaster || Quick == QuickAction::Regulator)
    {
        const auto& Fit = Combat.View.utilities.hulls[Combat.View.yard.active];
        Action = ServiceControls::Automation(Fit,Quick == QuickAction::Quartermaster).order;
        if (!Action) return;
    }
    else if (Quick == QuickAction::Watchdog && Combat.View.kit.controller)
        Action = uint32(Combat.View.kit.enabled ? StationAction::DisableWatchdog : StationAction::EnableWatchdog);
    else if (!bStation && (Pad.Hit(G::Jump) || Pad.Hit(G::Relay) || PC.WasInputKeyJustPressed(Deck.Key(EKeys::J))))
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
            DisplayedUpgrade = {};
            return;
        }
        if (Engineering::navigate(Workshop,Item,PC.WasInputKeyJustPressed(EKeys::Left),
            PC.WasInputKeyJustPressed(EKeys::Right),PC.WasInputKeyJustPressed(EKeys::Three),
            Pad.Tap(G::LT) || Pad.Tap(G::RT)))
        {
            DisplayedUpgrade = {};
            return;
        }
        if (PC.WasInputKeyJustPressed(EKeys::One))
        {
            const auto Current = Engineering::quote(Inventory,Workshop,Combat.View.life);
            if (!DisplayedUpgrade.accepts(Current)) return;
            Action = uint32(StationAction::Engineer);
            WorkshopOrder = Current.order;
            DisplayedUpgrade = {};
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
        else if (PC.WasInputKeyJustPressed(EKeys::Three))
        {
            const auto& Run = Combat.View.gate;
            const bool bInside = GalaxyGates::find(Drive.Ship.map) != nullptr;
            if (!Run.canMark(Drive.Ship.map)) return;
            if (Drive.Ship.docked) Action = Launch;
            bStation = false;
            bSuggestedWaypoint = false;
            Drive.MarkedGate = Drive.Ship.map && !bInside ? Run.openMap() : 0;
            DestinationIndex = Drive.MarkedGate ? 0 : INDEX_NONE;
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
        ViewerYaw += 15. * (int32(PC.WasInputKeyJustPressed(EKeys::Six)) -
            int32(PC.WasInputKeyJustPressed(EKeys::Five)) + Pad.ScrollX);
        ViewerZoom += .15 * (int32(PC.WasInputKeyJustPressed(EKeys::Equals)) -
            int32(PC.WasInputKeyJustPressed(EKeys::Hyphen)) - Pad.ScrollY);
        if (PC.WasInputKeyJustPressed(EKeys::End))
        {
            ViewerYaw = 36.;
            ViewerPitch = -19.;
            ViewerZoom = 1.;
        }
        if (PC.WasInputKeyJustPressed(EKeys::Up) || PC.WasInputKeyJustPressed(EKeys::Down) ||
            PC.WasInputKeyJustPressed(EKeys::Left) || PC.WasInputKeyJustPressed(EKeys::Right) ||
            PC.WasInputKeyJustPressed(EKeys::Home)) return;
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
        const uint32 Previous = LaserIndex;
        if (PC.WasInputKeyJustPressed(EKeys::Up)) LaserIndex = (LaserIndex + 4) % 5;
        if (PC.WasInputKeyJustPressed(EKeys::Down)) LaserIndex = (LaserIndex + 1) % 5;
        const auto Slots = ShipCatalog[Combat.View.yard.active].lasers;
        if (PC.WasInputKeyJustPressed(EKeys::Left)) LaserSlot = (LaserSlot + Slots - 1) % Slots;
        if (PC.WasInputKeyJustPressed(EKeys::Right)) LaserSlot = (LaserSlot + 1) % Slots;
        if (BuySelected(Previous != LaserIndex, LaserCatalog[LaserIndex].price))
            Action = uint32(StationAction::BuyLaser) + LaserIndex;
        if (PC.WasInputKeyJustPressed(EKeys::Two))
            Action = uint32(slotAction(true, LaserSlot, false, LaserIndex));
        if (PC.WasInputKeyJustPressed(EKeys::Three))
            Action = uint32(slotAction(true, LaserSlot, true));
        if (Pad.Tap(G::X))
        {
            const auto Fit = shipLoadout(ownerProfile(Combat.View), Combat.View.yard.active);
            Action = uint32(slotAction(true, LaserSlot, Fit.lasers[LaserSlot] != 0, LaserIndex));
        }
    }
    else if (bStation && Panel == EServicePanel::Generators)
    {
        const uint32 Previous = GeneratorIndex;
        if (PC.WasInputKeyJustPressed(EKeys::Up)) GeneratorIndex = (GeneratorIndex + 13) % 14;
        if (PC.WasInputKeyJustPressed(EKeys::Down)) GeneratorIndex = (GeneratorIndex + 1) % 14;
        const auto Slots = ShipCatalog[Combat.View.yard.active].generators;
        if (PC.WasInputKeyJustPressed(EKeys::Left)) SlotIndex = (SlotIndex + Slots - 1) % Slots;
        if (PC.WasInputKeyJustPressed(EKeys::Right)) SlotIndex = (SlotIndex + 1) % Slots;
        if (BuySelected(Previous != GeneratorIndex, GeneratorCatalog[GeneratorIndex].price))
            Action = uint32(StationAction::BuyGenerator) + GeneratorIndex;
        if (PC.WasInputKeyJustPressed(EKeys::Two))
            Action = uint32(slotAction(false, SlotIndex, false, GeneratorIndex));
        if (PC.WasInputKeyJustPressed(EKeys::Three))
            Action = uint32(slotAction(false, SlotIndex, true));
        if (Pad.Tap(G::X))
        {
            const auto Fit = shipLoadout(ownerProfile(Combat.View), Combat.View.yard.active);
            Action = uint32(slotAction(false, SlotIndex, Fit.generators[SlotIndex] != Generators::Empty, GeneratorIndex));
        }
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
        }
        // Submit the exact setting shown in storage. A missing copy cannot
        // silently turn on spending by fitting another variant.
        if (!bUtilities || UtilityIndex >= 2)
        {
            ShipStock Stored;
            Stored.load(ownerProfile(Combat.View));
            const bool bNext = PC.WasInputKeyJustPressed(EKeys::Home);
            const uint32 Extra = bUtilities ? UtilityIndex + 3 : 2;
            const uint32 Selected = Stored.selectController(Extra, StoredController);
            if (bNext)
            {
                StoredController = Stored.selectController(Extra, Selected, true);
                return;
            }
            if (PC.WasInputKeyJustPressed(bUtilities ? EKeys::Two : EKeys::Six))
            {
                if (Selected < Utilities::NoCopy) Action = uint32(StationAction::FitController) + Selected;
                else Action = bUtilities ? uint32(StationAction::FitUtility) + UtilityIndex : uint32(StationAction::FitWatchdog);
            }
        }
        if (bUtilities)
        {
            const auto& Stock = Combat.View.utilities;
            const auto& Fit = Stock.hulls[Combat.View.yard.active];
            if (PC.WasInputKeyJustPressed(EKeys::One) && (bConfirm || !Stock.owned[UtilityIndex]))
                Action = uint32(StationAction::BuyUtility) + UtilityIndex;
            else if (UtilityIndex < 2 && PC.WasInputKeyJustPressed(EKeys::Two)) Action = uint32(StationAction::FitUtility) + UtilityIndex;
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
        if (Pad.Hit(G::Rocket) || bFireKite || Quick == QuickAction::Single || PC.WasInputKeyJustPressed(Deck.Key(EKeys::F))) QueueRocket(Kite);
        else if (Pad.Hit(G::Launcher) || Quick == QuickAction::Launcher || PC.WasInputKeyJustPressed(Deck.Key(EKeys::G))) QueueRocket(Rook);
    }
    if (!Action) return;
    Combat.bAuto = false;
    OrderedBatches = bStation && Panel == EServicePanel::Armory ? Batches : 1;
    if (collectorOrder(StationAction(Action))) OrderedBatches = RobotCount;
    if (equipmentPurchase(StationAction(Action)) && Action != uint32(StationAction::BuyTern))
        OrderedBatches = EquipmentQuantity;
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

bool AFlightPilot::FlightControlsHeld(APlayerController& PC) const
{
    return Menu.Pad.AnyHeld() || FFlightMenu::ControlsHeld(PC) ||
        Deck.Keys.ContainsByPredicate([&](const FKey& Key) { return PC.IsInputKeyDown(Key); });
}

void AFlightPilot::PollInput(APlayerController& PC, float Seconds)
{
    Menu.SampleFrames(FPlatformTime::Seconds());
    using G = DorbitFlight::Gamepad;
    auto& Pad = Menu.Pad;
    Drive.Stick = {};
    const bool bInFlight = !Menu.bOpen && !Deck.bOpen && !Deck.bReleasing && !MainMenu.Visible() &&
        !MainMenu.bReleasing && !FirstFlight.InConsole() && !bStation && !Trade.open && !Chart.bOpen && !Chart.bRelease;
    Pad.Sample(PC, Seconds, bInFlight);
    CoachFlight(PC, Seconds);
    Menu.bCanReturn = bCampaign && !MainMenu.Visible() && !FirstFlight.InConsole() && !bStation &&
        !Chart.bOpen && !Deck.bOpen && !Trade.open && !Drive.Ship.docked && !bSaveError && !Action && !Weapon &&
        (Link ? Link->Ready() : Solo.IsValid());
    const bool bShortcuts = Menu.bOpen && !Menu.bReleasing && !Pad.bSettings && !MainMenu.Visible() &&
        !FirstFlight.InConsole() && !bStation && !bTrial;
    const bool bStory = bShortcuts && bCampaign && Pad.Tap(G::L3);
    const bool bJob = bShortcuts && bCampaign && Pad.Tap(G::R3);
    Pad.bTrade = bShortcuts && Link && Pad.Tap(G::LT);
    const bool bDeck = bShortcuts && (Pad.Tap(G::RB) || Pad.Tap(G::RT));
    if (bDeck)
    {
        Deck.Page = Pad.Tap(G::RB) ? FFlightDeck::Shortcuts : FFlightDeck::Instruments;
        Deck.Row = 0;
        Deck.bOpen = true;
        Deck.Note.Empty();
    }
    if (bShortcuts && Pad.Tap(G::Y))
    {
        bHideHUD = false;
        bStation = true;
        Panel = EServicePanel::Services;
        Pad.Digit = 1;
    }
    if (bShortcuts && Pad.Tap(G::LB) && !Action && !Weapon && !Combat.View.rescue)
        PreflightOrder(Drive.Ship.docked ? DorbitFlight::Launch : DorbitFlight::Dock);
    if (bShortcuts && !Link && Pad.Tap(G::LT)) ToggleEscort();
    if (bDeck || bStory || bJob || Pad.bTrade || (bShortcuts && (Pad.Tap(G::Y) || Pad.Tap(G::LB))))
    {
        Menu.bOpen = false;
        Pad.Pressed = 0;
    }
    // A dock acknowledgement may arrive while editing. Allow the existing
    // editor to finish consuming input before returning it to services.
    Deck.Introduction = IntroductionStep();
    const bool bEditing = !bTrial && (!bStation || Deck.bOpen || Deck.bReleasing) &&
        !FirstFlight.InConsole() && !Trade.open && !Chart.bOpen && !Chart.bRelease &&
        !MainMenu.Visible() && !MainMenu.bReleasing && !Menu.bOpen && Deck.Poll(PC, Pad, Seconds);
    const bool bLaunching = !bEditing && MainMenu.bEnabled && PollLaunch(PC, Seconds);
    // Keep draining a withdrawal even when a pending invite is acknowledged
    // after the main menu opens. Only the menu may consume input then.
    const bool bTrading = !bEditing && Link && Link->Ready() && (!Menu.bOpen || bLaunching) && TradeInput(PC, bLaunching);
    const bool bPanelBack = (Chart.bOpen || bStation) && Pad.Tap(G::Start) && !Menu.bOpen;
    const bool bFlightMenu = !bEditing && !bLaunching && !bTrading && !bPanelBack &&
        Menu.Poll(PC, !Chart.bOpen && !bStation && !Drive.Navigator.enabled());
    if (bFlightMenu && Menu.bRequestReturn)
    {
        Menu.bRequestReturn = false;
        Menu.ReturnUntil = 0.;
        if (Menu.bCanReturn)
        {
            PreflightOrder(uint32(DorbitFlight::StationAction::ReturnToStation));
            if (MainMenu.bEnabled)
            {
                FirstFlight.Stage = FFirstFlight::EStage::Berthing;
                FirstFlight.Row = 0;
                MainMenu.bReleasing = true;
                Menu.bOpen = Menu.bReleasing = false;
            }
        }
    }
    if (bFlightMenu && !FirstFlight.InConsole() && !Menu.bOpen && FlightControlsHeld(PC))
        Menu.bOpen = Menu.bReleasing = true;
    const bool bMenu = bEditing || bLaunching || bTrading || bFlightMenu;
    if (bMenu) Chart.Close();
    // The berth can open services while docked. Process station orders there
    // without leaking cockpit keys or flight input through the console.
    const bool bBerthPanel = FirstFlight.InConsole() && bStation;
    if (bBerthPanel && !bMenu) StationInput(PC);
    if (bMenu)
    {
        ServicePointer = {};
        DisplayedUpgrade = {};
    }
    const bool bIdle = bMenu || bBerthPanel || PollChart(PC);
    const bool bDrag = !bIdle && !Pad.bActive && PC.IsInputKeyDown(bStation ? EKeys::RightMouseButton : Deck.Key(EKeys::RightMouseButton));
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
            PC.SetShowMouseCursor(!Pad.bActive);
            if (!Cursor.IsZero())
            {
                PC.SetMouseLocation(FMath::RoundToInt(Cursor.X), FMath::RoundToInt(Cursor.Y));
                Pad.ResetPointer();
            }
        }
    }
    else if (bDrag && PC.PlayerInput)
    {
        // Raw deltas avoid applying the project's mouse-axis sensitivity a second time.
        PendingLook += Menu.Look(PC.PlayerInput->GetRawKeyValue(EKeys::MouseX),
            PC.PlayerInput->GetRawKeyValue(EKeys::MouseY));
    }
    if (!bDrag && PC.bShowMouseCursor == Pad.bActive) PC.SetShowMouseCursor(!Pad.bActive);
    if (bIdle || bStation || bHideHUD || Drive.Ship.docked || Combat.View.rescue || Pad.bActive)
        Deck.ClosePicker();
    if (bIdle)
    {
        // The F5 editor owns the controls, but the live simulation keeps
        // following the pilot's existing route and firing at the same lock.
        if (!bEditing)
        {
            Drive.CancelRoute();
            Combat.bAuto = false;
        }
        Drive.EvadeRequest = 0;
        PendingLook = FVector2D::ZeroVector;
        if (bLaunching && !Link && (MainMenu.Visible() || !FirstFlight.InConsole())) return;
        DorbitFlight::Input Idle;
        Idle.yaw = Drive.Ship.yaw;
        Idle.pitch = Drive.Ship.pitch;
        const bool bFollowing = bEditing && Drive.Navigator.enabled();
        Fly(Idle, Seconds);
        if (MainMenu.Visible()) return;
        if (bFollowing && (!Link || Link->Ready())) SetActorRotation(FRotator(Drive.Ship.pitch, Drive.Ship.yaw, 0.));
        HullMesh->SetRelativeRotation(FRotator::ZeroRotator);
        HullMesh->SetWorldLocation(GetActorLocation() + Drive.Presentation());
        if (Sector.IsValid()) Sector->SetDrive(*HullMesh, VisibleHull,
            bFollowing ? Drive.GuidedPower : 0, bFollowing && Drive.Ship.boost != 0);
        return;
    }

    if (PC.WasInputKeyJustPressed(bStation ? EKeys::H : Deck.Key(EKeys::H))) bHideHUD = !bHideHUD;
    if (PC.WasInputKeyJustPressed(EKeys::BackSpace)) ToggleEscort();
    if (PC.WasInputKeyJustPressed(bStation ? EKeys::C : Deck.Key(EKeys::C)))
    {
        bInspect = !bInspect;
        OrbitYaw = 28.f;
    }
    if (bDrag || (bInFlight && !Pad.Look.IsNearlyZero())) bInspect = false;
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
    const bool bCycle = PC.IsInputKeyDown(EKeys::LeftAlt) || PC.IsInputKeyDown(EKeys::RightAlt);
    if (!bTrial && !bStation && bCycle && PC.WasInputKeyJustPressed(EKeys::M))
    {
        const auto& Sectors = DorbitFlight::SectorRoutes::Sectors;
        Drive.MarkedGate = 0;
        bSuggestedWaypoint = false;
        ++DestinationIndex;
        if (DestinationIndex < int32(Sectors.size()) && Sectors[DestinationIndex].id == Drive.Ship.map)
            ++DestinationIndex;
        if (DestinationIndex >= int32(Sectors.size())) DestinationIndex = INDEX_NONE;
        ChooseGate();
    }
    if ((!bStation || Panel == EServicePanel::Journal) && (bTrial || bCycle) &&
        PC.WasInputKeyJustPressed(bTrial ? EKeys::N : Deck.Key(EKeys::N)))
    {
        Drive.CancelRoute();
        DestinationIndex = INDEX_NONE;
        bSuggestedWaypoint = false;
        const auto Stops = LocalStops();
        const int32 Next = Stops.Find(Waypoint) + 1;
        Waypoint = Stops.IsValidIndex(Next) ? Stops[Next] : INDEX_NONE;
    }
    const auto PinLock = [&](uint32 Id)
    {
        if (!Combat.CanLock(Drive.Ship.map, Id)) return false;
        RefreshChart();
        const int32 At = Chart.Index({DorbitFlight::Navigation::Kind::Hostile, Drive.Ship.map,
            Id, Combat.View.contacts[Id - 1].life});
        if (At == INDEX_NONE) return false;
        SelectPin(Chart.Pins[At]);
        return true;
    };
    const bool bTab = PC.WasInputKeyJustPressed(Deck.Key(EKeys::Tab));
    const bool bCyclePad = Pad.Hit(G::Cycle);
    const bool bReticle = bCyclePad || Pad.Hit(G::Reticle);
    const bool bClick = !bBarClick && !bDrag && PC.WasInputKeyJustPressed(Deck.Key(EKeys::LeftMouseButton));
    if (!bStation && !Drive.Ship.docked && (!Link || Link->Ready()) && !Combat.View.rescue)
    {
        const uint32 Count = Combat.View.contactCount(Drive.Ship.map);
        if (PC.WasInputKeyJustPressed(Deck.Key(EKeys::Y)))
        {
            // Browse even off-screen bearings, without granting a firing lock.
            if (Chart.Selection.Key.kind == DorbitFlight::Navigation::Kind::Hostile) ClearTracking();
            Combat.Selected = 0;
            Combat.bAuto = false;
            for (uint32 I = 0; I < Count; ++I)
            {
                Combat.Focus = Combat.Focus % Count + 1;
                if (Combat.CanLock(Drive.Ship.map, Combat.Focus)) break;
            }
        }
        FVector2D Mouse;
        const bool bPointer = !bDrag && !bReticle && PC.GetMousePosition(Mouse.X, Mouse.Y);
        if (bReticle || (bTab && !bPointer))
        {
            int32 W, H;
            PC.GetViewportSize(W, H);
            Mouse = FVector2D(W * .5, H * .5);
            if (!bCyclePad || Pad.CycleAge > 3.) Pad.Visited.Reset();
            Pad.CycleAge = 0.;
        }
        if (bTab || bReticle || (bClick && bPointer))
        {
            uint32 Pick = 0;
            double Best = 0., FallbackDistance = 0.;
            uint32 Fallback = 0;
            for (uint32 I = 0; I < Count; ++I)
            {
                const uint32 Id = ((Combat.Selected ? Combat.Selected : Combat.Focus - 1) + I) % Count + 1;
                FVector2D Screen;
                float Radius;
                if (!Combat.CanLock(Drive.Ship.map, Id) || !ProjectContact(PC, Id, Screen, Radius)) continue;
                const double Distance = FVector2D::Distance(Mouse, Screen);
                if (bCyclePad)
                {
                    if (Id != Combat.Selected && (!Fallback || Distance < FallbackDistance))
                    {
                        Fallback = Id;
                        FallbackDistance = Distance;
                    }
                    if (Id == Combat.Selected || Pad.Visited.Contains(Id)) continue;
                }
                if ((bTab || bCyclePad || Distance <= Radius) && (!Pick || Distance < Best))
                {
                    Best = Distance;
                    Pick = Id;
                }
            }
            if (!Pick && bCyclePad) { Pick = Fallback; Pad.Visited.Reset(); }
            if (bCyclePad && Pick) Pad.Visited.Add(Pick);
            if (Pick)
            {
                // A new manual lock replaces the route once. A repeated lock
                // leaves auto-fire and any subsequently plotted course alone.
                if (bTrial || Pick == Combat.Selected) SelectTarget(Pick);
                else PinLock(Pick);
            }
            else if ((bClick || bReticle) && !bTab && !bCyclePad)
            {
                if (Chart.Selection.Key.kind == DorbitFlight::Navigation::Kind::Hostile) ClearTracking();
                Combat.Selected = 0;
                Combat.bAuto = false;
            }
        }
    }
    if (!bStation && !Drive.Ship.docked && (Pad.Hit(G::Fire) || PC.WasInputKeyJustPressed(Deck.Key(EKeys::SpaceBar)))) ToggleFire();

    FRotator Facing = GetActorRotation();
    if (bInFlight && !Drive.Ship.docked && !Combat.View.rescue)
        PendingLook += Pad.Look * FMath::RadiansToDegrees(double(Seconds));
    const double Limit = FMath::RadiansToDegrees(1.48);
    PendingLook.Y = FMath::Clamp(Facing.Pitch + PendingLook.Y, -Limit, Limit) - Facing.Pitch;
    const FVector2D Turn = PendingLook * (1.0 - FMath::Exp(-Seconds / 0.065));
    PendingLook -= Turn;
    Facing.Yaw += Turn.X;
    Facing.Pitch += Turn.Y;
    Facing.Roll = 0.0;
    SetActorRotation(Facing);

    FVector Axes(
        PC.IsInputKeyDown(Deck.Key(EKeys::W)) - PC.IsInputKeyDown(Deck.Key(EKeys::S)),
        PC.IsInputKeyDown(Deck.Key(EKeys::D)) - PC.IsInputKeyDown(Deck.Key(EKeys::A)),
        PC.IsInputKeyDown(Deck.Key(EKeys::E)) - PC.IsInputKeyDown(Deck.Key(EKeys::Q)));
    if (bInFlight && Pad.bActive && !Drive.Ship.docked && !Combat.View.rescue)
    {
        Axes += FVector(Pad.Move.Y, Pad.Move.X, int32(Pad.HeldAction(G::Rise)) - int32(Pad.HeldAction(G::Descend)));
        Drive.Stick = {Axes.X, Axes.Y, Axes.Z};
    }
    const FVector Input = Axes.GetClampedToMaxSize(1.0);
    DorbitFlight::Input Command;
    Command.forward = int8(Axes.X);
    Command.right = int8(Axes.Y);
    Command.up = int8(Axes.Z);
    const bool bShift = PC.IsInputKeyDown(EKeys::LeftShift) || PC.IsInputKeyDown(EKeys::RightShift);
    const bool bFollow = bShift && PC.WasInputKeyJustPressed(Deck.Key(EKeys::P)) && !bStation && !bTrial;
    Chart.bChord = bFollow || (bShift && Chart.bChord);
    const FKey BoostKey = Deck.Key(EKeys::LeftShift);
    const bool bBoostHeld = BoostKey == EKeys::LeftShift ? bShift : PC.IsInputKeyDown(BoostKey);
    Command.boost = (bBoostHeld && !Chart.bChord) || Pad.HeldAction(G::Boost);
    const bool bCanCruise = DorbitFlight::allowsCruise(Drive.Ship.map);
    if (!bCanCruise || Combat.bAuto || Drive.Ship.rescue || Drive.Ship.docked || (Pad.CruiseAge > 1. && Axes.Size() < .1))
        Pad.bCruise = false;
    Command.cruise = bCanCruise && (Pad.bCruise || PC.IsInputKeyDown(Deck.Key(EKeys::V))) && !Combat.bAuto;
    Command.yaw = float(FRotator::NormalizeAxis(Facing.Yaw));
    Command.pitch = float(Facing.Pitch);
    Drive.BufferEvade(Pad.Hit(G::Evade) || PC.WasInputKeyJustPressed(Deck.Key(EKeys::X)), !Link || Link->Ready());
    if (bStation || Drive.Ship.docked)
    {
        Drive.Stick = {};
        Command.forward = Command.right = Command.up = 0;
        Command.boost = Command.cruise = 0;
        Drive.EvadeRequest = 0;
    }
    const bool bManual = !Axes.IsNearlyZero() || !Pad.Look.IsNearlyZero() || Pad.Hit(G::Evade) || bDrag || Command.boost || PC.IsInputKeyDown(Deck.Key(EKeys::V)) ||
        PC.IsInputKeyDown(Deck.Key(EKeys::X)) || PC.WasInputKeyJustPressed(EKeys::Escape);
    const bool bAvailable = !bManual && !bStation && !Drive.Ship.docked && !Combat.View.rescue &&
        !Action && !bSaveError && (!Link || Link->Ready());
    const auto FollowWaypoint = [&]()
    {
        const auto Stop = WaypointPosition();
        Drive.Destination = Waypoint;
        Drive.Target = {Stop.X, Stop.Y, Stop.Z};
        Drive.EvadeRequest = 0;
        const bool bPin = Waypoint == FFlightChart::Dynamic;
        // The rotating emitter extends 23 m below its origin. Stop outside
        // the entire assembly, with room for a hull inside the 70 m repair zone.
        Drive.Navigator.start(Drive.Ship, Waypoint, Waypoint == 0 || (bPin && Chart.Selection.bStation),
            bPin ? Chart.Selection.Range : IsEmitter(Waypoint) ? 4500. : 2000.,
            bPin && Chart.Selection.bMoving);
        PendingLook = FVector2D::ZeroVector;
        bInspect = false;
    };
    if (!bAvailable) Drive.CancelRoute();
    else if (bCampaign && (bJob || PC.WasInputKeyJustPressed(EKeys::PageDown)))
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
    else if (bCampaign && (bStory || PC.WasInputKeyJustPressed(EKeys::Z)))
    {
        const auto* Mission = Combat.View.campaign.state.current();
        const int32 Target = Mission ? DorbitFlight::Campaign::destination(*Mission) : INDEX_NONE;
        const auto Goal = DorbitFlight::Campaign::marker(Combat.View, Drive.Ship);
        if (Drive.Navigator.enabled()) Drive.CancelRoute();
        else if (Target >= 0 && Target != int32(Drive.Ship.map))
        {
            Drive.MarkedGate = 0;
            bSuggestedWaypoint = true;
            DestinationIndex = DorbitFlight::Expedition::index(Target);
            ChooseGate();
            if (Waypoint != INDEX_NONE) FollowWaypoint();
        }
        else if (Goal.plot)
        {
            Waypoint = DestinationIndex = INDEX_NONE;
            Drive.Destination = StoryDestination;
            Drive.Target = Goal.position;
            Drive.EvadeRequest = 0;
            Drive.Navigator.start(Drive.Ship, StoryDestination,
                Combat.View.campaign.state.current()->type == DorbitFlight::Campaign::Type::Deliver,
                Goal.approachRange(), Goal.moving);
            PendingLook = FVector2D::ZeroVector;
            bInspect = false;
        }
    }
    else if (Pad.Hit(G::Autopilot) || PC.WasInputKeyJustPressed(Deck.Key(EKeys::P)))
    {
        const bool bAcquired = !bFollow || PinLock(Combat.Selected);
        if (Drive.Navigator.enabled() || !bAcquired) Drive.CancelRoute();
        else
        {
            if (Waypoint == INDEX_NONE) SuggestWaypoint();
            if (Waypoint == INDEX_NONE || (Waypoint == FFlightChart::Dynamic && Chart.Selection.bManual))
                Drive.CancelRoute();
            else
            {
                FollowWaypoint();
            }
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
    if (Sector.IsValid() && !DepartureShot.Active())
    {
        Sector->SetDrive(*HullMesh, VisibleHull, bGuided ? Drive.GuidedPower : Input.Size(), Drive.Ship.boost != 0);
    }
}

void AFlightPilot::Fly(DorbitFlight::Input Command, float Seconds)
{
    const DorbitFlight::Field Field{Shapes.GetData(), Shapes.Num()};
    if (bSaveError) return;
    Command.action = Action;
    Command.request = Request;
    Command.transaction = Transaction;
    Command.fire = Combat.bAuto && HasTarget();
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
    Command.target = HasTarget() ? Combat.Selected : 0;
    Command.encounter = Command.target ? Combat.View.contacts[Command.target - 1].life : 0;
    Command.rocketTarget = Weapon && Combat.CanLock(Drive.Ship.map, AimTarget) &&
        Combat.View.contacts[AimTarget - 1].life == AimLife ? AimTarget : 0;
    Command.rocketLife = Command.rocketTarget ? AimLife : 0;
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
            Drive.CancelRoute();
            ClearTracking();
            Chart.Reset();
            Combat = {};
            Trade = {};
            TradeNoticeUntil = 0.;
            bRadioReady = false;
            Radio.Clear();
            Action = Request = Transaction = Weapon = Press = 0;
            WeaponUntil = 0.;
            PayoutUntil = 0.;
            SurveyUntil = 0.;
            DeliveryUntil = 0.;
            bStation = false;
            if (MainMenu.bEnabled) LeaveServer(TEXT("Connection lost. Check the server and reconnect."));
        }
        else if (!FFlightLink::IsWingman())
        {
            // Interactive -FlightServer clients bypass address entry. Start
            // their console only after the first validated docked snapshot.
            if (!MainMenu.bEnabled && !Combat.bAnchored && bCampaign && Drive.Ship.docked && !FApp::IsUnattended())
            {
                FString Endpoint;
                if (FParse::Value(FCommandLine::Get(), TEXT("FlightServer="), Endpoint) &&
                    Endpoint.Split(TEXT(":"), &MainMenu.Host, &MainMenu.Port))
                {
                    MainMenu.bEnabled = true;
                    MainMenu.Open(FFlightLaunch::EPage::Closed);
                    FirstFlight.Begin(true);
                }
            }
            PresentCombat(Link->Encounter());
        }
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
    else if (bTrial)
    {
        // The gallery has no guest profile to describe its hull or Roll Call sites.
        View.yard.active = Drive.Ship.model;
        // shipStats ignores unowned hulls, including their fitted shield.
        View.yard.owned |= 1u << View.yard.active;
        View.jobs.state = Solo->pilot(0).jobs;
    }
    PresentCombat(View);
}

void AFlightPilot::UpdateJournal(const DorbitFlight::EncounterView& View)
{
    using namespace DorbitFlight;
    const auto Before = Combat.View.campaign.state;
    const auto After = View.campaign.state;
    const auto& SurveyLog = View.expedition.state;
    const auto& Previous = Combat.View.expedition.state;
    const auto Map = Drive.Ship.map;
    const int32 Local = Expedition::index(Map);
    if (Local >= 0 && bRadioReady && SurveyLog != Previous)
    {
        const FString JournalKey = Menu.Pad.bActive ? Menu.Pad.Label(Gamepad::Discoveries) : Deck.Caption(EKeys::N);
        SurveyReceipt = FString::Printf(TEXT("New signal located    /    %s for discoveries"), *JournalKey);
        if (SurveyLog.recovered(Local) && !Previous.recovered(Local))
        {
            SurveyReceipt = FString::Printf(TEXT("%s    /    Memory recovered    /    %s for log"),
                UTF8_TO_TCHAR(Expedition::Memories[Local].title), *JournalKey);
            if (Waypoint == FieldWaypoint + Expedition::Search)
            {
                Drive.CancelRoute();
                Waypoint = INDEX_NONE;
            }
        }
        else if (SurveyLog.repairs[Local] != Previous.repairs[Local]) SurveyReceipt = TEXT("Relay recalibrated    /    Service restored");
        else if (SurveyLog.legs[Local] != Previous.legs[Local])
        {
            const auto Next = SurveyLog.route(Map, View.expedition.stages[Map]);
            SurveyReceipt = SurveyLog.legs[Local] % Expedition::Legs && Next >= 0 ?
                FString::Printf(TEXT("Next stop    /    %s"), UTF8_TO_TCHAR(Expedition::name(Map, Next))) :
                FString(TEXT("Field circuit complete"));
        }
        else if (SurveyLog.archive != Previous.archive)
            for (int32 Slot = 0; Slot < Expedition::Hub; ++Slot)
                if ((SurveyLog.archive ^ Previous.archive) & Expedition::State::bit(Local, Slot))
                    SurveyReceipt = FString::Printf(TEXT("Archived    /    %s    /    %s for log"),
                        UTF8_TO_TCHAR(Expedition::name(Map, Slot)), *JournalKey);
        SurveyUntil = FPlatformTime::Seconds() + 4.;
    }
    const auto& Jobs = View.jobs.state;
    // Tracking a new job replaces the old destination. Story progress only
    // invalidates automatic guidance, preserving a manually plotted detour.
    if (bRadioReady && (Jobs.tracked != Combat.View.jobs.state.tracked ||
        (bSuggestedWaypoint && Jobs.tracked < 0 && Before.step != After.step)))
    {
        Drive.CancelRoute();
        Drive.MarkedGate = 0;
        Waypoint = DestinationIndex = INDEX_NONE;
        Chart.Selection = {};
        bSuggestedWaypoint = false;
    }
    if (Drive.Destination == JobDestination && Drive.Navigator.enabled() &&
        (Jobs != Combat.View.jobs.state || !RollCall::instruments(View.jobs, Drive.Ship).plot)) Drive.CancelRoute();
    if (Drive.Destination == StoryDestination && Drive.Navigator.enabled())
    {
        const auto Goal = Campaign::marker(View, Drive.Ship);
        if (After != Before || !Goal.plot) Drive.CancelRoute();
        else Drive.Target = Goal.position;
    }
    const bool bSkipped = (Action == uint32(StationAction::SkipFoothold) || Action == uint32(StationAction::SkipGroundwork)) &&
        View.handled == Request && View.result == uint32(StationResult::Ok);
    Radio.Observe(Combat.View, View, !bRadioReady, bSkipped);
    if (bRadioReady && Before.step == After.step) return;
    JournalPage = After.step;
    ConfirmChapter = INDEX_NONE;
    const auto Message = Campaign::radio(Before, After, !bRadioReady, bSkipped);
    Radio.Caption(UTF8_TO_TCHAR(Message.c_str()), After.step, !bRadioReady || bSkipped);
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
    // A portal selected from another sector uses the M1 route until the final hop.
    if (DestinationIndex != 0) Drive.MarkedGate = 0;
    if (Drive.MarkedGate && (Drive.MarkedGate != View.gate.openMap() || !View.gate.lives))
    {
        Drive.CancelRoute();
        Drive.MarkedGate = 0;
        Waypoint = DestinationIndex = INDEX_NONE;
    }
    const bool bTransit = View.life != Combat.View.life && Drive.Ship.jumpCooldown;
    if (DisplayedMap != Drive.Ship.map || bTransit)
    {
        // An ordinary crossing arrives at the reciprocal gate. Do not
        // announce a respawn, first snapshot, local warp or forced ejection.
        const auto* ReturnGate = DorbitFlight::SectorRoutes::link(Drive.Ship.map, DisplayedMap);
        if (!ReturnGate) ReturnGate = DorbitFlight::GalaxyGates::portal(Drive.Ship.map, DisplayedMap);
        const bool bCrossing = bTransit && Combat.bAnchored && !Combat.View.rescue &&
            !View.rescue && ReturnGate && ReturnGate->destination == DisplayedMap &&
            (Drive.Ship.position() - ReturnGate->position).squared() <=
                DorbitFlight::GateRadius * DorbitFlight::GateRadius;
        ArrivalSeconds = bCrossing ? 3.5f : 0.f;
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
        if (!Drive.Ship.map && Drive.MarkedGate)
        {
            Waypoint = RiftWaypoint;
            Drive.MarkedGate = 0;
        }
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
    if (bConfirmed && DorbitFlight::equipmentPurchase(DorbitFlight::StationAction(Action))) EquipmentQuantity = 1;
    if (bConfirmed && View.handled != Old.handled && (View.credits < Old.credits ||
        View.points < Old.points || DorbitFlight::engineeringOrder(Order)))
        Menu.Play(this, FFlightMenu::ECue::Confirm);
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
        FString Collected;
        for (uint32 I = 0; I < 3; ++I)
        {
            const auto& Stock = View.gate.progress.gates[I];
            const auto& Before = Old.gate.progress.gates[I];
            if (Stock.parts <= Before.parts) continue;
            Menu.Play(this, FFlightMenu::ECue::Part);
            if (!Collected.IsEmpty()) Collected += TEXT("    /    ");
            Collected += FString::Printf(TEXT("%s +%u parts (%u/%u)"),
                UTF8_TO_TCHAR(G::DropView::names(1u << I)), Stock.parts - Before.parts, Stock.parts, G::Catalog[I].cost);
            if (Stock.signal == G::SignalState::Done && Before.signal == G::SignalState::Active)
                Collected += TEXT("    Operation complete");
        }
        if (!Collected.IsEmpty())
        {
            HuntReceipt = MoveTemp(Collected);
            PayoutUntil = FPlatformTime::Seconds() + 5.;
        }
        if (View.gate.entered && View.gate.phase == G::Phase::Victory && Old.gate.phase != G::Phase::Victory)
        {
            HuntReceipt = FString::Printf(TEXT("Gate victory    /    Net gains    +%u CR    +%u RP    +%u Pulse IV"),
                View.credits - FMath::Min(Old.credits, View.credits), View.points - FMath::Min(Old.points, View.points),
                View.pulse[2] - FMath::Min(Old.pulse[2], View.pulse[2]));
            if (View.bay.owned.back() > Old.bay.owned.back()) HuntReceipt += TEXT("    +Tern V");
            constexpr auto Ward = DorbitFlight::Generators::WardIV;
            if (View.generators.owned[Ward] > Old.generators.owned[Ward]) HuntReceipt += TEXT("    +Ward IV");
            PayoutUntil = FPlatformTime::Seconds() + 8.;
        }
    }
    if (Old.gate.map && View.drops.closed)
    {
        HuntReceipt = View.drops.closed == G::DropView::Exhausted ?
            TEXT("Gate lost    /    No lives left among the entrants") :
            TEXT("Gate closed    /    Arena empty for two minutes");
        PayoutUntil = FPlatformTime::Seconds() + 8.;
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
    if (!Action && FirstFlight.Observe(Drive.Ship.docked != 0))
    {
        bStation = bRadioReady = false;
        MainMenu.bReleasing = true;
    }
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
        bStation = Drive.Ship.docked != 0 && !FirstFlight.InConsole();
        Panel = EServicePanel::Services;
        Drive.EvadeRequest = 0;
    }
    // Outpost reinforcements leave the roster at the end of an assault.
    const uint32 NewCount = View.contactCount(Drive.Ship.map);
    if (Combat.Focus > NewCount) Combat.Focus = 1;
    // A living patrol resets its encounter generation when retreat starts.
    // Retain its identity, but never send fire across the reset. HasTarget()
    // remains false during the protected return to the patrol route.
    const bool bWithdrawn = Combat.Selected && Combat.Selected <= NewCount && !View.rescue &&
        View.life == Old.life && View.contacts[Combat.Selected - 1].returning;
    if (bWithdrawn) Combat.bAuto = false;
    else if (Combat.Selected && (!HasTarget() || View.life != Old.life ||
        View.contacts[Combat.Selected - 1].life != Old.contacts[Combat.Selected - 1].life))
    {
        Combat.Selected = 0;
        Combat.bAuto = false;
    }
    // Point at a new arrival without taking a lock or changing an existing one.
    if (!HasTarget() && View.campaign.intercept && View.campaign.intercept != Old.campaign.intercept)
        for (uint32 I = DorbitFlight::ContactCount; I < DorbitFlight::WorldContacts; ++I)
            if (Combat.CanLock(Drive.Ship.map, I + 1) && View.contacts[I].target == Drive.Ship.id)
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
    const auto& CurrentFocus = View.contacts[Combat.Focus - 1];
    if (CurrentFocus.returning || (CurrentFocus.respawn &&
        (bArena || (bRetired && FPlatformTime::Seconds() >= Combat.InterceptReceiptUntil))))
        for (const auto& Unit : View.contacts)
            if (Combat.CanLock(Drive.Ship.map, Unit.id)) { Combat.Focus = Unit.id; break; }
    if (VisibleHull != View.yard.active)
    {
        VisibleHull = View.yard.active;
        HullMesh->SetStaticMesh(LoadHull(VisibleHull));
    }
    if (View.life != Old.life || View.rescue || Drive.Ship.docked)
    {
        Chart.Close();
        ClearTracking();
    }
    if (Chart.bOpen || ShowRadar() || Waypoint == FFlightChart::Dynamic) RefreshChart();
    HullMesh->SetVisibility(!View.rescue && (!Drive.Ship.docked || FirstFlight.InConsole()));
    if (!Sector.IsValid()) return;
    // Fly can run without PollInput, including issued sessions at the berth.
    // The exhaust belongs to the sector, so hiding the hull alone leaves a glow.
    if (!HullMesh->IsVisible()) Sector->SetDrive(*HullMesh, VisibleHull, 0.f, false);

    const bool bNew = !Combat.bAnchored;
    Combat.bAnchored = true;
    Sector->ShowAssault(View, bNew || Old.assault.wave != View.assault.wave ||
        Old.assault.stage != View.assault.stage || Old.contacts[DorbitFlight::WorldContacts].id != View.contacts[DorbitFlight::WorldContacts].id);
    // The existing effect pool displays one strike. Give the local shot
    // priority and keep its beam on the actual victim across lock changes.
    bool bPulse = false;
    uint32 FiredAmmo = 0;
    if (!bNew && View.life == Old.life && !Drive.Ship.docked && !View.rescue)
    {
        for (int32 Slot = 0; Slot < DorbitFlight::Capacity; ++Slot)
        {
            const auto& Source = View.signals.weapons[Slot];
            if (!Source.shooter) continue;
            const bool bOwn = Source.shooter == Drive.Ship.id;
            for (uint32 Channel = 0; Channel < Source.events.size(); ++Channel)
            {
                if (!DorbitFlight::newWeapon(View.signals, Old.signals, Slot, Channel, bOwn)) continue;
                if (bOwn && !Channel && View.shots == Old.shots) continue;
                const auto& Event = Source.events[Channel];
                if (bOwn && !Channel)
                {
                    bPulse = true;
                    FiredAmmo = Event.ammo;
                }
                const auto& P = Event.muzzle;
                const FVector Delta = FVector(P.x, P.y, P.z) - GetActorLocation();
                const float Pan = bOwn ? 0.f : float(FVector::DotProduct(Delta.GetSafeNormal(), HullMesh->GetRightVector()));
                const float Gain = bOwn ? 1.f : float(.42 / (1. + Delta.SizeSquared() / FMath::Square(25000.)));
                Menu.Play(this, Channel ? FFlightMenu::ECue::Rocket : FFlightMenu::ECue::Pulse, Pan, Gain, Event.ammo);
            }
        }
    }
    if (bNew || View.life != Old.life || Drive.Ship.docked || View.rescue)
        Combat.DamageUntil = Combat.CargoUntil = Combat.RocketReportUntil = 0.;
    else if (View.hits > Old.hits || View.missed > Old.missed)
    {
        // The authority reports totals, including rounds lost after a kill.
        // Group closely spaced arrivals without assigning misses to a lock.
        const double Now = GetWorld()->GetTimeSeconds();
        if (Now >= Combat.RocketReportUntil) Combat.RocketHits = Combat.RocketLosses = 0;
        if (View.hits > Old.hits) Combat.RocketHits += View.hits - Old.hits;
        if (View.missed > Old.missed) Combat.RocketLosses += View.missed - Old.missed;
        Combat.RocketReportUntil = Now + 1.4;
    }
    if (!bNew && View.life == Old.life)
    {
        // A generator swap or expiring boost can clamp a full shield to
        // the new capacity. Neither event is a hit.
        const bool bShieldHit = View.pilotShield < Old.pilotShield && View.pilotShield <
            float(View.boosts.stats(DorbitFlight::shipStats(DorbitFlight::ownerProfile(View)).generators).shield);
        if (!Drive.Ship.docked && (View.pilotHull < Old.pilotHull || bShieldHit))
        {
            Combat.bHullHit = View.pilotHull < Old.pilotHull;
            Combat.DamageUntil = FPlatformTime::Seconds() + 1.2;
            Menu.Play(this, Combat.bHullHit ? FFlightMenu::ECue::Damage : FFlightMenu::ECue::Shield);
        }
        if (View.expedition.state.archive != Old.expedition.state.archive ||
            View.expedition.state.memories != Old.expedition.state.memories)
            Menu.Play(this, FFlightMenu::ECue::Scan);
        if (!Drive.Ship.docked && !View.rescue && View.cargo > Old.cargo && View.yard.active == Old.yard.active)
        {
            Combat.CargoGain = View.cargo - Old.cargo;
            Menu.Play(this, FFlightMenu::ECue::Cargo);
            Combat.CargoUntil = FPlatformTime::Seconds() + 2.;
        }
        if (!Drive.Ship.docked && !View.rescue && !MainMenu.Visible())
        {
            Menu.EngineNoise(this, Drive.Ship.boost || Drive.Ship.cruising, View.yard.active,
                Drive.Ship.map, Drive.Ship.locked || View.warning || View.incoming);
            Menu.JobSounds(this, Drive.Ship, Old.jobs, View.jobs);
        }
    }
    uint32 ImpactId = bPulse ? View.shotTarget : (View.hits > Old.hits ? View.hitTarget : 0);
    const bool bWingShot = !ImpactId && Escort && EscortMesh->IsVisible() && Escort->shots != EscortShots;
    if (Escort) EscortShots = Escort->shots;
    if (bWingShot) ImpactId = Escort->shotTarget;
    bool bCall = false;
    for (const auto& Unit : View.contacts)
    {
        if (!Unit.id) continue;
        const auto& Previous = Old.contacts[Unit.id - 1];
        const FVector Target(Unit.position.x, Unit.position.y, Unit.position.z);
        const FVector End = bNew || Unit.respawn || Unit.life != Previous.life ? Target :
            FMath::VInterpTo(Sector->TargetPosition(Unit.id), Target, GetWorld()->GetDeltaSeconds(), 20.f);
        Sector->MoveTarget(Unit, End, FVector(Unit.facing.x, Unit.facing.y, Unit.facing.z));
        // Relative pan remains useful when the attacker is behind the camera.
        if (!Drive.Ship.docked && !View.rescue && (bNew ? Unit.warning != 0 :
            DorbitFlight::newWarning(View, Old, Unit.id - 1)))
        {
            const FVector Offset = End - GetActorLocation();
            const float Pan = float(FVector::DotProduct(Offset.GetSafeNormal(), HullMesh->GetRightVector()));
            Menu.Play(this, Unit.phase == DorbitFlight::LancePhase::Locked ?
                FFlightMenu::ECue::Locked : FFlightMenu::ECue::WindUp, Pan);
        }
        if (!bNew && !bCall && !Drive.Ship.docked && !View.rescue && Unit.life == Previous.life &&
            Unit.available() && Unit.shots > Previous.shots)
        {
            const FVector Offset = End - GetActorLocation();
            const float Pan = float(FVector::DotProduct(Offset.GetSafeNormal(), HullMesh->GetRightVector()));
            Menu.Play(this, FFlightMenu::ECue::Contact, Pan, float(1. / (1. + Offset.SizeSquared() / FMath::Square(30000.))));
            bCall = true;
        }
        if (Unit.returning && ImpactId == Unit.id) ImpactId = 0;
        if (!ImpactId && !Unit.returning && Previous.available() && Unit.respawn && Unit.life == Previous.life) ImpactId = Unit.id;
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
        Sector->FireLaser(ImpactId, Muzzle, Sector->TargetPosition(ImpactId), Impact, bTrackPulse, FiredAmmo);
        {
            const FVector Delta = Sector->TargetPosition(ImpactId) - GetActorLocation();
            const float Pan = float(FVector::DotProduct(Delta.GetSafeNormal(), HullMesh->GetRightVector()));
            const float Attenuation = float(1. / (1. + Delta.SizeSquared() / FMath::Square(40000.)));
            Menu.Play(this, Impact == EFlightImpact::Destruction ? FFlightMenu::ECue::Blast :
                Impact == EFlightImpact::ShieldBreak ? FFlightMenu::ECue::Break :
                Impact == EFlightImpact::Hull ? FFlightMenu::ECue::Hull : FFlightMenu::ECue::Shield,
                Pan, Attenuation);
        }
    }
    if (bTrackPulse) Sector->TrackLaser(Muzzle, bEscortPulse ? EscortMesh->GetRightVector() : HullMesh->GetRightVector());
}

void AFlightPilot::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (ArrivalSeconds > 0.f)
    {
        const auto& Active = Combat.View;
        const bool bClear = !Drive.Ship.locked && !Drive.Ship.docked && !Active.rescue &&
            !Active.warning && !Active.incoming && !Combat.bAuto && !MainMenu.Visible() &&
            !Menu.bOpen && !Deck.bOpen && !bStation && !Chart.bOpen && !Trade.open;
        ArrivalSeconds = bClear ? FMath::Max(0.f, ArrivalSeconds - DeltaSeconds) : 0.f;
    }
#if !UE_BUILD_SHIPPING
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
#if !UE_BUILD_SHIPPING
        if (CockpitCheck)
        {
            CockpitCheck->Tick(*this, *PC);
            return;
        }
#endif
        const bool bWasDocked = Drive.Ship.docked != 0;
        // Restore the ordinary pose before polling, including on an input
        // frame that cancels the shot. Never rotate or move the pawn itself.
        if (DepartureShot.Active())
        {
            HullMesh->SetRelativeRotation(FRotator::ZeroRotator);
            HullMesh->SetWorldLocation(GetActorLocation() + Drive.Presentation());
        }
        PollInput(*PC, DeltaSeconds);
        UpdateShipViewer(*PC);
        if (bWasDocked && !Drive.Ship.docked && !Drive.Ship.map && !Drive.Ship.rescue &&
            !Menu.bReducedMotion && !bTrial && (!FApp::IsUnattended() ||
                FParse::Param(FCommandLine::Get(), TEXT("DorbitBayShot"))))
        {
            DepartureShot.Age = 0.;
            DepartureShot.bWaitForPadRelease = Menu.Pad.AnyHeld();
            DepartureShot.Berth = GetActorLocation();
        }
        else if (DepartureShot.Active()) DepartureShot.Age += DeltaSeconds;
        if (DepartureShot.Active())
        {
            if (!Menu.Pad.AnyHeld()) DepartureShot.bWaitForPadRelease = false;
            if (bSaveError || Combat.View.warning || Combat.View.incoming ||
                Menu.bReducedMotion || MainMenu.Visible() || Menu.bOpen || Deck.bOpen || Trade.open ||
                bStation || Chart.bOpen || Drive.Ship.map || Drive.Ship.rescue || Drive.Ship.docked ||
                bSteering || bInspect || Combat.bAuto || Drive.Navigator.enabled() ||
                (!bWasDocked && PC->WasInputKeyJustPressed(EKeys::AnyKey)) ||
                (!DepartureShot.bWaitForPadRelease && Menu.Pad.AnyHeld()) || !HullMesh->GetStaticMesh() ||
                !GetActorLocation().Equals(DepartureShot.Berth, 50.) || !Sector.IsValid())
                DepartureShot.Stop();
            else
            {
                const FBox Bounds = HullMesh->GetStaticMesh()->GetBoundingBox();
                const auto Pose = DepartureShot.Pose(AFlightSector::MapPoint({-38.,-8.,0.}),
                    18. - Bounds.Min.Z * HullMesh->GetComponentScale().Z, VisibleHull);
                HullMesh->SetWorldLocationAndRotation(Pose.Point, Pose.Orientation);
                Sector->SetDrive(*HullMesh, VisibleHull, Pose.Power, false);
            }
        }
        Menu.UpdateMix();
        Menu.NavigationSounds(this, Drive.Ship, Waypoint, Combat.bAnchored && !MainMenu.Visible());
        Radio.SetMaster(Menu.bMuted ? 0 : Menu.MasterPercent);
        Radio.Tick(this, bStation || Menu.bOpen || Deck.bOpen || Chart.bOpen || Trade.open ||
            MainMenu.Visible() || FirstFlight.InConsole() || Drive.Ship.docked || Drive.Ship.rescue, Menu.bMuted);
        // Place the repair tools after the hull's bank and presentation
        // offset have been applied. This also clears stale FX on disconnect.
        const auto& View = Combat.View;
        if (Combat.bAnchored && Sector.IsValid() && !MainMenu.Visible() && !FirstFlight.InConsole() &&
            !Drive.Ship.docked && !View.rescue && HullMesh->IsVisible() &&
            (View.repairing || View.inFlight || (EquipmentFX && EquipmentFX->HasWake())))
        {
            if (!EquipmentFX) EquipmentFX = MakeShared<FFlightEquipmentFX>();
            FVector Eye;
            FRotator Facing;
            PC->GetPlayerViewPoint(Eye, Facing);
            EquipmentFX->Update(*Sector, *HullMesh, View, Eye, DeltaSeconds, Menu.bReducedMotion,
                Link ? Link->Snapshot().owner : 0u, Drive.Ship.map);
        }
        else if (EquipmentFX) EquipmentFX->Clear();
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
    FVector Desired = Pivot - OutResult.Rotation.Vector() *
        (bInspect ? 870.0 : 1060.0 + FBayDeparture::Setback(VisibleHull));
#if !UE_BUILD_SHIPPING
    if (bClearanceView)
    {
        Desired = Origin + Facing.RotateVector(FVector(2050., -5600., 2150.));
        OutResult.Rotation = (Origin + Facing.Vector() * 2050. - Desired).Rotation();
    }
#endif
    if (FirstFlight.InConsole() && !bStation)
    {
        Desired = Origin + Facing.RotateVector(FVector(-920., -640., 420.));
        OutResult.Rotation = (Origin - Desired).Rotation();
    }
    FHitResult Hit;
    const bool bObstructed = GetWorld()->SweepSingleByChannel(Hit, Origin, Desired, FQuat::Identity,
        ECC_Visibility, FCollisionShape::MakeSphere(50.f), FCollisionQueryParams(SCENE_QUERY_STAT(ChaseCamera), false, this));
    OutResult.Location = bObstructed ? Hit.Location : Desired;
    if (Menu.ShakePercent && !Menu.bReducedMotion && !bInspect && !bStation && !Drive.Ship.docked &&
        !Menu.bOpen && !Deck.bOpen && !Chart.bOpen && !MainMenu.Visible())
    {
        // A brief, opt-in camera roll. Never move the hull, input or aim ray.
        const double Age = FPlatformTime::Seconds() - (Combat.DamageUntil - 1.2);
        if (Age >= 0. && Age < .28)
            OutResult.Rotation.Roll += .006 * Menu.ShakePercent * FMath::Sin(Age * 68.) * (1. - Age / .28);
    }

    if (DepartureShot.Active())
    {
        OutResult.Location = DepartureShot.Eye;
        OutResult.Rotation = DepartureShot.Rotation;
    }

    // Unreal stores a horizontal FOV. Convert the vertical lens for the actual viewport.
    int32 Width = 0, Height = 0;
    if (APlayerController* PC = Cast<APlayerController>(GetController()))
    {
        PC->GetViewportSize(Width, Height);
    }
    OutResult.AspectRatio = Width > 0 && Height > 0 ? float(Width) / Height : 16.f / 9.f;
    OutResult.AspectRatioAxisConstraint = AspectRatio_MaintainXFOV;
    OutResult.bConstrainAspectRatio = false;
    OutResult.FOV = FMath::RadiansToDegrees(2.f * FMath::Atan(OutResult.AspectRatio * FMath::Tan(FMath::DegreesToRadians((DepartureShot.Active() ? DepartureShot.Fov : Lens()) * 0.5f))));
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
    GaugeFont = MakeFont(TEXT("BoldCondensed"), 18);

    const auto Icon = [](const FString& Name)
    {
#if WITH_EDITOR
        if (AFlightSector::MenuPreviewRun()) return static_cast<UTexture2D*>(nullptr);
#endif
        return LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("/Game/Trial/Hud%s.Hud%s"), *Name, *Name));
    };
    for (const auto& Hull : DorbitFlight::ShipCatalog) HullIcons.Add(Icon(UTF8_TO_TCHAR(Hull.name)));
    // The ammunition actions are contiguous, from Pulse I to Rook H.
    for (int32 I = 1; I <= 4; ++I) AmmoIcons.Add(Icon(FString::Printf(TEXT("Pulse%d"), I)));
    for (int32 I = 1; I <= 6; ++I) AmmoIcons.Add(Icon(FString::Printf(TEXT("Rocket%d"), I)));
}

void AFlightHUD::DrawHUD()
{
    Super::DrawHUD();
    APlayerController* PC = GetOwningPlayerController();
    AFlightPilot* Pilot = PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    if (!Canvas || !Pilot || !LabelFont || Pilot->DepartureShot.Active()) return;

    float Scale = FMath::Min(Canvas->SizeX / 1920.f, Canvas->SizeY / 1080.f);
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
    if (Pilot->FirstFlight.InConsole() && !Pilot->bStation && !Pilot->Trade.open)
    {
        DrawPreflight(*Pilot);
        return;
    }
    const auto& Deck = Pilot->Deck;
    if (Deck.bOpen)
    {
        DrawDeck(*Pilot, Scale);
        return;
    }
    if (Pilot->bHideHUD || !Pilot->Sector.IsValid()) return;
    if (Pilot->Trade.open)
    {
        DrawTrade(*Pilot, Scale);
        return;
    }
    if (Pilot->Chart.bOpen)
    {
        DrawChart(*Pilot, Scale);
        return;
    }
    if (!Pilot->bStation && !Pilot->Drive.Ship.docked && !Pilot->bTrial) Scale *= Deck.HudFactor();
    const float W = Canvas->SizeX / Scale;
    using RoleColor = FFlightMenu::ERole;
    const auto& Options = Pilot->Menu;
    const bool bLargeHUD = !Pilot->bStation && !Pilot->Drive.Ship.docked && !Pilot->bTrial && Deck.HudFactor() > 1.f;
    // The text setting and an enlarged HUD both specify a minimum reading
    // size. Multiplying them would make a 160% caption 208% at the top step.
    const float MessageScale = FMath::Max(1.f, Options.MessagePercent * .01f / (bLargeHUD ? Deck.HudFactor() : 1.f));
    const float H = Canvas->SizeY / Scale;
    // A vertical bar occupies the left edge. Keep its default column clear
    // of the objective, ship dial and introductory lesson.
    const bool bVerticalBar = Deck.bVertical && !Deck.Hidden[FFlightDeck::Bar] && !Pilot->bTrial &&
        !Pilot->bStation && !Pilot->Drive.Ship.docked && !Pilot->Combat.View.rescue;
    const float BarInset = bVerticalBar ? 92.f : 0.f;
    const float Left = 54.f + BarInset;
    const float Right = W - 54.f;
    const FLinearColor White(.87f, .95f, 1.f);
    const FLinearColor Muted(.56f, .72f, .81f);
    const FLinearColor Ice(.20f, .81f, .96f);
    const FLinearColor Amber(1.f, .54f, .17f);
    const FLinearColor Ink(.001f, .006f, .012f, .76f);
    const FLinearColor Orange(1.f,.31f,.012f), Mint(.13f,.83f,.54f), Rim(.16f,.24f,.28f);

    // All coordinates are in 1080p design pixels. Align by the measured glyph run,
    // then snap once in viewport space, including on fractional window scales.
    // A projected contact can cross any instrument. Reserve the actual glyph
    // runs so we can place its name on a clear side of the bracket.
    FlightContactHUD::FBounds Labels, TextRuns;
    // Keep caption avoidance in the common HUD coordinate system, including
    // when an instrument temporarily uses its own pixel scale.
    const float LayoutScale = Scale;
    float PanelShift = 0.f;
    const auto FlightPanel = [&](float X, float Y, float Width, float Height)
    {
        Y += PanelShift;
        DrawRect(Ink, X * Scale, Y * Scale, Width * Scale, Height * Scale);
        const float Multiple = Scale/LayoutScale;
        Labels.Emplace(FVector2D(X - 3, Y - 3)*Multiple, FVector2D(X + Width + 3, Y + Height + 3)*Multiple);
    };
    if (Pilot->ShowRadar())
    {
        const float Zoom = Deck.Factor(FFlightDeck::Radar);
        const auto Area = Pilot->Chart.Radar(Deck, W / Zoom, H / Zoom);
        Labels.Emplace(Area.Min * Zoom, Area.Max * Zoom);
        DrawChart(*Pilot, Scale * Zoom);
    }
    const auto Label = [&](const FString& Text, float X, float Y, FLinearColor Color, UFont* Font, float Align = 0.f,
        bool bMessage = false, float MaxWidth = 0.f)
    {
        float Width = 0.f, Height = 0.f;
        Canvas->TextSize(Font, Text, Width, Height);
        Y += PanelShift;
        const float Zoom = MaxWidth > 0.f && Width > MaxWidth ? MaxWidth / Width : bMessage ? MessageScale : 1.f;
        Width *= Zoom;
        Height *= Zoom;
        const FVector2D Position(FMath::RoundToFloat((X - Align * Width) * Scale),
                                 FMath::RoundToFloat((Y - Height * .5f) * Scale));
        const FVector2D TopLeft = Position / LayoutScale;
        const FVector2D Measured = FVector2D(Width, Height)*(Scale/LayoutScale);
        Labels.Emplace(TopLeft - FVector2D(3, 2), TopLeft + Measured + FVector2D(3, 2));
        const bool bSolidMessage = bMessage && Options.bSolidMessages;
        if ((Options.bSolidText || bSolidMessage) && Width > 0.f)
        {
            const FBox2D Run(TopLeft, TopLeft + Measured);
            FBox2D Back;
            if (FlightContactHUD::Backing(Run, TextRuns, Back))
                DrawRect(FLinearColor(.001f, .004f, .009f, bSolidMessage ? 1.f : .96f), Back.Min.X * LayoutScale, Back.Min.Y * LayoutScale,
                    Back.GetSize().X * LayoutScale, Back.GetSize().Y * LayoutScale);
            TextRuns.Add(Run);
        }
        FCanvasTextItem Item(Position, FText::FromString(Text), Font, Color);
        Item.Scale = FVector2D(Scale * Zoom);
        Item.bOutlined = true;
        Item.OutlineColor = Ink;
        Canvas->DrawItem(Item);
        return Width;
    };
    const auto Stroke = [&](FVector2D A, FVector2D B, FLinearColor Color, float Thickness = 1.5f)
    {
        A.Y += PanelShift;
        B.Y += PanelShift;
        DrawLine(A.X * Scale, A.Y * Scale, B.X * Scale, B.Y * Scale, Color, FMath::Max(1.f, Thickness * Scale));
    };
    const auto Meter = [&](float X, float Y, float Width, float Fraction, FLinearColor Color)
    {
        Y += PanelShift;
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

    if (!Pilot->bTrial && !Pilot->bStation && !Pilot->FirstFlight.InConsole() && !Pilot->Drive.Ship.docked && !Pilot->Combat.View.rescue)
    {
        // A full vertical strip must still fit on the screen at 130% HUD scale.
        const float BarRatio = Deck.HudFactor() / Deck.BarFactor();
        if (!Deck.bPicker) DrawDeck(*Pilot, Scale / BarRatio);
        if (!Deck.Hidden[FFlightDeck::Bar])
        {
            const auto Bounds = Deck.BarBounds(W * BarRatio, H * BarRatio, Pilot->FlightSlots().Num());
            Labels.Emplace(Bounds.Min / BarRatio, Bounds.Max / BarRatio);
        }
    }
    ON_SCOPE_EXIT
    {
        if (Deck.bPicker && !Pilot->bStation && !Pilot->Drive.Ship.docked && !Pilot->Combat.View.rescue)
            DrawDeck(*Pilot, Scale * Deck.BarFactor() / Deck.HudFactor());
        if (FPlatformTime::Seconds() < Deck.AlertUntil && !Pilot->bStation)
            Label(Deck.Alert,W*.5f,H-332,Amber,KeyFont,.5f,true);
    };
    if (!Pilot->Link && !Pilot->GuestWarning.IsEmpty())
        Label(Pilot->GuestWarning, W*.5f, H-350, Amber, KeyFont, .5f);
    if (Deck.bSaveFailed || Deck.bReadFailed)
        Label(Deck.bSaveFailed ? TEXT("Cockpit settings unsaved    /    F5 to retry") :
            TEXT("Some cockpit settings could not load    /    F5 to review"), W*.5f, H-320, Amber, KeyFont, .5f);
    const FSentinelCombat& Combat = Pilot->Combat;
    const auto& Fight = Combat.View;
    const FWaymarkDrive& Drive = Pilot->Drive;
    const FFlightLayout Layout{W, H, Left, bLargeHUD};
    const float Base = Layout.TargetBase();
    const auto& ActiveHull = DorbitFlight::ShipCatalog[Fight.yard.active];
    const auto MaximumHull = Fight.skills.hull(ActiveHull.hull);
    const bool bGauge = !Deck.Hidden[FFlightDeck::Speed] && !Pilot->bStation && !Drive.Ship.docked;
    if (bGauge)
    {
        const float Multiple = Deck.Factor(FFlightDeck::Speed);
        TGuardValue<float> InstrumentScale(Scale,LayoutScale*Multiple);
        const auto Point = Deck.Position(FFlightDeck::Speed, {32 + BarInset, H/Multiple - 304},
            {454, 288}, W/Multiple, H/Multiple);
        Labels.Emplace(Point*Multiple, (Point+FVector2D(454,288))*Multiple);
        DrawRect(Ink.CopyWithNewOpacity(.60f), (Point.X+136)*Scale, Point.Y*Scale, 318*Scale, 288*Scale);
        const FVector2D Dial = Point + FVector2D(136, 136);
        Canvas->K2_DrawPolygon(nullptr, Dial * Scale, FVector2D(135 * Scale), 96, Ink);
        const auto Ray = [](float Degrees)
        {
            const float A = FMath::DegreesToRadians(Degrees);
            return FVector2D(FMath::Cos(A), FMath::Sin(A));
        };
        for (int32 I = 0; I < 96; ++I)
        {
            const auto Axis = Ray(I * 3.75f);
            Stroke(Dial + Axis * 135., Dial + Ray((I+1) * 3.75f) * 135., Rim);
            Stroke(Dial + Axis * (I % 4 ? 104. : 99.), Dial + Axis * 107., Rim, 1.f);
        }
        const FCanvasTileItem Solid({}, FVector2D(1.), White);
        const auto Arc = [&](float Start, float End, int32 Count, float Fraction, FLinearColor Tint)
        {
            const float Step = (End - Start) / Count;
            // Build the arc before submitting it. The canvas requires a
            // non-empty triangle list even when the instrument reads zero.
            TArray<FCanvasUVTri> Faces;
            Faces.Reserve(Count * 2);
            for (int32 I = 0; I < Count; ++I)
            {
                const auto A = Ray(Start + (I + .065f) * Step);
                const auto B = Ray(Start + (I + .935f) * Step);
                const auto Color = I < FMath::RoundToInt(Fraction * Count) ? Tint : FLinearColor(.025f,.066f,.081f);
                const auto Face = [&](FVector2D P, FVector2D Q, FVector2D R)
                {
                    FCanvasUVTri Tri{};
                    Tri.V0_Pos = (Dial + P) * Scale;
                    Tri.V1_Pos = (Dial + Q) * Scale;
                    Tri.V2_Pos = (Dial + R) * Scale;
                    Tri.V0_Color = Tri.V1_Color = Tri.V2_Color = Color;
                    Faces.Add(Tri);
                };
                Face(A*111., A*126., B*126.);
                Face(A*111., B*126., B*111.);
            }
            FCanvasTriangleItem Band(Faces, Solid.Texture);
            Band.BlendMode = SE_BLEND_Translucent;
            Canvas->DrawItem(Band);
        };
        const auto Stats = Fight.boosts.stats(DorbitFlight::shipStats(DorbitFlight::ownerProfile(Fight)).generators);
        const float Shield = Stats.shield > 0. ? Fight.pilotShield / Stats.shield : 0.;
        const float Hull = Fight.pilotHull / MaximumHull;
        const auto Integrity = Hull < .25f ? Options.Tint(RoleColor::Hostile, FLinearColor(1.f,.12f,.06f)) :
            Options.Tint(RoleColor::Station, Mint);
        const auto ShieldTint = Options.Tint(RoleColor::Pilot, Ice);
        Arc(144, 262, 25, Shield, ShieldTint);
        Arc(36, -82, 25, Hull, Integrity);
        Arc(128, 52, 16, Drive.Ship.energy * .01f, Orange);
        if (auto* Icon = HullIcons[Fight.yard.active].Get())
            DrawTexture(Icon, (Dial.X - 68)*Scale, (Dial.Y - 68)*Scale, 136*Scale, 136*Scale, 0,0,1,1);
        const float X = Point.X + 290, Y = Point.Y + 20;
        Stroke({X-68,Y+14}, {X+148,Y+14}, Rim, 1.f);
        Label(FString(UTF8_TO_TCHAR(ActiveHull.name)).ToUpper(), X, Y, White, KeyFont);
        const auto Vital = [&](float Row, float Fraction, float Value, FLinearColor Tint, bool bShield)
        {
            for (float Side : {-1.f,1.f})
            {
                Stroke({X+8,Row-8}, {X+8+Side*7,Row-4}, Tint, 2.f);
                Stroke({X+8+Side*7,Row-4}, {X+8+Side*6,Row+3}, Tint, 2.f);
                Stroke({X+8+Side*6,Row+3}, {X+8,Row+8}, Tint, 2.f);
                if (!bShield) Stroke({X+8+Side*7,Row-4}, {X+8,Row}, Tint, 2.f);
            }
            if (!bShield) Stroke({X+8,Row}, {X+8,Row+8}, Tint, 2.f);
            Label(FString::Printf(TEXT("%.0f%%"), Fraction*100.f), X+24, Row, Tint, GaugeFont);
            Label(FText::AsNumber(FMath::RoundToInt(Value)).ToString(), X+148, Row, White, KeyFont, 1.f);
        };
        Vital(Y+42, Shield, Fight.pilotShield, ShieldTint, true);
        Vital(Y+88, Hull, Fight.pilotHull, Integrity, false);
        for (float At : {X+2, X+9})
            for (float Side : {-7.f, 7.f}) Stroke({At,Y+134+Side}, {At+5,Y+134}, Orange, 3.f);
        Label(FString::Printf(TEXT("%.0f"), Drive.Ship.energy), X+24, Y+134, White, GaugeFont);
        Label(Drive.Ship.energy <= 1.f ? TEXT("REGEN") : TEXT("BOOST"), X+148, Y+134, Muted, KeyFont, 1.f);
        Label(FString::Printf(TEXT("%.0f"), Pilot->SpeedMetres()), X+94, Y+217, White, SpeedFont, 1.f);
        Label(TEXT("m/s"), X+101, Y+226, Muted, KeyFont);
        Stroke({X,Y+245}, {X+148,Y+245}, Rim, 1.f);
        const float Top = Drive.Ship.cruising ? Stats.speed + 240. : Stats.boost;
        Stroke({X,Y+245}, {X+148*FMath::Clamp(float(Pilot->SpeedMetres()/Top),0.f,1.f),Y+245}, Orange, 2.f);
        Label(Drive.Ship.cruising ? TEXT("CRUISE") : Drive.Ship.boost ? TEXT("BOOSTING") : TEXT("FLIGHT ASSIST"),
            X, Y+259, Drive.Ship.cruising || Drive.Ship.boost ? Amber : Muted, KeyFont);
    }

    // Introduction follows the same story gates as the source HUD. Keep
    // service panels, vital readings and attack warnings available throughout.
    const int32 Introduction = Pilot->IntroductionStep();
    if (Pilot->FirstFlight.Showing && !Pilot->bStation && !Drive.Ship.docked && !Drive.Ship.rescue)
    {
        const float Fit = Layout.LessonScale();
        const float Offset = bLargeHUD && bVerticalBar ? BarInset : 0.f;
        const float Mid = W * .5f + Offset;
        DrawLesson(*Pilot, Scale * Fit, Mid * 2 / Fit, (H - 290) / Fit + 290);
        Labels.Emplace(FVector2D(Mid - 330 * Fit, H - 290), FVector2D(Mid + 330 * Fit, H - 290 + 52 * Fit));
    }
    using G = DorbitFlight::Gamepad;
    const auto& Pad = Pilot->Menu.Pad;
    const auto KeyText = [&](FKey K)
    {
        if (Pad.bActive)
        {
            if (K == EKeys::RightMouseButton) return FString(TEXT("RS"));
            if (K == EKeys::LeftShift) return Pad.Label(G::Boost);
            if (K == EKeys::Tab) return Pad.Label(G::Cycle);
            if (K == EKeys::P) return Pad.Label(G::Autopilot);
            if (K == EKeys::M) return Pad.Label(G::Map);
            if (K == EKeys::J) return Pad.Label(G::Jump);
            if (K == EKeys::R) return Pad.Label(G::RepairHull);
            if (K == EKeys::SpaceBar) return Pad.Label(G::Fire);
            if (K == EKeys::F) return Pad.Label(G::Rocket);
            if (K == EKeys::G) return Pad.Label(G::Launcher);
            if (K == EKeys::Q) return Pad.Label(G::Descend);
            if (K == EKeys::E) return Pad.Label(G::Rise);
            if (K == EKeys::X) return Pad.Label(G::Evade);
            if (K == EKeys::V) return Pad.Label(G::Cruise);
            if (K == EKeys::Y) return Pad.Label(G::Cycle);
            if (K == EKeys::W || K == EKeys::S || K == EKeys::A || K == EKeys::D) return FString(TEXT("LS"));
        }
        return Pilot->bStation ? K.GetDisplayName().ToString() : Deck.Caption(K);
    };
    const auto FlightHint = [&](FKey K) { return Pad.bActive ? KeyText(K) : Deck.Caption(K); };
    const auto RelayKey = [&]() { return Pad.bActive ? Pad.Label(G::Relay) : Deck.Caption(EKeys::J); };
    const auto AttackLane = [&]()
    {
        return FString::Printf(TEXT("> Attack lane    /    Alt+%s emitter    %s approach    %s lock"),
            *Deck.Caption(EKeys::N), *FlightHint(EKeys::P), *FlightHint(EKeys::Tab));
    };
    const bool bCruiseAllowed = DorbitFlight::allowsCruise(Drive.Ship.map);
    const bool bCanEvade = !Drive.Ship.cooldown && Drive.Ship.energy >= 25.f && !Drive.Ship.cruising && !Drive.Ship.braking;
    if ((!Deck.Hidden[FFlightDeck::Tips] || Pad.bActive) && Pilot->bStation)
    {
        const auto Tips = Deck.Position(FFlightDeck::Tips, {Left, H - 54}, {W - 2*Left, 28}, W,H);
        if (Pad.bActive)
        {
            const TCHAR* Extra = Pilot->Panel == EServicePanel::Lasers || Pilot->Panel == EServicePanel::Generators ?
                TEXT("X   Fit / store") : Pilot->Panel == EServicePanel::Armory ? TEXT("RS   T / K / O / U") :
                Pilot->Panel == EServicePanel::Journal || Pilot->Panel == EServicePanel::RollCall ?
                TEXT("RS   Volume     X   Replay") : TEXT("X Y   Home End");
            Label(FString::Printf(TEXT("A   Order %d    /    LT RT   Change number     LB RB   Page     L3   Shift     %s     View   Dock / launch     B   Back"),
                Pad.Digit, Extra), Tips.X, Tips.Y + 14, Ice, KeyFont);
        }
        else Label(TEXT("Tab    Next service       Esc    Close services"), Tips.X, Tips.Y + 14, White, KeyFont);
        if (!Pad.bActive && Pilot->bCampaign && (Pilot->Panel == EServicePanel::Journal || Pilot->Panel == EServicePanel::RollCall))
        {
            const bool bRecords = Pilot->Panel == EServicePanel::Journal && DorbitFlight::Expedition::index(Drive.Ship.map) >= 0;
            Label(FString::Printf(TEXT("Home    Replay / stop      - / +    Radio %d%%%s%s"), Pilot->Radio.Level,
                Pilot->Menu.bMuted ? TEXT("   (muted)") : TEXT(""),
                bRecords ? TEXT("      5-8    Archives      9    Memory") : TEXT("")),
                Tips.X + W - 2*Left, Tips.Y + 14, Ice, KeyFont, 1.f);
        }
    }
    else if (Deck.ShouldShow(FFlightDeck::Tips,Introduction) &&
        Layout.CompactHints(bVerticalBar))
    {
        // A transient receipt takes the bottom two rows until it expires.
        if (FPlatformTime::Seconds() >= Pilot->PayoutUntil && FPlatformTime::Seconds() >= Pilot->DeliveryUntil)
        {
            const float Multiple = Deck.Factor(FFlightDeck::Tips);
            TGuardValue<float> InstrumentScale(Scale,LayoutScale*Multiple);
            const auto Size = Layout.HintSize();
            const auto At = Deck.Position(FFlightDeck::Tips, Layout.HintOrigin(Multiple), Size, W/Multiple, H/Multiple);
            FlightPanel(At.X, At.Y, Size.X, Size.Y);
            const float Span = Size.X * .25f;
            const auto Cell = [&](int32 I, const FString& Key, const TCHAR* Action, bool bReady = true)
            {
                Label(Key + TEXT("  ") + Action, At.X + (I % 4 + .5f) * Span, At.Y + 9 + (I / 4) * 19,
                    bReady ? White : Amber, LabelFont, .5f, false, Span - 6);
            };
            Cell(0, KeyText(EKeys::RightMouseButton), TEXT("Steer"));
            Cell(1, KeyText(EKeys::Tab), TEXT("Target"));
            Cell(2, KeyText(EKeys::SpaceBar), TEXT("Fire"));
            Cell(3, KeyText(EKeys::LeftShift), TEXT("Boost"));
            Cell(4, KeyText(EKeys::X), bCanEvade ? TEXT("Evade") : TEXT("Evade off"), bCanEvade);
            Cell(5, KeyText(EKeys::V), bCruiseAllowed ? TEXT("Cruise") : TEXT("Cruise off"), bCruiseAllowed);
            Cell(6, Pad.bActive ? Pad.Label(G::Map) : FString(TEXT("M")), TEXT("Map"));
            Cell(7, Pad.bActive ? TEXT("Start") : TEXT("Esc"), TEXT("Menu"));
        }
    }
    else if (Deck.ShouldShow(FFlightDeck::Tips,Introduction))
    {
        const float Multiple = Deck.Factor(FFlightDeck::Tips);
        TGuardValue<float> InstrumentScale(Scale,LayoutScale*Multiple);
        const auto Strip = Deck.Position(FFlightDeck::Tips, {W*.5f/Multiple-520+BarInset,H/Multiple-82},
            {1040,68}, W/Multiple,H/Multiple) + FVector2D(66,0);
        float Next = Strip.X;
        const auto Hint = [&](const FString& Key, const TCHAR* Action, bool bReady = true)
        {
            float Width, Height;
            Canvas->TextSize(KeyFont, Key, Width, Height);
            FlightPanel(Next, Strip.Y+34, Width+16, 29);
            Stroke({Next,Strip.Y+63}, {Next+Width+16,Strip.Y+63}, Rim, 1.f);
            Next += Label(Key, Next+8, Strip.Y+48, White, KeyFont) + 24;
            Next += Label(Action, Next, Strip.Y+48, bReady ? Muted : Amber, LabelFont) + 20;
        };
        Hint(Pad.bActive ? FString(TEXT("RS")) : KeyText(EKeys::RightMouseButton), TEXT("Steer"));
        Hint(Pad.bActive ? Pad.Label(G::Cycle) : KeyText(EKeys::Tab), TEXT("Target"));
        Hint(KeyText(EKeys::SpaceBar), TEXT("Fire"));
        Hint(Pad.bActive ? Pad.Label(G::Boost) : KeyText(EKeys::LeftShift), TEXT("Boost"));
        Hint(KeyText(EKeys::X), bCanEvade ? TEXT("Evade") : TEXT("Evade off"), bCanEvade);
        Hint(KeyText(EKeys::V), bCruiseAllowed ? TEXT("Cruise") : TEXT("Cruise off"), bCruiseAllowed);
        if (!Pilot->bTrial && !Drive.Ship.docked) Hint(Pad.bActive ? Pad.Label(G::Map) : FString(TEXT("M")), TEXT("Map"));
        Hint(Pad.bActive ? TEXT("Start") : TEXT("Esc"), TEXT("Menu"));
        FString Extra = FString::Printf(TEXT("%s%s%s%s Thrust    %s/%s Down/up    %s Orbit    %s HUD    %s %s"),
            *KeyText(EKeys::W), *KeyText(EKeys::A), *KeyText(EKeys::S), *KeyText(EKeys::D),
            *KeyText(EKeys::Q), *KeyText(EKeys::E), *KeyText(EKeys::C), *KeyText(EKeys::H), *KeyText(EKeys::P),
            Drive.Navigator.enabled() ? TEXT("Cancel") : TEXT("Autopilot"));
        if (Pilot->bTrial) Extra += Pilot->Link ? TEXT("    N Marker") : TEXT("    N Marker    1-5 Tour    R Reset");
        else Extra += TEXT("    Alt+M Sector    Alt+") + KeyText(EKeys::N) + TEXT(" Marker    F5 Cockpit");
        Extra += TEXT("    F6 Help");
        if (Pilot->MainMenu.bEnabled) Extra += TEXT("    F7 Main menu");
        if (Pad.bActive)
            Extra = FString::Printf(TEXT("LS Thrust    %s/%s Down/up    %s Rocket    %s Launcher    %s Autopilot    %s Jump    %s Repair"),
                *KeyText(EKeys::Q), *KeyText(EKeys::E), *KeyText(EKeys::F), *KeyText(EKeys::G),
                *Pad.Label(G::Autopilot), *Pad.Label(G::Jump), *Pad.Label(G::RepairHull));
        Label(Extra, Strip.X+454, Strip.Y+12, Muted, LabelFont, .5f);
    }
    if (!Deck.Hidden[FFlightDeck::Performance] && Pilot->Menu.bPerformance && Pilot->Menu.FPS)
    {
        const float Multiple = Deck.Factor(FFlightDeck::Performance);
        TGuardValue<float> InstrumentScale(Scale,LayoutScale*Multiple);
        const auto At = Deck.Position(FFlightDeck::Performance, {W/Multiple-162,bLargeHUD ? 8.f : H/Multiple-54},
            {108,28}, W/Multiple,H/Multiple);
        Label(FString::Printf(TEXT("%d FPS"), Pilot->Menu.FPS), At.X + 54, At.Y + 14, Ice, KeyFont, .5f);
    }

    const FVector Origin = Pilot->GetActorLocation();
    namespace Galaxy = DorbitFlight::GalaxyGates;
    const auto* Arena = Galaxy::find(Drive.Ship.map);
    const auto& GateRun = Pilot->Combat.View.gate;
    const auto Hazard = DorbitFlight::Navigation::boundary(Drive.Ship, Pilot->Combat.View.exposure);
    const double Outside = -Hazard.remaining;
    const bool bReentry = Hazard.outside() && !Drive.Ship.rescue && !Drive.Ship.docked;
    const auto RadiationTint = Options.Tint(RoleColor::Hostile, FLinearColor(1.f, .31f, .12f));
    if (Hazard.warning() && !Pilot->bStation && !Drive.Ship.docked && !Drive.Ship.rescue)
    {
        if (bReentry)
        {
            const float Alpha = Options.bReducedMotion ? .7f :
                .65f + .18f * FMath::Sin(float(Hazard.seconds) * 3.f);
            const auto Border = RadiationTint.CopyWithNewOpacity(Alpha);
            const float Band = 7.f * Scale;
            DrawRect(Border, 0, 0, W * Scale, Band);
            DrawRect(Border, 0, (H - 7) * Scale, W * Scale, Band);
            DrawRect(Border, 0, Band, Band, (H - 14) * Scale);
            DrawRect(Border, (W - 7) * Scale, Band, Band, (H - 14) * Scale);
        }
        const FString Warning = bReentry ?
            FString::Printf(TEXT("! RADIATION   +%s   /   %.1f s   /   %.1f%% hull/s"),
                *FlightRange(Outside), Hazard.seconds, Hazard.percentPerSecond()) :
            FString::Printf(TEXT("! RADIATION EDGE   /   %s"), *FlightRange(Hazard.remaining));
        Label(Warning, W * .5f, 46, bReentry ? RadiationTint : Amber, KeyFont, .5f, true);
    }

    // Clip a ray from the optical centre to the instrument-safe rectangle. Camera
    // space keeps it pointing the right way behind the ship and during orbit.
    const auto Bearing = [&](const FVector& Point, FLinearColor Color, float Inset)
    {
        if (Pilot->bStation) return;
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
        FVector2D Tip;
        if (!FlightContactHUD::FindBearing(Centre, Dir, 1. / Limit, Labels, Tip)) return;
        const FVector2D Mid = Tip - Dir * 7.;
        Labels.Emplace(Mid - FVector2D(14.), Mid + FVector2D(14.));
        const FVector2D Normal(-Dir.Y, Dir.X);
        for (int32 Side : {-1, 1})
        {
            const FVector2D Wing = Tip - Dir * 13. + Normal * (Side * 8.);
            Stroke(Tip, Wing, Ink, 4.f);
            Stroke(Tip, Wing, Color, 2.f);
        }
    };

    // Project navigation cues after laying out the radio, mission and radar.
    // Even a translucent panel must not let a label bleed through its text.
    enum class EMark { Route, Goal, Memory, Aim, BearingOnly };
    struct FMark
    {
        EMark Kind;
        FVector Point;
        FLinearColor Tint;
        float Inset;
        FString Text;
    };
    TArray<FMark, TInlineAllocator<6>> Marks;
    // Keep the exit selected for the next interval without sending players
    // back to a sealed gate. Other waypoints remain useful during a wave.
    const bool bExitSealed = Arena && GateRun.phase == Galaxy::Phase::Fighting;
    const bool bNavigating = bReentry || (Pilot->Waypoint != INDEX_NONE && !(bExitSealed && Pilot->Waypoint == RiftWaypoint));
    if (!Pilot->bStation && !Pilot->bTrial && !bReentry)
    {
        using namespace DorbitFlight::SectorRoutes;
        FString Route = UTF8_TO_TCHAR(Galaxy::locationName(Drive.Ship.map));
        if (Pilot->DestinationIndex != INDEX_NONE)
            Route += FString::Printf(TEXT("    >    %s"), UTF8_TO_TCHAR(Sectors[Pilot->DestinationIndex].name));
        if (!Hazard.warning()) Label(Route, W * .5f, 46, Ice, KeyFont, .5f);
        if (const auto* Gate = Galaxy::departure(Drive.Ship, GateRun.openMap()))
        {
            const FString Prompt = bExitSealed ? FString(TEXT("Clear the wave to unlock the exit")) :
                Drive.Ship.jumpCooldown ?
                FString::Printf(TEXT("Gate stabilizing   %.1f s"), Drive.Ship.jumpCooldown * DorbitFlight::TickSeconds) :
                FString::Printf(TEXT("%s   /   Jump to %s"), *(Pad.bActive ? Pad.Label(G::Jump) : KeyText(EKeys::J)),
                    UTF8_TO_TCHAR(Galaxy::locationName(Gate->destination)));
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
                    Marks.Add(FMark{EMark::Memory, Cache, MemoryGold, 46.f, TEXT("MEMORY")});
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
                    FString::Printf(TEXT("%s    /    Local relay to %s"), *(Pad.bActive ? Pad.Label(G::Relay) : KeyText(EKeys::J)), UTF8_TO_TCHAR(To));
            }
            if (!Prompt.IsEmpty()) Label(Prompt, W * .5f, 74, White, KeyFont, .5f);
            if (Sample == 1 || Sample == 3)
            {
                const auto V = DorbitFlight::Campaign::flightPoint(Field::source(Map, Sample));
                Marks.Add(FMark{EMark::Aim, {V.x, V.y, V.z}, Ice, 42.f, TEXT("AIM")});
            }
            if (FPlatformTime::Seconds() < Pilot->SurveyUntil)
                Label(Pilot->SurveyReceipt, W * .5f, 110, Ice, LabelFont, .5f);
        }
    }
    // Match the source crossing notice without hiding the reticle. Give
    // a live assault, the arena panel, and immediate warnings precedence.
    if (Pilot->ArrivalSeconds > 0.f && !Pilot->bStation && Outside <= 0. && !Pilot->bSaveError &&
        !Fight.rescue && !Fight.warning && !Fight.incoming && !Drive.Ship.locked &&
        !Arena && (Drive.Ship.map || !Fight.assault.visible(Fight.campaign.state.step)) &&
        FPlatformTime::Seconds() >= Pilot->SurveyUntil && Drive.Ship.map < 8)
    {
        static constexpr const TCHAR* Threat[] = {
            TEXT("Home station   /   Repairs and fitting"),
            TEXT("Tier 1   /   Skirmishers and Raiders"),
            TEXT("Tier 2   /   Marauders and Wardens"),
            TEXT("Tier 3   /   Ravagers and Overlords"),
            TEXT(""), TEXT(""), TEXT(""),
            TEXT("Tier 4   /   Needles, Grafters and the Custodian")
        };
        const float Middle = W * .5f;
        const float Y = bNavigating ? 249.f : 180.f;
        FlightPanel(Middle-238,Y,476,87);
        Stroke({Middle-238,Y+6},{Middle-238,Y+81},Ice,3.f);
        Label(FString(UTF8_TO_TCHAR(Galaxy::locationName(Drive.Ship.map))).ToUpper(),
            Middle,Y+25,White,KeyFont,.5f);
        Label(Threat[Drive.Ship.map], Middle,Y+59,Ice,LabelFont,.5f);
    }
    // Keep the attacked lane separate from the pilot's chosen destination.
    // Retain both rows in the same column through braking, arrival and
    // manual override. Keep the centre of the barrier clear for targeting.
    const auto& Assault = Fight.assault;
    const bool bDefensePlate = Pilot->bCampaign && !Pilot->bStation && !Drive.Ship.map &&
        !Drive.Ship.rescue && !Pilot->bSaveError &&
        Assault.visible(Fight.campaign.state.step) && Assault.phase >= DorbitFlight::Assault::Phase::Warning &&
        Assault.phase <= DorbitFlight::Assault::Phase::Interval;
    if (bDefensePlate)
    {
        const float X = W * .5f - 249.f;
        const float Y = FPlatformTime::Seconds() < Pilot->SurveyUntil ? 134.f : 96.f;
        FlightPanel(X,Y,498,96);
        Stroke({X,Y+6},{X,Y+90},Orange,3.f);
        Label(DorbitFlight::Assault::headline(Assault), X+18, Y+18, Amber, KeyFont);
        Label(DorbitFlight::Assault::strengths(Assault), X+18, Y+48, White, LabelFont);
        Label(AttackLane(), X+18, Y+78, Ice, LabelFont);
    }
    if (bNavigating && !Pilot->bStation && !Pilot->bSaveError &&
        (bReentry || Deck.ShouldShow(FFlightDeck::Destination,Introduction)))
    {
        using RouteStatus = DorbitFlight::FlightAutopilot::Status;
        const TCHAR* Status = nullptr;
        switch (Drive.Navigator.status())
        {
        case RouteStatus::Planning: Status = TEXT("Planning route"); break;
        case RouteStatus::Flying: Status = TEXT("Autopilot"); break;
        case RouteStatus::Detour: Status = TEXT("Autopilot   /   Detour"); break;
        case RouteStatus::Blocked: Status = TEXT("Route blocked   /   Steer manually"); break;
        case RouteStatus::TargetLost: Status = TEXT("Destination lost"); break;
        case RouteStatus::Arrived: Status = TEXT("Arrived"); break;
        default: break;
        }
        if (Pilot->Waypoint == FFlightChart::Dynamic && Pilot->Chart.Selection.bManual)
            Status = TEXT("Manual approach required");
        if (bReentry) Status = nullptr;
        const FVector Point = bReentry ? FVector(Hazard.safe.x, Hazard.safe.y, Hazard.safe.z) : Pilot->WaypointPosition();
        const FString Range = FlightRange(FVector::Distance(Origin, Point));
        const FVector Delta = Point - Origin;
        const FVector Local = Pilot->GetActorRotation().UnrotateVector(Delta);
        const FVector2D Aim(Local.Y, -Local.Z);
        const FString Destination = bReentry ? FString(TEXT("RETURN TO SAFE SPACE")) :
            TEXT("DESTINATION   /   ") + Pilot->WaypointName(Pilot->Waypoint).ToUpper();
        float TitleWidth, TitleHeight;
        Canvas->TextSize(KeyFont, Destination, TitleWidth, TitleHeight);
        const float PanelWidth = bDefensePlate ? FMath::Max(498.f, TitleWidth + 102) : FMath::Max(404.f, TitleWidth + 36);
        const float Multiple = FMath::Min(Deck.Factor(FFlightDeck::Destination),W/(PanelWidth+24));
        TGuardValue<float> InstrumentScale(Scale,LayoutScale*Multiple);
        const float Top = Galaxy::find(GateRun.map) || Drive.Ship.rescue ? 182.f :
            FPlatformTime::Seconds() < Pilot->SurveyUntil ? 134.f : 96.f;
        const float Height = bDefensePlate ? 86.f : 120.f;
        const auto Corner = Deck.Position(FFlightDeck::Destination,
            {(W/Multiple-PanelWidth)*.5,Top+(bDefensePlate ? 98.f : 0.f)}, {PanelWidth,Height}, W/Multiple,H/Multiple);
        const float X = Corner.X, Y = Corner.Y;
        FlightPanel(X,Y,PanelWidth,Height);
        Stroke({X,Y+10},{X,Y+Height-10},bDefensePlate ? Ice : Orange,3.f);
        if (!bDefensePlate) Stroke({X+18,Y+41},{X+PanelWidth-18,Y+41},Rim,1.f);
        Label(Destination, X+(bDefensePlate ? 84 : 18),Y+(bDefensePlate ? 18 : 21),White,KeyFont);
        const FVector2D Compass(X+(bDefensePlate ? 42 : 53),Y+(bDefensePlate ? 43 : 79));
        for (const float Radius : {30.f,15.f})
        {
            Canvas->K2_DrawPolygon(nullptr, Compass*Scale, FVector2D(Radius*Scale), 40, Rim);
            Canvas->K2_DrawPolygon(nullptr, Compass*Scale, FVector2D((Radius-1)*Scale), 40, Ink);
        }
        const auto Dot = Compass + Aim.GetSafeNormal() * (Local.X < 0. ? 26. :
            FMath::Min(26., 52. * Aim.Size() / FMath::Max(1.,Delta.Size())));
        Canvas->K2_DrawPolygon(nullptr, Dot*Scale, FVector2D(5*Scale), 12, Orange);
        const TCHAR* Turn = Local.X < 0 ? TEXT("TURN AROUND") : Aim.Size() < Local.X*.07 ? TEXT("AHEAD") :
            FMath::Abs(Local.Y) > FMath::Abs(Local.Z) ? (Local.Y > 0 ? TEXT("TURN RIGHT") : TEXT("TURN LEFT")) :
            Local.Z > 0 ? TEXT("TURN UP") : TEXT("TURN DOWN");
        const float DetailX = X + (bDefensePlate ? 84.f : 102.f);
        Label(Status ? Status : Turn, DetailX,Y+(bDefensePlate ? 43 : 63),Amber,KeyFont);
        Label(FString::Printf(TEXT("%s     %+.0f m HEIGHT"), *Range, Delta.Z*.01),
            DetailX,Y+(bDefensePlate ? 68 : 94),White,KeyFont);

        Marks.Add(FMark{EMark::Route, Point, bReentry ? RadiationTint : Ice, 0.f, {}});
    }

    // Ships share a final caption pass so a pilot ID cannot cover an enemy bracket.
    TArray<FlightContactHUD::FTag, TInlineAllocator<32>> ContactTags;
    const auto FriendlyTag = [&](FVector Where, FString Name, FLinearColor Tint)
    {
        FVector Eye;
        FRotator Rotation;
        PC->GetPlayerViewPoint(Eye, Rotation);
        FVector2D Pixel, Top;
        if (!PC->ProjectWorldLocationToScreen(Where, Pixel, true) ||
            Pixel.X < 0 || Pixel.X > Canvas->SizeX || Pixel.Y < 0 || Pixel.Y > Canvas->SizeY ||
            !Pilot->ClearSight(Eye, Where)) return false;
        // Project a vertical span instead of offsetting the name in world Z.
        // At launch a fixed 3.4 m shift put a wingman's name over the enemy ahead.
        const bool bHasTop = PC->ProjectWorldLocationToScreen(Where + Rotation.RotateVector(FVector(0,0,130)), Top, true);
        const double R = bHasTop ? FMath::Clamp(FMath::Abs(Pixel.Y - Top.Y) / Scale, 15., 132.) : 20.;
        ContactTags.Add(FlightContactHUD::FTag{Pixel / Scale, R, MoveTemp(Name), FlightRange(FVector::Distance(Origin, Where)),
            FlightContactHUD::ESymbol::Pilot, Options.Tint(RoleColor::Pilot, Tint), 1, false});
        return true;
    };
    if (Pilot->Link)
    {
        Label(Pilot->Link->Status(), Right, Pilot->ShowRadar() ? 318.f : 44.f, Ice, KeyFont, 1.f);
        if (!Pilot->Link->Ready()) return;
        if (!Pilot->bStation)
        {
            const FString Metrics = Pilot->Link->Diagnostics();
            if (!Metrics.IsEmpty())
                Label(Metrics, Right, Pilot->ShowRadar() ? 344.f : 70.f, Ice, LabelFont, 1.f);
        }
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
                FriendlyTag(FVector(Remote.x, Remote.y, Remote.z), FString::Printf(TEXT("Pilot %u   %s"), Remote.id,
                    UTF8_TO_TCHAR(DorbitFlight::ShipCatalog[Remote.model].name)), Ice);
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
                        FriendlyTag(Where, TEXT("Wingman   /   AI"), Violet);
                }
                else Marks.Add(FMark{EMark::BearingOnly, Where, Violet, 60.f, {}});
            }
        }
        const float WingY = Pilot->bStation ? 44.f : 346.f;
        if (!Pilot->bStation)
            DrawRect(Ink.CopyWithNewOpacity(.63f), (Right-460)*Scale, (WingY-18)*Scale, 474*Scale, 96*Scale);
        Label(TEXT("AI WINGMAN    /    Backspace to toggle"), Right, WingY, Violet, KeyFont, 1.f);
        Label(Status, Right, WingY + 28, Wing.enabled ? White : Muted, LabelFont, 1.f);
        if (Wing.receiptTicks)
            Label(Wing.reward ? FString::Printf(TEXT("AI assist    +%d CR"), Wing.reward) :
                FString(TEXT("Bot kill alone    /    Deal damage to earn credits and loot")), Right, WingY + 58, Violet, LabelFont, 1.f);
        else if (bShown && Pilot->EscortNotice >= 5.f && Pilot->EscortNotice < 15.f &&
            !Pilot->bStation && !Drive.Ship.locked && !Drive.Ship.rescue)
            Label(TEXT("Your wingman is a bot. Join multiplayer to fly with other pilots."), Right, WingY + 58, Violet, LabelFont, 1.f);
    }
    const int32 Rounds = Pilot->Pulse ? int32(Fight.pulse[Pilot->Pulse - 1]) : Fight.rounds;
    const float InfoX = Pilot->bStation ? Left : Right;
    const float AlignInfo = Pilot->bStation ? 0.f : 1.f;
    if (!Pilot->bStation && !Pilot->bTrial)
        DrawRect(Ink.CopyWithNewOpacity(.63f), (Right-460)*Scale, Layout.RightRow(bGauge ? 541 : 513)*Scale, 474*Scale,
            (Layout.RightRow(635) - Layout.RightRow(bGauge ? 541 : 513))*Scale);
    if (!bGauge)
        Label(FString::Printf(TEXT("%s     Hull %.0f / %.0f     Shield %.0f     Rounds %d"),
            UTF8_TO_TCHAR(ActiveHull.name), Fight.pilotHull, MaximumHull, Fight.pilotShield, Rounds),
            InfoX, Pilot->bStation ? 44.f : Layout.RightRow(532), White, KeyFont, AlignInfo);
    const float CueX = Left + 534.f;
    const double Now = FPlatformTime::Seconds();
    if (Now < Combat.DamageUntil)
    {
        const FLinearColor Hit = Combat.bHullHit ? FLinearColor(1.f,.17f,.06f) : Ice;
        FlightPanel(CueX, 30, 130, 28);
        DrawRect(Hit, CueX * Scale, 30 * Scale, 4 * Scale, 28 * Scale);
        Label(Combat.bHullHit ? TEXT("HULL HIT") : TEXT("SHIELD HIT"), CueX + 13, 44, Hit, KeyFont);
    }
    Label(FString::Printf(TEXT("%u CR     Cargo %d / %u     Lasers %d"), Fight.credits, Fight.cargo,
        DorbitFlight::shipHold(Fight), Fight.lasers), InfoX, Pilot->bStation ? 72.f : Layout.RightRow(560), Ice, LabelFont, AlignInfo);
    if (Fight.cargo > int32(DorbitFlight::shipHold(Fight)))
        Label(TEXT("Over capacity    /    Sell cargo to resume pickups"), Pilot->bStation ? Left+470 : bLargeHUD ? W * .5f : Right,
            Pilot->bStation ? 72.f : bLargeHUD ? 168.f : 740.f, Amber, KeyFont, bLargeHUD ? .5f : AlignInfo);
    else if (Now < Combat.CargoUntil)
    {
        FlightPanel(CueX, 60, 130, 26);
        Label(FString::Printf(TEXT("+%d cargo"), Combat.CargoGain), CueX + 13, 73, Ice, KeyFont);
    }
    if (Pilot->bSaveError)
    {
        Label(TEXT("Guest save unavailable   /   Flight paused"), W * .5f, 130, Amber, KeyFont, .5f);
        return;
    }
    if (!Pilot->bTrial || Pilot->Link)
    {
        const bool bAway = Drive.Ship.map || (Drive.Ship.position() - DorbitFlight::Outpost01).squared() >
            DorbitFlight::OutpostRadius * DorbitFlight::OutpostRadius;
        // B closes the journal. Keep the active repair status, but leave
        // routine docking and service hints to the flight and service HUD.
        const bool bReading = Pilot->bStation && Pilot->Panel == EServicePanel::Journal;
        const FString RepairKey = Pilot->bStation ? FString(TEXT("R")) : FlightHint(EKeys::R);
        if (bReading && Fight.repairing)
            Label(Fight.kit.automatic() ? TEXT("Watchdog repairing hull") :
                TEXT("Mender repairing hull   /   ") + RepairKey + TEXT(" to stop outside Outpost 01"), Left, 102, White, KeyFont);
        else if (!bReading && (Introduction >= DorbitFlight::Campaign::index("beacon_parts") || Fight.repairing))
            Label(Drive.Ship.docked ? TEXT("Docked   /   Enter to launch   /   B for services") :
            bAway && Fight.repairing ? (Fight.kit.automatic() ? TEXT("Watchdog repairing hull   /   B for services") :
                TEXT("Mender repairing hull   /   ") + RepairKey + TEXT(" to stop outside Outpost 01")) :
            bAway && Fight.kit.model && Fight.pilotHull >= MaximumHull ? TEXT("Hull full   /   B for services") :
            bAway && Fight.kit.model && Drive.Ship.locked ? TEXT("Mender waiting for combat to end   /   B for services") :
            bAway ? (Fight.kit.model ? RepairKey + TEXT(" for Mender   /   B for services") : TEXT("B for services   /   Return to Outpost 01 for repairs")) :
            FString::Printf(TEXT("Enter to dock   /   B for services   /   %s repair %u CR"), *RepairKey,
                DorbitFlight::repairCost(Fight.pilotHull, Fight.credits, MaximumHull)), InfoX,
                Pilot->bStation ? 102.f : Base - (bLargeHUD ? 151 : 166), Pilot->bStation ? White : Amber, KeyFont, AlignInfo);
        if (!bDefensePlate && Assault.visible(Fight.campaign.state.step))
        {
            Label(DorbitFlight::Assault::headline(Assault), InfoX, Pilot->bStation ? 130.f : Layout.RightRow(444), Amber, KeyFont, AlignInfo);
            if (!Pilot->bStation && !Drive.Ship.map && Assault.phase <= DorbitFlight::Assault::Phase::Interval)
            {
                Label(DorbitFlight::Assault::strengths(Assault), Right, Layout.RightRow(472), White, LabelFont, 1.f);
                Label(Assault.jam ? FString::Printf(TEXT("Alt+%s then %s    /    Hold within 70 m at 15 m/s or less for 6 s"),
                    *Deck.Caption(EKeys::N), *FlightHint(EKeys::P)) :
                    AttackLane(), Right, Layout.RightRow(500), Ice, LabelFont, 1.f);
            }
        }
        static const TCHAR* const Tiers[] = {TEXT("I"), TEXT("II"), TEXT("III"), TEXT("IV")};
        const TCHAR* const RookName = Pilot->Rook == 4 ? TEXT("S") : TEXT("H");
        const auto Loaded = Fight.launcherType == Pilot->Rook ? Fight.loaded : 0u;
        const auto Available = Fight.rockets[Pilot->Rook] - FMath::Min(Loaded, Fight.rockets[Pilot->Rook]);
        const auto Inventory = Pilot->bStation ? DorbitFlight::ownerProfile(Fight) : DorbitFlight::StationProfile{};
        DorbitFlight::ShipStock StoredGear;
        if (Pilot->bStation) StoredGear.load(Inventory);
        const auto DrawController = [&](uint32 Extra, float X, float Y)
        {
            const auto Index = StoredGear.selectController(Extra, Pilot->StoredController);
            if (Index == DorbitFlight::Utilities::NoCopy) return;
            const auto& Copy = DorbitFlight::Utilities::Controllers[Index];
            Label(FString::Printf(TEXT("To fit    %s    x %u    /    Home or pad X    Next stored copy"),
                UTF8_TO_TCHAR(Copy.name), StoredGear.controllers[Index]), X, Y, Amber, LabelFont);
        };
        const auto DrawOrder = [&](uint32 Price, float AtY)
        {
            if (!Price)
            {
                Label(TEXT("Unavailable for purchase"), Left, AtY, Amber, LabelFont);
                return;
            }
            const auto Bill = DorbitFlight::Equipment::quote(Price, Pilot->EquipmentQuantity, Fight.credits);
            Label(FString::Printf(TEXT("Buy %u    /    %u CR total    /    %u CR %s"),
                Pilot->EquipmentQuantity, Bill.total, Bill.shortfall ? Bill.shortfall : Bill.remaining,
                Bill.shortfall ? TEXT("short") : TEXT("left")), Left, AtY, Bill.affordable() ? White : Amber, LabelFont);
            Label(Pad.bActive ? TEXT("RS horizontal  1    vertical  10    /    R3  Reset    Y  Max") :
                TEXT("- / +  Quantity    Shift  10    /    Home  Reset    End  Max"), Left + 600.f, AtY, Ice, KeyFont);
        };
        namespace Hunts = DorbitFlight::Hunts;
        const auto* ActiveGate = Galaxy::find(GateRun.map);
        if (Pilot->bStation && Pilot->Panel == EServicePanel::Engineering)
        {
            FlightPanel(Left - 18, 142, 1360, 642);
            Pilot->DisplayedUpgrade = DorbitFlight::Engineering::quote(Inventory,Pilot->Workshop,Fight.life);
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
            FlightPanel(X - 18, Y - 24, 1120, 350);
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
            static constexpr const TCHAR* Briefings[] = {
                TEXT("Dr. Imani Sato    /    Track the signal on M2. Recover the gate segments from patrol wrecks."),
                TEXT("Chief Engineer Tomas Brell    /    The siege manifest points to M3. Bring back heavy gate segments."),
                TEXT("Commander Rhea Vance    /    We decoded the M4 relay. Intercept the patrols and recover their cores.")
            };
            Label(Briefings[Index], X, Y + 216, White, LabelFont);
            Label(TEXT("Active operation    /    Help kill a patrol on that map to guarantee a matching part in its loot."),
                X, Y + 241, Muted, LabelFont);
            Label(TEXT("Amber diamond    /    Fly within 12 m. Parts fit even with a full hold, up to 999 per gate."),
                X, Y + 266, Muted, LabelFont);
            FString Guide;
            if (bExitSealed) Guide = TEXT("Exit sealed    /    Clear the wave first");
            else if (Arena) Guide = FString::Printf(TEXT("3    Mark exit to M1    /    %s to approach    /    %s within 50 m"),
                *FlightHint(EKeys::P), *FlightHint(EKeys::J));
            else if (ActiveGate && !GateRun.openMap()) Guide = TEXT("Victory    /    Wait for the arena to close");
            else if (ActiveGate && !GateRun.lives) Guide = TEXT("No lives left    /    Your crew can finish the run");
            else if (ActiveGate)
                Guide = FString::Printf(TEXT("3    %s %s on M1    /    %s to approach    /    %s within 50 m"),
                    Drive.Ship.docked ? TEXT("Launch and mark") : TEXT("Mark"), UTF8_TO_TCHAR(ActiveGate->name),
                    *FlightHint(EKeys::P), *FlightHint(EKeys::J));
            else if (Fight.drops.closed == Galaxy::DropView::Exhausted)
                Guide = TEXT("Last gate lost    /    All entrants ran out of lives. Assemble a new gate to try again.");
            else if (Fight.drops.closed == Galaxy::DropView::Abandoned)
                Guide = TEXT("Last gate closed    /    Arena empty for two minutes. Assemble a new gate to try again.");
            else Guide = TEXT("Gates open on M1 and close after two empty minutes. Spent parts are lost.");
            Label(Guide, X, Y + 294, Ice, KeyFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Hunts)
        {
            const int32 Selected = Pilot->HuntBoard.selected;
            const int32 Active = Hunts::count(Fight);
            FlightPanel(Left - 18, 142, 1050, 625);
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
            FlightPanel(X - 18, Y - 24, 1330, 300);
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
            FlightPanel(X-18,448,1330,361);
            if (Pilot->ViewerImage && Pilot->ViewerModel == Selected)
                DrawTexture(Pilot->ViewerImage.Get(),X*Scale,472*Scale,570*Scale,300*Scale,
                    0,0,1,1,FLinearColor::White,BLEND_Opaque);
            Label(Pilot->Menu.Pad.bActive ? TEXT("RS    Rotate and zoom     Y    Reset") :
                TEXT("Drag to rotate    /    Wheel to zoom    /    End to reset"),X,790,Ice,LabelFont);
            const auto Active = DorbitFlight::Comparison::hull(Inventory,Fight.yard.active);
            const auto Preview = DorbitFlight::Comparison::hull(Inventory,Selected);
            Label(FString::Printf(TEXT("%s to %s    /    Permanent fittings without boosts"),
                UTF8_TO_TCHAR(ActiveHull.name),UTF8_TO_TCHAR(Spec.name)),Detail,475,Ice,KeyFont);
            DorbitFlight::Comparison::DrawStats(Active,Preview,Detail,509,LabelFont,KeyFont,Label);
            Label(FString::Printf(TEXT("Hull on switch    %.0f / %.0f    /    %u CR available"),
                FMath::Min(double(Fight.pilotHull),Preview.hull),Preview.hull,Fight.credits),Detail,758,White,LabelFont);
            if (!bOwned)
                Label(FString::Printf(TEXT("%u CR %s"),Fight.credits < Spec.price ? Spec.price-Fight.credits : Fight.credits-Spec.price,
                    Fight.credits < Spec.price ? TEXT("short") : TEXT("after purchase")),Detail,786,
                    Fight.credits < Spec.price ? Amber : Ice,KeyFont);
            Label(TEXT("1  Buy empty hull    /    2  Switch at Outpost 01    /    Switching keeps hull points up to capacity and unloads rockets"),
                X, Y + 218, Ice, KeyFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Boosts)
        {
            const float X = Left, Y = 166.f;
            const uint32 Selected = BoostResources[Pilot->BoostIndex], Amount = Pilot->BoostAmount;
            const bool bEnough = Amount <= Fight.hold[Selected];
            static const TCHAR* const Groups[] = {TEXT("Lasers"), TEXT("Rockets"), TEXT("Shields"), TEXT("Engines")};
            FlightPanel(X - 18, Y - 24, 1280, 310);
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
                const uint64 Total = (bReplace ? 0u : Current.remaining) + uint64(Amount) * DorbitFlight::boostUnits(I);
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
                        bReplace ? TEXT("Shift + key to replace") : TEXT("Apply"), Percent, uint32(Total), Unit),
                        X + 640, Row, bReplace ? Amber : bEnough ? Ice : Muted, LabelFont);
            }
            Label(TEXT("Replacement discards the old reserve. Timers run while online, including at the station."),
                X, Y + 224, Amber, LabelFont);
            if (bEnough)
                Label(FString::Printf(TEXT("After applying one boost    /    %u %s left in hold"),
                    Fight.hold[Selected] - Amount, UTF8_TO_TCHAR(DorbitFlight::FoundryResourceNames[Selected])),
                    X, Y + 253, Ice, LabelFont);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Cargo)
        {
            const float X = Left, Y = 166.f;
            const uint32 Selected = Pilot->CargoIndex, Amount = Pilot->CargoAmount;
            const uint32 Held = Fight.hold[Selected], Price = DorbitFlight::SalePrices[Selected];
            const auto Recipe = DorbitFlight::shipRecipe(Selected);
            const DorbitFlight::RefiningPlan Plan(Fight.hold, Selected, Amount);
            FlightPanel(X - 18, Y - 24, 1200, 302);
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
            FlightPanel(X - 18, Y - 24, 1200, 302);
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
            Label(FString::Printf(TEXT("Transport %s%s    /    %u units    /    %u s trip    /    To %s in %u s"),
                bPower ? TEXT("online") : TEXT("offline"), Fight.premium ? TEXT(" (Premium)") : TEXT(""),
                Units, Units ? DorbitFlight::Shipment::duration(Units, Fight.premium != 0) : 0u,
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
            FlightPanel(X - 18, Y - 24, 1320, 332);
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
            Label(TEXT("1  Buy    /    2  Fit highest level    /    3  Store    /    0  Engineering and individual copies"), X, Y + 235, Ice, KeyFont);
            DrawOrder(Catalog[Pilot->LaserIndex].price, Y + 269);
            FlightPanel(X-18,530,1330,270);
            DorbitFlight::Comparison::DrawProposal(Inventory,true,Pilot->LaserIndex,Pilot->LaserSlot,
                Pilot->EquipmentQuantity,X,LabelFont,KeyFont,Label);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Generators)
        {
            const auto Fit = DorbitFlight::shipLoadout(Inventory, Fight.yard.active);
            const auto Stats = Fight.boosts.stats(DorbitFlight::shipStats(Inventory).generators);
            const auto& Catalog = DorbitFlight::GeneratorCatalog;
            const float X = Left, Y = 166.f;
            FlightPanel(X - 18, Y - 24, 1470, 366);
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
            Label(TEXT("1  Buy    /    2  Fit highest level    /    3  Store    /    0  Engineering and individual copies"), X, Y + 275, Ice, KeyFont);
            DrawOrder(Item.price, Y + 305);
            FlightPanel(X-18,530,1330,270);
            DorbitFlight::Comparison::DrawProposal(Inventory,false,Pilot->GeneratorIndex,Pilot->SlotIndex,
                Pilot->EquipmentQuantity,X,LabelFont,KeyFont,Label);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Extras && Pilot->bUtilities)
        {
            namespace U = DorbitFlight::Utilities;
            const auto& Fit = Fight.utilities.hulls[Fight.yard.active];
            const float X = Left, Y = 166.f;
            FlightPanel(X - 18, Y - 24, 1160, 382);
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
            const auto Added = U::count(Fit.expanded);
            const TCHAR* Storage = Added == 0 ? TEXT("New controllers start off. Select a fitted controller and press 4 to enable it.") :
                Added == 1 ? TEXT("Storing Junction also moves the item in its extra slot to storage.") :
                TEXT("Storing Junction also moves both items in its extra slots to storage.");
            Label(Storage, X, Y + 234, White, LabelFont);
            Label(FString::Printf(TEXT("Quartermaster    /    5  Cycle Pulse %s    /    Below 1,000 buy 10,000 for %u CR"),
                Tiers[Fit.pulse], U::refillPrice(Fit.pulse)), X, Y + 261, White, LabelFont);
            Label(TEXT("Regulator spends one strongest ore per empty boost, shields before engines."),
                X, Y + 288, White, LabelFont);
            if (Pilot->UtilityIndex >= 2) DrawController(Pilot->UtilityIndex + 3, X, Y + 319);
        }
        else if (Pilot->bStation && Pilot->Panel == EServicePanel::Extras)
        {
            const auto& Kit = Fight.kit;
            const float X = Left, Y = 166.f;
            FlightPanel(X - 18, Y - 24, 1160, 310);
            DrawController(2, X, Y + 244);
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
            Label(FlightHint(EKeys::R) + TEXT(" in flight beyond 120 m starts or stops repair. Firing and damage interrupt it."), X, Y + 178, White, LabelFont);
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
            FlightPanel(X - 18, Y - 24, 1250, 276);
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
            FlightPanel(X - 18, Y - 24, 1380, 268);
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
            FlightPanel(X - 18, Y - 24, 1570, 268);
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
            FlightPanel(X - 18, Y - 24, 1330, 276);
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
            FlightPanel(X - 18, Y - 24, 730, 310);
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
            FlightPanel(X - 18, Y - 24, 520, 348);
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
            Label(FString::Printf(TEXT("%s  Pulse %s  %d    /    %s  Kite %s  %u    /    %s  Rook %s  %u    %u/%u%s"),
                *KeyText(EKeys::T), Tiers[Pilot->Pulse], Rounds, *KeyText(EKeys::F), Tiers[Pilot->Kite],
                Fight.rockets[Pilot->Kite], *KeyText(EKeys::G), RookName, Available, Loaded,
                Fight.capacity, Fight.loading ? TEXT(" loading") : TEXT("")), Right, Layout.RightRow(588), White, LabelFont, 1.f);
            Label(FString::Printf(TEXT("%s and %s cycle rockets    %s unloads    /    Kite %.1f s     Rook %.1f s"),
                *KeyText(EKeys::K), *KeyText(EKeys::O), *KeyText(EKeys::U),
                Fight.singleCooldown / 60., Fight.launcherCooldown / 60.), Right, Layout.RightRow(616), Muted, LabelFont, 1.f);
            const auto& Reserves = Fight.boosts.groups;
            if (Reserves[DorbitFlight::LaserBoost].remaining || Reserves[DorbitFlight::RocketBoost].remaining ||
                Reserves[DorbitFlight::ShieldBoost].remaining || Reserves[DorbitFlight::EngineBoost].remaining)
                Label(FString::Printf(TEXT("Boosts    Lasers %u    Rockets %u    Shield %u s    Engines %u s"),
                    Reserves[DorbitFlight::LaserBoost].remaining, Reserves[DorbitFlight::RocketBoost].remaining,
                    Reserves[DorbitFlight::ShieldBoost].remaining, Reserves[DorbitFlight::EngineBoost].remaining),
                    Right, Layout.RightRow(700), Ice, LabelFont, 1.f);
            if (Fight.hits || Fight.missed)
                Label(FString::Printf(TEXT("Rocket hits %u    /    Missed or lost %u"), Fight.hits, Fight.missed),
                    Right, Layout.RightRow(672), Muted, LabelFont, 1.f);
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
                case RocketResult::Returning: Status = TEXT("Contact returning   /   Select another target"); break;
                case RocketResult::Protection: Status = TEXT("Leave the protected area"); break;
                case RocketResult::Range: Status = TEXT("Target out of range"); break;
                case RocketResult::SingleCooldown:
                case RocketResult::LauncherCooldown: Status = TEXT("Weapon cooling down"); break;
                case RocketResult::NoSingleAmmo:
                case RocketResult::NoLauncherAmmo: Status = TEXT("No ammunition"); break;
                default: break;
                }
                Label(Status, Right, Layout.RightRow(644), Amber, KeyFont, 1.f);
            }
        }
        if (!Pilot->bStation && ActiveGate)
        {
            const bool bVictory = GateRun.phase == Galaxy::Phase::Victory;
            const bool bFighting = GateRun.phase == Galaxy::Phase::Fighting;
            const uint32 Seconds = (GateRun.ticks + 59) / 60;
            FString Stage;
            if (bVictory) Stage = FString::Printf(TEXT("Victory    /    Closing in %u s"), Seconds);
            else if (!GateRun.pilots) Stage = GateRun.lives ? TEXT("Paused    /    Enter on M1") : TEXT("Paused");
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
            const auto Gold = Options.Tint(RoleColor::Goal, FLinearColor(1.f, .79f, .22f));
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
            const auto FlightKey = [&](FKey Key)
            {
                const FString Text = Pad.bActive ? KeyText(Key) : Deck.Caption(Key);
                return std::string(TCHAR_TO_UTF8(*Text));
            };
            const auto Guide = Current ? Story::instructions(*Current, int32(Drive.Ship.map),
                {FlightKey(EKeys::W), FlightKey(EKeys::A), FlightKey(EKeys::D), FlightKey(EKeys::SpaceBar),
                    FlightKey(EKeys::RightMouseButton), FlightKey(EKeys::LeftShift), FlightKey(EKeys::Tab),
                    FlightKey(EKeys::P), FlightKey(EKeys::J), std::string(TCHAR_TO_UTF8(*RelayKey())),
                    FlightKey(EKeys::M), Pad.bActive}) : std::string();
            namespace Side = DorbitFlight::RollCall;
            const auto& Jobs = Fight.jobs.state;
            const auto Info = Side::instruments(Fight.jobs, Drive.Ship, FlightKey(EKeys::J), FlightKey(EKeys::LeftShift));
            if (Pilot->bStation && Pilot->Panel == EServicePanel::RollCall)
            {
                FlightPanel(Left - 18, 142, 1400, 658);
                Side::DrawBoard(Jobs, Pilot->JobBoard, Left, LabelFont, KeyFont, Label, Lines);
            }
            else if (Pilot->bStation && Pilot->Panel == EServicePanel::Journal)
            {
                const int32 Entry = FMath::Clamp(Pilot->JournalPage, 0, FMath::Min(int32(State.step), Story::Count - 1));
                const bool bActive = Entry == State.step && Current;
                const auto& Mission = Story::Steps[Entry];
                const auto& Chapter = Story::Chapters[Story::chapter(Entry)];
                const float X = Left, Y = 166.f;
                FlightPanel(X - 18, Y - 24, 778, 658);
                Label(TEXT("CAMPAIGN    /    Up and Down for radio log    /    End for latest    /    L to close"),
                    X, Y, Ice, KeyFont);
                Label(FString::Printf(TEXT("%s    /    %s    /    %02d of 64"),
                    UTF8_TO_TCHAR(Chapter.label), UTF8_TO_TCHAR(Chapter.title), Entry + 1), X, Y + 40, Muted, LabelFont);
                Label(FString::Printf(TEXT("%s    /    %s"), UTF8_TO_TCHAR(Mission.title),
                    UTF8_TO_TCHAR(Mission.contact.name)), X, Y + 72, Gold, KeyFont);
#if !UE_BUILD_SHIPPING
                if (Pilot->CockpitCheck)
                {
                    Pilot->CockpitCheck->Journal = Entry;
                    Pilot->CockpitCheck->bActivePage = bActive;
                }
#endif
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
#if !UE_BUILD_SHIPPING
                    if (Pilot->CockpitCheck && State.complete() && Entry == Story::Count - 1)
                        Pilot->CockpitCheck->EndingText = UTF8_TO_TCHAR(Debrief.c_str());
#endif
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
                FlightPanel(Board - 18, Y - 24, 584, 658);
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
                    Label(FString::Printf(TEXT("Local survey    /    Alt+%s select    /    %s plot in flight"),
                        *Deck.Caption(EKeys::N), *FlightHint(EKeys::P)), Board, Y + 250, Ice, KeyFont);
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
                        Label(FString::Printf(TEXT("Lost memory    /    Alt+%s select search area    /    %s plot in flight"),
                            *Deck.Caption(EKeys::N), *FlightHint(EKeys::P)), Board, Y + 474, Gold, KeyFont);
                        Lines(UTF8_TO_TCHAR(Memory.hint), Board, Y + 508, 540, White);
                        Label(TEXT("Pass within 20 m of the gold fragments."), Board, Y + 590, Muted, LabelFont);
                    }
                    else
                    {
                        Lines(TEXT("Hold within 42 m for 3 seconds to scan. Two archives reveal a memory search area. Survey four signals for repeat circuits at an online facility."), Board, Y + 482, 540, Muted);
                        Label(FString::Printf(TEXT("In flight    /    %s to jump within 65 m of either online endpoint"), *RelayKey()), Board, Y + 596, Ice, LabelFont);
                    }
                }
            }
            else if (!Pilot->bStation && Jobs.tracked >= 0 && !Deck.Hidden[FFlightDeck::Objective])
            {
                const float Multiple = Deck.Factor(FFlightDeck::Objective);
                TGuardValue<float> InstrumentScale(Scale,LayoutScale*Multiple);
                const auto Corner = Deck.Position(FFlightDeck::Objective, {Left-20,26}, {520,370}, W/Multiple,H/Multiple);
                TGuardValue<float> Shift(PanelShift,float(Corner.Y-26));
                const float X = Corner.X+20;
                FlightPanel(X - 16, 78, 508, 284);
                const bool bPlotting = Drive.Destination == JobDestination && Drive.Navigator.enabled();
                Side::DrawGuide(Fight.jobs, Info, Drive.Ship, X, bPlotting, LastRescuePulse, KeyFont, Label, Lines, Meter);
                if (Drive.Destination == JobDestination &&
                    Drive.Navigator.status() == DorbitFlight::FlightAutopilot::Status::Blocked)
                    Label(TEXT("Route blocked    /    Steer clear and try again"), X, 378, Amber, KeyFont);
            }
            else if (!Pilot->bStation && !Deck.Hidden[FFlightDeck::Objective])
            {
                const float Multiple = Deck.Factor(FFlightDeck::Objective);
                TGuardValue<float> InstrumentScale(Scale,LayoutScale*Multiple);
                const auto Corner = Deck.Position(FFlightDeck::Objective, {Left-20,26}, {520,370}, W/Multiple,H/Multiple);
                TGuardValue<float> Shift(PanelShift,float(Corner.Y-26));
                const float X = Corner.X+20;
                DrawRect(Ink.CopyWithNewOpacity(.64f), (X-20)*Scale, (26+PanelShift)*Scale, 506*Scale, 214*Scale);
                // Keep contact cards out of gaps between the objective and its route.
                Labels.Emplace(Corner * Multiple - FVector2D(3.), (Corner + FVector2D(506, 214)) * Multiple + FVector2D(3.));
                for (float SideSign : {-1.f,1.f})
                {
                    Stroke({X,49}, {X+SideSign*13,41}, Orange, 4.f);
                    Stroke({X,56}, {X+SideSign*8,50}, Orange, 3.f);
                }
                Stroke({X+22,63}, {X+28,38}, Orange, 2.f);
                Label(bDefensePlate ? TEXT("C A M P A I G N") : TEXT("O B J E C T I V E"), X+36, 50, White, KeyFont);
                Stroke({X+22,68}, {X+453,68}, Rim, 1.f);
                Stroke({X+453,68}, {X+466,60}, Rim, 1.f);
                Label(TEXT("PgUp    /    Roll Call"), X+466, 50, Side::Tint, KeyFont, 1.f);
                Label(Current ? FString::Printf(TEXT("L    /    %02d of 64    /    %s"), int32(State.step) + 1,
                    UTF8_TO_TCHAR(Current->title)) : FString(TEXT("L    /    Campaign complete    /    Radio log")),
                    X, 103, Gold, KeyFont);
#if !UE_BUILD_SHIPPING
                if (Pilot->CockpitCheck) Pilot->CockpitCheck->Objective = State.step;
#endif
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
#if !UE_BUILD_SHIPPING
                        if (Pilot->CockpitCheck) Pilot->CockpitCheck->Meter = Channel;
#endif
                    }
                    else if (Goal.name)
                    {
                        const auto Range = FlightRange(FMath::Sqrt((Goal.position - Drive.Ship.position()).squared()));
                        const TCHAR* Route = Drive.Destination == StoryDestination && Drive.Navigator.enabled() ?
                            (Pad.bActive ? TEXT("    /    Start then L3 cancel") : TEXT("    /    Z cancel")) :
                            Goal.plot && !Drive.Ship.docked && State.step != Story::index("survey_run") ?
                            (Pad.bActive ? TEXT("    /    Start then L3 plot") : TEXT("    /    Z plot")) : TEXT("");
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
                }
            }
            // World markers remain independent of the objective card.
            if (!Pilot->bStation && Jobs.tracked < 0 && Current && Goal.name && !Drive.Ship.docked && !Fight.rescue)
            {
                const auto Mark = [&](DorbitFlight::Vector V, const TCHAR* Text, float Offset)
                {
                    Marks.Add(FMark{EMark::Goal, {V.x, V.y, V.z}, Gold, Offset, Text});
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
            if (!Pilot->bStation)
            {
                if (!Drive.Ship.docked && !Fight.rescue)
                {
                    // Reserve the radio and target panels before placing off-screen job arrows.
                    const auto QueueBearing = [&](const FVector& Point, FLinearColor Tint, float Inset)
                    {
                        Marks.Add(FMark{EMark::BearingOnly, Point, Tint, Inset, {}});
                    };
                    Side::DrawSites(Jobs, Info, Drive.Ship, *PC, Scale, W, H, KeyFont, Label, Stroke, QueueBearing);
                }
                if (Fight.campaign.intercept)
                {
                    const auto& Alert = Story::Steps[Fight.campaign.intercept - 1];
                    FlightPanel(Left - 16, Layout.CommsTop(), 602, 142);
                    Label(FString::Printf(TEXT("INTERCEPT    /    %s to lock    %s to fire"), *FlightHint(EKeys::Tab),
                        *KeyText(EKeys::SpaceBar)), Left, Layout.CommsTop() + 26, Amber, KeyFont);
                    const auto* Warning = Alert.site.intercept ? Alert.site.warning : "Scout inbound. Follow the gold bearing.";
                    Lines(UTF8_TO_TCHAR(Warning), Left, Layout.CommsTop() + 60, 564, White);
                }
                else if (const auto* Caption = Pilot->Radio.Caption(); Caption && !Drive.Ship.docked && !Fight.rescue)
                {
                    const float LineStep = 24.f * MessageScale;
                    const float TextWidth = Layout.CommsWidth(MessageScale);
                    const auto& Rows = Wrap(Caption->Text, TextWidth / MessageScale);
                    constexpr int32 PageSize = FFlightRadio::PageRows;
                    const int32 Count = FMath::Min(PageSize, Rows.Num() - Caption->First);
                    const float Top = Layout.CommsTop(MessageScale);
                    FlightPanel(Left - 16, Top, TextWidth + 38, 56 + Count * LineStep);
                    FString Title = TEXT("RADIO");
                    if (Rows.Num() > PageSize)
                        Title += FString::Printf(TEXT("    /    %d of %d"), Caption->First / PageSize + 1,
                            (Rows.Num() + PageSize - 1) / PageSize);
                    if (!Pad.bActive) Title += TEXT("    /    L for log");
                    Label(Title, Left, Top + 24, Gold, KeyFont);
                    for (int32 I = 0; I < Count; ++I)
                        Label(Rows[Caption->First + I], Left, Top + 54 + I * LineStep, White, LabelFont, 0.f, true);
                    Pilot->Radio.ReadPage(Rows.Num(), GetWorld()->GetDeltaSeconds());
                }
            }
        }
        const bool bJournal = Pilot->bStation &&
            (Pilot->Panel == EServicePanel::Journal || Pilot->Panel == EServicePanel::RollCall ||
             Pilot->Panel == EServicePanel::Hunts);
        const bool bComparison = Pilot->bStation && (Pilot->Panel == EServicePanel::Engineering ||
            Pilot->Panel == EServicePanel::Shipyard || Pilot->Panel == EServicePanel::Lasers ||
            Pilot->Panel == EServicePanel::Generators);
        if (!bJournal && !bComparison)
        {
            float Row = Pilot->bStation ? 538.f : Layout.HuntRow();
            for (const auto& Offer : Hunts::Offers)
                if (const auto* Run = Hunts::find(Fight, Offer.species))
                {
                    Label(FString::Printf(TEXT("%.2s    %s    %u / %u    +%u CR    +%u RP%s"),
                        UTF8_TO_TCHAR(DorbitFlight::SectorRoutes::find(Offer.map)->name), UTF8_TO_TCHAR(Offer.target().model),
                        Run->progress, Run->required, Run->reward, Run->research, Run->ready() ? TEXT("    Wallet full") : TEXT("")),
                        bLargeHUD ? W * .5f : Left, Row, Run->ready() ? Amber : Ice, LabelFont, bLargeHUD ? .5f : 0.f);
                    Row += 23.f;
                }
        }
        if (FPlatformTime::Seconds() < Pilot->PayoutUntil)
            Label(Pilot->HuntReceipt, bLargeHUD ? W * .5f : Left, bJournal || bComparison ? 890.f : Pilot->bStation ? 612.f : bLargeHUD ? H - 38.f : 670.f, Ice, KeyFont, bLargeHUD ? .5f : 0.f);
        if (FPlatformTime::Seconds() < Pilot->DeliveryUntil)
            Label(FString::Printf(TEXT("Foundry delivery to %s    +%u"),
                UTF8_TO_TCHAR(DorbitFlight::ShipCatalog[Pilot->DeliveryModel].name), Pilot->DeliveredUnits),
                bLargeHUD ? W * .5f : Left, bJournal || bComparison ? 916.f : Pilot->bStation ? 640.f : bLargeHUD ? H - 15.f : 698.f, Ice, KeyFont, bLargeHUD ? .5f : 0.f);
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
            Label(Pilot->Action ? TEXT("Sending request") : Message, bLargeHUD ? W * .5f : Left,
                bJournal || bComparison ? 838.f : Pilot->bStation ? 516.f : bLargeHUD ? H - 342.f : 730.f, Amber, KeyFont, bLargeHUD ? .5f : 0.f, true);
        }
    }
    if (Fight.rescue)
        Label(FString::Printf(TEXT("Rescue in %d s"), (Fight.rescue + 59) / 60), W * .5f, 130, Amber, KeyFont, .5f, true);
    if (Pilot->bStation)
    {
        DrawServicePointer(*Pilot, Scale);
        return;
    }
    if (Drive.Ship.docked || !Combat.bAnchored) return;
    const auto& Focus = Fight.contacts[Combat.Focus - 1];
    if (!Pilot->bStation && GetWorld()->GetTimeSeconds() < Combat.RocketReportUntil)
    {
        // This is a salvo total. Reserve a steady position before placing
        // contact labels so the receipt cannot follow a surviving target.
        const float Y = H - (Pilot->FirstFlight.Showing ? 316.f : 258.f);
        FlightPanel(W*.5f-172, Y-16, 344, 32);
        Label(FString::Printf(TEXT("ROCKETS    /    %u HIT    %u MISSED OR LOST"),
            Combat.RocketHits, Combat.RocketLosses), W*.5f, Y, Ice, KeyFont, .5f);
    }
    if (!Pilot->bStation && !Fight.rescue && !Deck.Hidden[FFlightDeck::Reticle])
    {
        const FVector2D Sight(W*.5, H*.5);
        const float Multiple = Deck.Factor(FFlightDeck::Reticle);
        for (const FVector2D& Axis : {FVector2D(0,1), FVector2D(1,0), FVector2D(0,-1), FVector2D(-1,0)})
        {
            Stroke(Sight + Axis*(5.*Multiple), Sight + Axis*(15.*Multiple), Ink, 4.f*Multiple);
            Stroke(Sight + Axis*(6.*Multiple), Sight + Axis*(14.*Multiple), White, 1.5f*Multiple);
        }
        Labels.Emplace(Sight - FVector2D(16.*Multiple), Sight + FVector2D(16.*Multiple));
    }
    // The speed gauge and target readout also use lines and meters.
    const bool bShowTarget = Deck.ShouldShow(FFlightDeck::Target,Introduction,Combat.Selected != 0);
    const float TargetScale = Deck.Factor(FFlightDeck::Target);
    const FFlightLayout TargetLayout{W/TargetScale, H/TargetScale, Left, bLargeHUD};
    const auto TargetPanel = Deck.Position(FFlightDeck::Target, {W/TargetScale-414,TargetLayout.TargetBase()-125},
        {368,137}, W/TargetScale,H/TargetScale);
    const float TargetRight = TargetPanel.X + 360, TargetBase = TargetPanel.Y + 125;
    if (bShowTarget) Labels.Emplace(TargetPanel*TargetScale, (TargetPanel+FVector2D(368,137))*TargetScale);
    const auto Clear = [&](FVector2D At, FVector2D Half)
    {
        return FlightContactHUD::Clear(At, Half, Labels);
    };
    for (const auto& Mark : Marks)
    {
        if (Pilot->bStation) break;
        FVector2D Pixel;
        if (Mark.Kind == EMark::BearingOnly || !PC->ProjectWorldLocationToScreen(Mark.Point, Pixel, true) ||
            Pixel.X < 28 * Scale || Pixel.X > (W - 28) * Scale ||
            Pixel.Y < 68 * Scale || Pixel.Y > (H - 190) * Scale)
        {
            Bearing(Mark.Point, Mark.Tint, Mark.Inset);
            continue;
        }
        const FVector2D At = Pixel / Scale;
        const bool bRoute = Mark.Kind == EMark::Route;
        const bool bRing = Mark.Kind == EMark::Goal;
        if (bRoute || bRing)
        {
            const FVector2D Half(bRoute ? 14. : 19.);
            if (!Clear(At, Half))
            {
                Bearing(Mark.Point, Mark.Tint, Mark.Inset);
                continue;
            }
            Labels.Emplace(At - Half, At + Half);
            const int32 Sides = bRoute ? 4 : 24;
            const double Radius = bRoute ? 11. : 16.;
            auto Last = At + FVector2D(Radius, 0.);
            for (int32 I = 1; I <= Sides; ++I)
            {
                const double Angle = I * 2. * UE_DOUBLE_PI / Sides;
                const auto NextPoint = At + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius;
                if (bRoute) Stroke(Last, NextPoint, Ink, 4.f);
                Stroke(Last, NextPoint, Mark.Tint, 2.f);
                Last = NextPoint;
            }
        }
        if (Mark.Text.IsEmpty()) continue;
        float Width, Height;
        Canvas->TextSize(KeyFont, Mark.Text, Width, Height);
        const FVector2D Half(Width * .5 + 4., Height * .5 + 3.);
        FVector2D Caption = At + FVector2D(0., bRing ? 34. : Mark.Kind == EMark::Memory ? 24. : 0.);
        if (bRing && At.X > Right - 585 && At.Y < 366) Caption = At - FVector2D(25. + Width * .5, 0.);
        if ((!Clear(Caption, Half) || Caption.X < Half.X || Caption.X > W - Half.X) &&
            !FlightContactHUD::Place(At, bRing ? 19. : 0., Half, {W,H}, Labels, Caption)) continue;
        Label(Mark.Text, Caption.X, Caption.Y, Mark.Tint, KeyFont, .5f);
    }
    const auto GateMarker = [&](const DorbitFlight::SectorRoutes::Gate& Gate)
    {
        if (Pilot->bStation || Gate.source != Drive.Ship.map) return;
        const FVector GateLabel(Gate.position.x, Gate.position.y, Gate.position.z + 2700.);
        FVector2D GateScreen;
        if (FVector::DistSquared(GateLabel, Origin) < FMath::Square(140000.) &&
            PC->ProjectWorldLocationToScreen(GateLabel, GateScreen, true) &&
            Pilot->ClearSight(Origin, GateLabel) && GateScreen.Y > Scale * 100.f && GateScreen.Y < Scale * (H - 175.f))
        {
            const FString Title = FString::Printf(TEXT("GATE TO %s   /   %s"),
                UTF8_TO_TCHAR(Galaxy::locationName(Gate.destination)), *FlightRange(FVector::Distance(Origin,
                FVector(Gate.position.x, Gate.position.y, Gate.position.z))));
            float Width, Height;
            Canvas->TextSize(LabelFont, Title, Width, Height);
            const auto At = GateScreen / Scale;
            if (At.X >= Width * .5 + 8. && At.X <= W - Width * .5 - 8. &&
                Clear(At, {Width * .5 + 10., Height * .5 + 6.}))
            {
                const float X = At.X - Width*.5f - 8;
                FlightPanel(X, At.Y - Height*.5f - 4, Width+16, Height+8);
                Stroke({X,At.Y-12}, {X,At.Y+12}, Mint, 2.f);
                Label(Title, At.X, At.Y, Mint, LabelFont, .5f);
            }
        }
    };
    for (const auto& Gate : DorbitFlight::SectorRoutes::Gates) GateMarker(Gate);
    if (const auto* Portal = Galaxy::portal(Drive.Ship.map, GateRun.openMap())) GateMarker(*Portal);
    const auto ContactPixel = [&](FVector Where, FVector2D& At)
    {
        FVector2D Pixel;
        if (!PC->ProjectWorldLocationToScreen(Where, Pixel, true) || Pixel.X <= 0 || Pixel.X >= Canvas->SizeX ||
            Pixel.Y <= 0 || Pixel.Y >= Canvas->SizeY)
        {
            Bearing(Where, Ice, 24.f);
            return false;
        }
        At = Pixel / Scale;
        return true;
    };
    const auto ContactCaption = [&](FVector2D At, const FString& Text, double Clearance)
    {
        float Width = 0.f, Height = 0.f;
        Canvas->TextSize(KeyFont, Text, Width, Height);
        const FVector2D Half(Width * .5 + 8., Height * .5 + 5.);
        FVector2D Caption;
        if (FlightContactHUD::Place(At, Clearance, Half, {W,H}, Labels, Caption))
        {
            FlightPanel(Caption.X - Half.X, Caption.Y - Half.Y, 2 * Half.X, 2 * Half.Y);
            Label(Text, Caption.X, Caption.Y, Ice, KeyFont, .5f);
            return true;
        }
        return false;
    };
    bool bVisible = false, bObscured = false;
    const auto Card = [&](const FString& Text, FVector2D At, FVector2D Half, FlightContactHUD::ESymbol Icon, FLinearColor Tint)
    {
        const auto Min = At - Half;
        DrawRect(FLinearColor(.003f,.011f,.023f,.94f), Min.X * Scale, Min.Y * Scale, 2 * Half.X * Scale, 2 * Half.Y * Scale);
        DrawRect(Tint, Min.X * Scale, Min.Y * Scale, 2 * Scale, 2 * Half.Y * Scale);
        FlightContactHUD::Glyph(Icon, {Min.X + 16., At.Y}, Tint, Stroke);
        Label(Text, Min.X + 32, At.Y, White, KeyFont);
        Labels.Emplace(Min - FVector2D(2.), At + Half + FVector2D(2.));
    };
    const auto CardHalf = [&](const FString& Text)
    {
        float Width = 0.f, Height = 0.f;
        Canvas->TextSize(KeyFont, Text, Width, Height);
        return FVector2D(Width * .5f + 22.f, Height * .5f + 6.f);
    };
    const auto Outline = [&](FVector2D A, FVector2D B, FLinearColor Tint)
    {
        Stroke(A, B, Ink, 5.f);
        Stroke(A, B, Tint, 2.2f);
    };
    TArray<FBox2D, TInlineAllocator<8>> IncomingMarks;
    // Mark every incoming bolt, including the outer two of the five-way spread.
    // Small hollow diamonds keep the trajectory visible as the bolts converge.
    for (const auto& Unit : Fight.contacts)
    {
        if (!Unit.id) continue;
        for (uint32 I = 0; I < DorbitFlight::MaxBolts; ++I)
        {
            if (!(Unit.incoming & (1u << I))) continue;
            const auto& Bolt = Unit.bolts[I];
            const FVector Where(Bolt.x, Bolt.y, Bolt.z);
            FVector2D Pixel;
            if (!PC->ProjectWorldLocationToScreen(Where, Pixel, true) || Pixel.X < 0 || Pixel.X >= Canvas->SizeX ||
                Pixel.Y < 0 || Pixel.Y >= Canvas->SizeY)
            {
                Bearing(Where, Amber, 24.f);
                continue;
            }
            const auto C = Pixel / Scale;
            const FVector2D Half(9.);
            if (!Clear(C, Half)) continue;
            IncomingMarks.Emplace(C - Half, C + Half);
            for (int32 X : {-6, 6})
                for (int32 Y : {-6, 6})
                    Outline(C + FVector2D(X, 0), C + FVector2D(0, Y), Amber);
        }
        const auto& Stats = DorbitFlight::ContactCatalog[uint32(Unit.species)];
        if (Unit.respawn) continue;
        FVector2D Screen;
        float Radius, ApparentRadius = 0.f;
        const bool bSeen = Pilot->ProjectContact(*PC, Unit.id, Screen, Radius, &ApparentRadius);
        if (Unit.id == Combat.Focus)
        {
            bVisible = bSeen;
            bObscured = !bSeen && Radius > 0.f;
        }
        if (!bSeen)
        {
            if (Unit.warning && !Fight.rescue)
                Bearing(Pilot->Sector->TargetPosition(Unit.id), Options.Tint(RoleColor::Hostile, Amber), 24.f);
            continue;
        }
        const bool bLocked = Unit.id == Combat.Selected;
        const bool bHostile = !Unit.returning && Unit.target == Drive.Ship.id;
        const auto Color = Unit.returning ? Muted : Options.Tint(RoleColor::Hostile,
            bHostile ? FLinearColor(1.f,.31f,.12f) : Unit.id == Combat.Focus ? Amber : White);
        const FVector2D Centre = Screen / Scale;
        const float R = Radius / Scale + (bLocked ? 10.f : 5.f);
        const float Arm = bLocked ? 15.f : 9.f;
        // A distant Shardling can be smaller than a star. Give tiny contacts
        // a distinct centre cue without increasing the lock or click radius.
        const bool bCompact = R <= 34.f && !Clear(Centre, FVector2D(R + 3.f));
        if ((bCompact || ApparentRadius < 5.f * Scale) && Clear(Centre, FVector2D(7.)))
        {
            Outline(Centre + FVector2D(-4., 2.), Centre + FVector2D(0., -2.), Color);
            Outline(Centre + FVector2D(0., -2.), Centre + FVector2D(4., 2.), Color);
        }
        if (Options.bSymbols && !Unit.returning)
        {
            const auto Diamond = Centre - FVector2D(0., R + 10.);
            if (Clear(Diamond, FVector2D(8.)))
            {
                for (int32 DX : {-1, 1}) for (int32 DY : {-1, 1})
                    Outline(Diamond + FVector2D(DX * 5., 0.), Diamond + FVector2D(0., DY * 5.), Color);
                Labels.Emplace(Diamond - FVector2D(8.), Diamond + FVector2D(8.));
            }
        }
        if (!bCompact) for (int32 DX : {-1, 1})
        {
            for (int32 DY : {-1, 1})
            {
                const FVector2D Corner = Centre + FVector2D(DX * R, DY * R);
                if (!Clear(Corner, FVector2D(Arm + 2, Arm + 2))) continue;
                Outline(Corner, Corner - FVector2D(DX * Arm, 0), Color);
                Outline(Corner, Corner - FVector2D(0, DY * Arm), Color);
            }
            if (bLocked && Clear(Centre + FVector2D(DX * R, 0), FVector2D(10, 3)))
                Outline(Centre + FVector2D(DX * R, 0), Centre + FVector2D(DX * (R + 9), 0), Amber);
        }
        const double Range = FVector::Distance(Origin, Pilot->Sector->TargetPosition(Unit.id));
        const int32 Priority = bLocked ? 5 : Unit.warning ? 4 : Unit.id == Combat.Focus ? 3 : bHostile ? 2 : 0;
        ContactTags.Add(FlightContactHUD::FTag{Centre, FlightContactHUD::CaptionRadius(Unit.species, R),
            FString::Printf(TEXT("%s %02u"), UTF8_TO_TCHAR(Stats.model), Unit.id),
            FlightRange(Range), Unit.returning ? FlightContactHUD::ESymbol::Returning : FlightContactHUD::Symbol(Stats.attack),
            Color, Priority, Range >= 50000. || Radius / Scale <= 14.f});
    }

    Labels.Append(IncomingMarks);
    // Keep captions off the other hulls and instruments. Give warnings,
    // locks and active threats first choice of space.
    for (const auto& Tag : ContactTags)
    {
        const FVector2D Half(Tag.Radius + 3.);
        Labels.Emplace(Tag.Centre - Half, Tag.Centre + Half);
    }
    float WarningY = 138.f;
    for (const auto& Unit : Fight.contacts)
    {
        if (Fight.rescue || !Unit.available() || !Unit.warning) continue;
        const auto& Stats = DorbitFlight::ContactCatalog[uint32(Unit.species)];
        const auto Icon = FlightContactHUD::Symbol(Stats.attack);
        const bool bLocked = Unit.phase == DorbitFlight::LancePhase::Locked;
        // A Custodian fires its first burst before entering Locked. Breaking
        // line of sight can cancel that burst during either phase.
        FString Alert;
        if (Stats.attack == DorbitFlight::AttackKind::Burst) Alert = TEXT("Take cover now");
        else if (!bLocked) Alert = bCanEvade ? TEXT("AIMING   /   Wait for lock") : TEXT("No evade   /   Take cover");
        else
        {
            if (Stats.attack == DorbitFlight::AttackKind::Fan)
                Alert = FString::Printf(TEXT("Climb %s or dive %s"), *KeyText(EKeys::E), *KeyText(EKeys::Q));
            else if (Stats.attack == DorbitFlight::AttackKind::Charge)
                Alert = Pad.bActive ? FString(TEXT("Strafe LS")) :
                    FString::Printf(TEXT("Strafe %s/%s"), *KeyText(EKeys::A), *KeyText(EKeys::D));
            else Alert = TEXT("Change course");
            Alert = TEXT("LOCKED   /   ") + Alert;
            if (bCanEvade) Alert += TEXT(" + ") + KeyText(EKeys::X);
            else Alert += TEXT("   /   No evade");
        }
        if (Options.bSymbols) Alert = TEXT("!   ") + Alert;
        const FString Text = FString::Printf(TEXT("%s %02u   /   %s   %.1f s   /   %s"), UTF8_TO_TCHAR(Stats.model),
            Unit.id, FlightContactHUD::Role(Icon), Unit.warning / 60., *Alert);
        const auto Half = CardHalf(Text);
        // A close hull may fill the central column. Check both flanks
        // before skipping an alert, keeping clear of the edge instruments.
        float WarningX = W * .5f;
        while (WarningY < H * .45f)
        {
            WarningX = W * .5f;
            if (Clear({WarningX, WarningY}, Half)) break;
            WarningX = Half.X + 54.f;
            if (Clear({WarningX, WarningY}, Half)) break;
            WarningX = W - Half.X - 54.f;
            if (Clear({WarningX, WarningY}, Half)) break;
            WarningY += 10;
        }
        if (WarningY >= H * .45f) break;
        Card(Text, {WarningX, WarningY}, Half, Icon, Options.Tint(RoleColor::Hostile, bLocked ? FLinearColor(1.f,.19f,.08f) : Amber));
        WarningY += 2 * Half.Y + 6;
    }
    ContactTags.StableSort([](const auto& A, const auto& B) { return A.Priority > B.Priority; });
    for (const auto& Tag : ContactTags)
    {
        const bool bReturning = Tag.Icon == FlightContactHUD::ESymbol::Returning;
        FString Text = Tag.Name;
        if (Tag.bDistant || bReturning)
            Text += FString::Printf(TEXT("   /   %s"), FlightContactHUD::Role(Tag.Icon));
        Text += TEXT("   ") + Tag.Range;
        auto Half = CardHalf(Text);
        FVector2D At;
        if (!FlightContactHUD::Place(Tag.Centre, Tag.Radius, Half, {W,H}, Labels, At))
        {
            Text = bReturning ? TEXT("RETURNING   ") + Tag.Range : Tag.Name;
            Half = CardHalf(Text);
            if (!FlightContactHUD::Place(Tag.Centre, Tag.Radius, Half, {W,H}, Labels, At)) continue;
        }
        Card(Text, At, Half, Tag.Icon, Tag.Tint);
    }

    if (Fight.inFlight && Pilot->EquipmentFX && Pilot->EquipmentFX->CaptionPosition.IsSet() &&
        Combat.CanLock(Drive.Ship.map, Fight.projectileTarget) &&
        Fight.contacts[Fight.projectileTarget-1].life == Fight.projectileLife)
    {
        FVector2D At;
        if (ContactPixel(Pilot->EquipmentFX->CaptionPosition.GetValue(), At))
            ContactCaption(At, FString::Printf(TEXT("ROCKET  /  %02u"), Fight.projectileTarget), 64.);
    }

    // Reserve ships, incoming fire and identification cards before salvage.
    // Mark all drops before adding text so one card cannot hide a nearby box.
    struct FDrop { FVector2D At; double Distance; uint32 Amount; uint8 Parts; bool bFlashing; };
    TArray<FDrop, TInlineAllocator<8>> Drops;
    for (const auto& Unit : Fight.contacts)
    {
        FVector2D At;
        if (!Unit.id || !Unit.loot || !ContactPixel({Unit.drop.x, Unit.drop.y, Unit.drop.z}, At)) continue;
        const FVector Point(Unit.drop.x, Unit.drop.y, Unit.drop.z);
        Drops.Add(FDrop{At, FVector::Distance(Origin, Point), Unit.loot,
            Fight.drops.parts[Unit.id - 1], Pilot->Sector->ShowingKillFlash(Unit.id)});
    }
    Drops.Sort([](const FDrop& A, const FDrop& B)
    {
        if (bool(A.Parts) != bool(B.Parts)) return A.Parts != 0;
        return A.Distance < B.Distance;
    });
    for (const auto& Drop : Drops)
    {
        const auto At = Drop.At;
        const int32 Radius = Drop.Parts ? 12 : 8;
        const FVector2D Half(Radius + 2.);
        if (!Clear(At, Half)) continue;
        // The entire explosion can be smaller than the diamond. Keep the
        // range caption immediately, but let the flash show through first.
        Labels.Emplace(At - Half, At + Half);
        if (Drop.bFlashing) continue;
        for (int32 X : {-Radius, Radius})
            for (int32 Y : {-Radius, Radius})
            {
                Stroke(At + FVector2D(X, 0), At + FVector2D(0, Y), Ink, 4.f);
                Stroke(At + FVector2D(X, 0), At + FVector2D(0, Y), Drop.Parts ? Amber : Ice, 2.f);
            }
    }
    bool bPickupHint = false;
    for (const auto& Drop : Drops)
    {
        const auto Text = Drop.Parts ? FString::Printf(TEXT("%s parts   %s"),
            UTF8_TO_TCHAR(Galaxy::DropView::names(Drop.Parts)), *FlightRange(Drop.Distance)) :
            FString::Printf(TEXT("Loot %u   %s"), Drop.Amount, *FlightRange(Drop.Distance));
        if ((!bPickupHint || Drop.Distance <= 12000.) && ContactCaption(Drop.At, Text + TEXT("   /   Fly within 12 m"), 57.))
            bPickupHint = true;
        else ContactCaption(Drop.At, Text, 57.);
    }

    if (!bShowTarget) return;
    TGuardValue<float> TargetMultiplier(Scale,LayoutScale*TargetScale);
    const auto& Stats = DorbitFlight::ContactCatalog[uint32(Focus.species)];
    const FString ContactName = FString::Printf(TEXT("%s %02u"), UTF8_TO_TCHAR(Stats.model), Combat.Focus).ToUpper();
    const FString TargetKey = Pad.bActive ? Pad.Label(G::Cycle) : Deck.Caption(EKeys::Tab);
    if (Focus.returning)
    {
        Label(ContactName + TEXT("   /   RETURNING"), TargetRight, TargetBase - 29, Muted, KeyFont, 1.f);
        Label(TEXT("Unavailable    /    ") + TargetKey + TEXT(" to target"), TargetRight, TargetBase, White, LabelFont, 1.f);
        return;
    }
    if (Focus.respawn && Arena)
    {
        Label(FString::Printf(TEXT("No hostiles    /    %s to approach the exit    /    %s to return"),
            *FlightHint(EKeys::P), *FlightHint(EKeys::J)), TargetRight, TargetBase, Ice, KeyFont, 1.f);
        return;
    }
    if (Focus.respawn)
    {
        if (Combat.Focus > DorbitFlight::ContactCount)
        {
            if (FPlatformTime::Seconds() < Combat.InterceptReceiptUntil)
                Label(FString::Printf(TEXT("%s DESTROYED    +%u CR"), *ContactName, Focus.share),
                    TargetRight, TargetBase - 29, Amber, KeyFont, 1.f);
            Label(TEXT("Target down    /    ") + TargetKey + TEXT(" to target"), TargetRight, TargetBase, White, LabelFont, 1.f);
            return;
        }
        Label(ContactName + TEXT(" DESTROYED") + (Focus.share ? FString::Printf(TEXT("   +%u CR"), Focus.share) : FString()),
            TargetRight, TargetBase - 29, Amber, KeyFont, 1.f);
        Label(FString::Printf(TEXT("Respawn %u s    Kills %u    /    %s to target"), (Focus.respawn + 59) / 60,
            Fight.kills, *TargetKey), TargetRight, TargetBase, White, LabelFont, 1.f);
        return;
    }
    const FVector Target = Pilot->Sector->TargetPosition(Combat.Focus);
    if (!bVisible && !bObscured)
    {
        TGuardValue<float> RestoreScale(Scale,LayoutScale);
        Bearing(Target, Amber, bNavigating ? 36.f : 0.f);
    }
    const float ContactX = TargetRight - 310;
    const float Heading = TargetBase - (Combat.Selected ? 82 : 29);
    // Keep the contact prompt readable when a wide engine bank crosses it.
    DrawRect(Ink.CopyWithNewOpacity(.71f), TargetPanel.X * Scale, (Heading-17)*Scale,
        368*Scale, (TargetBase-Heading+31)*Scale);
    Label(ContactName + (Combat.Selected ? TEXT("   /   LOCK") : TEXT("   /   BROWSE")), ContactX, Heading, Amber, KeyFont);
    Label(FlightRange(FVector::Distance(Target, Origin)), TargetRight, Heading, White, KeyFont, 1.f);
    if (!Combat.Selected)
    {
        const FString Action = bVisible ? TargetKey + TEXT(" or ") +
            (Pad.bActive ? Pad.Label(G::Reticle) : Deck.Caption(EKeys::LeftMouseButton)) + TEXT(" to lock") :
            (bObscured ? TEXT("Obscured") : TEXT("Turn toward contact"));
        Label(FString::Printf(TEXT("%s    /    %s to browse"), *Action, *KeyText(EKeys::Y)),
            ContactX, TargetBase, White, LabelFont);
        return;
    }

    const auto Health = [&](const TCHAR* Name, float Y, float Value, float Max, FLinearColor Color)
    {
        Label(Name, ContactX, Y, Color, LabelFont);
        Meter(ContactX + 68, Y, 160, Value / Max, Color);
        Label(FString::Printf(TEXT("%.0f"), Value), TargetRight, Y, Color, KeyFont, 1.f);
    };
    const double Factor = Focus.species == DorbitFlight::Species::Harbinger ?
        DorbitFlight::Assault::durability(Fight.assault.pilots) : 1.;
    Health(TEXT("Shield"), TargetBase - 54, Focus.shield, float(Stats.shield * Factor), Ice);
    Health(TEXT("Hull"), TargetBase - 30, Focus.hull, float(Stats.hull * Factor), White);
    if (!Pilot->bStation && !Drive.Ship.docked && !Pilot->bTrial)
    {
        const auto& Pin = Pilot->Chart.Selection.Key;
        const bool bAtLock = Pilot->Waypoint == FFlightChart::Dynamic &&
            Pin.kind == DorbitFlight::Navigation::Kind::Hostile && Pin.id == Combat.Selected && Pin.life == Focus.life;
        const FString ApproachKey = bAtLock ? KeyText(EKeys::P) : TEXT("Shift + ") + Deck.Caption(EKeys::P);
        if (bAtLock || !Pad.bActive)
            Label(ApproachKey + (bAtLock && Drive.Navigator.enabled() ? TEXT("    /    Cancel route") : TEXT("    /    Approach lock")),
                TargetRight, TargetBase - 110, Ice, KeyFont, 1.f);
    }
    Label(KeyText(EKeys::SpaceBar), ContactX, TargetBase, White, KeyFont);
    Label(LaserStatus(Fight.volley), ContactX + 68, TargetBase, Combat.bAuto ? Amber : Muted, LabelFont);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactOverlayTest, "Dorbit.Flight.ContactOverlay",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FContactOverlayTest::RunTest(const FString& Parameters)
{
    using namespace FlightContactHUD;
    // Positions from the first arena wave and two-pilot formation at 1080p.
    const auto CheckLayout = [&](std::initializer_list<FVector2D> Centres)
    {
        FBounds Used;
        Used.Emplace(FVector2D(54,218), FVector2D(485,267));
        Used.Emplace(FVector2D(600,856), FVector2D(1320,924));
        TArray<FTag> Ships;
        for (auto Centre : Centres)
        {
            const double R = Centre.Y > 700 ? 108. : 17.;
            Ships.Add(FTag{Centre, R, {}, {}, ESymbol::Laser, FLinearColor::White, 0, true});
            Used.Emplace(Centre - FVector2D(R+3), Centre + FVector2D(R+3));
        }
        const FVector2D Half(133,16);
        for (const auto& Ship : Ships)
        {
            FVector2D At;
            if (!TestTrue(TEXT("Room for caption"), Place(Ship.Centre, Ship.Radius, Half, {1920,1080}, Used, At))) continue;
            const FBox2D Rect(At-Half, At+Half);
            TestFalse(TEXT("Caption covers neither a bracket nor a previous caption"),
                Used.ContainsByPredicate([&](const auto& R) { return Rect.Intersect(R); }));
            Used.Emplace(Rect.Min - FVector2D(2.), Rect.Max + FVector2D(2.));
        }
    };
    CheckLayout({{1017,449},{755,560},{777,502}});
    CheckLayout({{960,458},{960,780},{1092,404},{1885,238},{246,262}});

    FBounds Mission;
    Mission.Emplace(FVector2D(1372,75), FVector2D(1886,299));
    FVector2D Caption;
    TestFalse(TEXT("Leave the objective card clear of a distant Heavy"),
        Place({1885,238}, 17., {133,16}, {1920,1080}, Mission, Caption));
    // M3 gate arrival and Harbinger barrier at 1080p.
    FBounds Speed;
    Speed.Emplace(FVector2D(54,914), FVector2D(462,1006));
    TestTrue(TEXT("Keep the Marauder centred above the speed gauge"),
        Place({160,953}, 20., {96,16}, {1920,1080}, Speed, Caption) && Caption.X == 160. && Caption.Y + 16. < 914.);
    FBounds Barrier;
    Barrier.Emplace(FVector2D(35,401), FVector2D(643,613));
    Barrier.Emplace(FVector2D(832,311), FVector2D(1114,595));
    TestTrue(TEXT("Fit a short drone tag between the radio and the Harbinger"),
        Place({766,503}, 24., {80,16}, {1920,1080}, Barrier, Caption) &&
        Caption.X - 80. > 643. && Caption.X + 80. < 832.);
    TestTrue(TEXT("Loot clears the blast core"),
        Place({1007,504}, 57., {133,16}, {1920,1080}, Mission, Caption) && Caption.Y + 16. < 447.);
    TestFalse(TEXT("Keep the M2 gate caption out of the mission text"), Clear({1660,158}, {95,12}, Mission));
    Mission.Emplace(FVector2D(1570,488), FVector2D(1866,744));
    TestFalse(TEXT("Waypoint diamond may not straddle the radar"), Clear({1574,588}, {14,14}, Mission));
    FVector2D BearingTip;
    TestTrue(TEXT("Shift a covered bearing inward along its ray"),
        FindBearing({960,540}, {1,0}, 914., Mission, BearingTip) && BearingTip.X < 1570. && BearingTip.Y == 540.);

    FBounds Crowded;
    Crowded.Emplace(FVector2D(960,512), FVector2D(1874,568));
    TestTrue(TEXT("Use the clear outer margin without changing the bearing"),
        FindBearing({960,540}, {1,0}, 914., Crowded, BearingTip) &&
        BearingTip.X > 1874. && BearingTip.X <= 1904. && BearingTip.Y == 540. &&
        Clear(BearingTip - FVector2D(7,0), FVector2D(14.), Crowded));
    Crowded.Reset();
    Crowded.Emplace(FVector2D(960,512), FVector2D(1429,568));
    Crowded.Emplace(FVector2D(1463,512), FVector2D(1920,568));
    TestTrue(TEXT("Use a narrow gap between regular samples"),
        FindBearing({960,540}, {1,0}, 914., Crowded, BearingTip) && BearingTip.Y == 540. &&
        Clear(BearingTip - FVector2D(7,0), FVector2D(14.), Crowded));
    Crowded.Emplace(FVector2D(1429,512), FVector2D(1463,568));
    TestFalse(TEXT("Never cover a panel or imply a different heading"),
        FindBearing({960,540}, {1,0}, 914., Crowded, BearingTip));

    Crowded.Reset();
    Crowded.Emplace(FVector2D(960,540), FVector2D(1920,930));
    Crowded.Emplace(FVector2D(960,1025), FVector2D(1920,1058));
    TestTrue(TEXT("Diagonal fallback stays on its ray and clears the footer"),
        FindBearing({960,540}, {.6,.8}, 415., Crowded, BearingTip) &&
        FMath::IsNearlyEqual(.8 * (BearingTip.X - 960.), .6 * (BearingTip.Y - 540.), .001) &&
        Clear(BearingTip - FVector2D(4.2,5.6), FVector2D(14.), Crowded));

    FBounds Runs;
    Runs.Emplace(FVector2D(30,40), FVector2D(90,60));
    FBox2D Box;
    TestTrue(TEXT("Trim padding between adjacent rows"),
        Backing(FBox2D({30,61},{90,81}), Runs, Box) && Box.Min.Y == 60. && Box.Max.Y == 83.);
    TestFalse(TEXT("Never paint over a previous glyph"), Backing(FBox2D({30,59},{90,79}), Runs, Box));

    FSentinelCombat Combat;
    auto& Unit = Combat.View.contacts[0];
    Combat.Selected = Unit.id = Unit.life = 1;
    Unit.hull = 100.f;
    uint32 Pulse = 0, Kite = 0;
    Combat.SelectAmmo(FFlightDeck::Pulse1, 0, Pulse, Kite);
    TestTrue(TEXT("Active contact can fire"), Combat.bAuto);
    Unit.returning = 1;
    Combat.SelectAmmo(FFlightDeck::Pulse2, 0, Pulse, Kite);
    TestFalse(TEXT("Returning contact cannot hold a lock"), Combat.CanLock(0, 1));
    TestFalse(TEXT("Returning contact cannot receive a laser volley"), Combat.bAuto);
    TestFalse(TEXT("Returning contact cannot receive a rocket"), Combat.SelectAmmo(FFlightDeck::Kite1, 0, Pulse, Kite));
    Unit.returning = 0;
    TestTrue(TEXT("Patrol recovered"), Combat.CanLock(0, 1));
    return true;
}
#endif
