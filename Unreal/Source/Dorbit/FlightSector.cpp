#include "FlightSector.h"
#include "Engine/TextureRenderTarget2D.h"
#include "FlightAlienDrive.h"
#include "FlightEquipmentFX.h"
#include "FlightExhaust.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif
#include "SectorWorld.h"
#include "PilotAccount.h"
#include "PackagedCampaign.h"

#include "FlightPilot.h"
#include "FlightLink.h"
#include "StationRules.h"
#if WITH_EDITOR
#include "AssetCompilingManager.h"
#include "ContentStreaming.h"
#include "Materials/Material.h"
#endif
#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/PostProcessVolume.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformProcess.h"
#include "InputKeyEventArgs.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"
#include "UnrealClient.h"

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, Dorbit, "Dorbit");
DEFINE_LOG_CATEGORY_STATIC(LogFlightTrial, Log, All);

namespace
{
template <typename T>
T* TrialAsset(const TCHAR* Name)
{
    const FString Path = FString::Printf(TEXT("/Game/Trial/%s.%s"), Name, Name);
    return LoadObject<T>(nullptr, *Path);
}

FLinearColor DirectionColor(const FVector& V)
{
    return FLinearColor(V.X, V.Y, V.Z, 1.f);
}

void RegisterObstacle(UShapeComponent* Shape, const FVector& Position)
{
    Shape->SetWorldLocation(Position);
    Shape->SetCollisionProfileName(TEXT("BlockAll"));
    Shape->SetGenerateOverlapEvents(false);
    Shape->RegisterComponent();
}
}

AFlightMode::AFlightMode()
{
    DefaultPawnClass = AFlightPilot::StaticClass();
    HUDClass = AFlightHUD::StaticClass();
}

void AFlightMode::StartPlay()
{
    if (FFlightLink::IsWingman())
    {
        Super::StartPlay();
        return;
    }
    AFlightSector* Sector = GetWorld()->SpawnActor<AFlightSector>();
    Super::StartPlay();
#if WITH_EDITOR
    if (Sector && Sector->PreviewRun)
    {
        // The preview drives the HUD directly. Never tick a flight against an empty sector.
        if (auto* PC = GetWorld()->GetFirstPlayerController())
            if (APawn* Pawn = PC->GetPawn())
            {
                Pawn->SetActorTickEnabled(false);
                Pawn->SetActorHiddenInGame(true);
            }
        return;
    }
    // On a fresh import the editor can defer shaders until first use. A
    // material can still be deferred after FinishAllCompilation. Include
    // the pilot and collect the parent of each dynamic material just once.
    TSet<UMaterial*> Surfaces;
    auto Collect = [&Surfaces](AActor* Actor)
    {
        if (!Actor) return;
        TInlineComponentArray<UStaticMeshComponent*> Meshes(Actor);
        for (auto* Mesh : Meshes)
            for (auto* Material : Mesh->GetMaterials())
                if (Material) Surfaces.Add(Material->GetBaseMaterial());
    };
    Collect(Sector);
    if (auto* PC = GetWorld()->GetFirstPlayerController()) Collect(PC->GetPawn());
    FAssetCompilingManager::Get().FinishAllCompilation();
    for (auto* Material : Surfaces)
        if (Material) Material->EnsureIsComplete();
    // These graphs use custom coordinates invisible to the texture streamer.
    for (const TCHAR* Name : {TEXT("M_Docks"), TEXT("M_DockMarkings_0"), TEXT("M_Orbit")})
    {
        if (auto* Surface = TrialAsset<UMaterialInterface>(Name))
        {
            Surface->SetForceMipLevelsToBeResident(false, false, 10.f);
        }
    }
    IStreamingManager::Get().StreamAllResources(10.f);
#endif
}

AFlightSector::AFlightSector()
{
    PrimaryActorTick.bCanEverTick = true;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Sector")));
}

UStaticMeshComponent* AFlightSector::Model(const TCHAR* Name, const FVector& Position, double Scale)
{
    auto* Part = NewObject<UStaticMeshComponent>(this);
    Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Part->SetGenerateOverlapEvents(false);
    Part->SetWorldLocation(Position);
    Part->SetWorldScale3D(FVector(Scale));
    UStaticMesh* Mesh = Name[0] == '/' ? LoadObject<UStaticMesh>(nullptr, Name) : TrialAsset<UStaticMesh>(Name);
    bAssetsReady &= Mesh != nullptr;
    Part->SetStaticMesh(Mesh);
    Part->RegisterComponent();
    return Part;
}

UPointLightComponent* AFlightSector::Lamp(const FVector& Position, const FLinearColor& Color, float Radius, float Power)
{
    auto* Light = NewObject<UPointLightComponent>(this);
    Light->SetWorldLocation(Position);
    Light->SetCastShadows(false);
    Light->SetLightColor(Color);
    Light->SetIntensity(Power);
    Light->SetAttenuationRadius(Radius);
    Light->RegisterComponent();
    return Light;
}

void AFlightSector::Beacon(const FVector& Position, const FLinearColor& Color, float Diameter)
{
    auto* Lens = Glow(TEXT("/Engine/BasicShapes/Sphere.Sphere"), Color, TEXT("M_Beacon"));
    Lens->SetWorldLocation(Position);
    Lens->SetWorldScale3D(FVector(Diameter));
}

void AFlightSector::BuildStation()
{
    // Fly alongside the apron. The gap between the towers stays clear of the asteroid belt.
    const FVector Origin = MapPoint(FVector(-38, -8, 0));
    Model(TEXT("Outpost"), Origin, 1.0);
    const FLinearColor Warning(1.f,.04f,.008f);
    Beacon(Origin + FVector(28864,-3496,8960), Warning, 14.f);
    Beacon(Origin + FVector(28864,4864,15360), Warning, 16.f);
    // Recessed guidance lights down the inside edge of the runway.
    for (int32 I = 0; I < 10; ++I)
    {
        Beacon(Origin + FVector(2360 + I * 2420,-525,-550), FLinearColor(.11f,.68f,1.f), 1.45f);
    }
    FString Json;
    TArray<TSharedPtr<FJsonValue>> Boxes;
    const FString Path = FPaths::ProjectContentDir() / TEXT("Trial/Data/collision.json");
    if (!FFileHelper::LoadFileToString(Json, *Path) ||
        !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Boxes) || Boxes.IsEmpty())
    {
        UE_LOG(LogFlightTrial, Error, TEXT("Missing Outpost collision data: %s"), *Path);
        bAssetsReady = false;
        return;
    }
    for (const auto& Entry : Boxes)
    {
        const auto& Box = Entry->AsObject();
        auto Vector = [&Box](const TCHAR* Key)
        {
            const auto& A = Box->GetArrayField(Key);
            return FVector(-A[2]->AsNumber(), A[0]->AsNumber(), A[1]->AsNumber()) * 100.;
        };
        auto* Collider = NewObject<UBoxComponent>(this);
        Collider->InitBoxExtent(Vector(TEXT("size")).GetAbs() * .5);
        RegisterObstacle(Collider, Origin + Vector(TEXT("position")));
    }
    for (int32 I = 0; I < 6; ++I)
    {
        const FLinearColor Color = I % 2 ? FLinearColor(1.f,.39f,.11f) : FLinearColor(.32f,.74f,1.f);
        Lamp(Origin + FVector(650 + I * 4650, -1450, -130), Color, 2400.f, 9500.f);
    }
    for (int32 Side : {-1, 1})
    {
        const FLinearColor Gold(1.f,.33f,.075f);
        Beacon(Origin + FVector(26305, Side * 1440, 2660), Gold, 17.f);
        Lamp(Origin + FVector(25800, Side * 1440, 420), Gold, 3340.f, 65000.f);
        Lamp(Origin + FVector(26100, Side * 1440, 1540), Gold, 2720.f, 40000.f);
    }
    // Work bays along the launch pad, in the authored station coordinates.
    auto Pad = [this, Origin](FVector At, FLinearColor Hue, float Watts, float Range)
    {
        const FVector P = Origin + FVector(28200.,0.,-600.) + FVector(-At.Z,At.X,At.Y) * 40.;
        Lamp(P, Hue, Range * 100.f, Watts * 3100.f);
    };
    Pad({-28,9,701}, {.40f,.74f,1.f}, 2.8f, 11);
    Pad({-41,6,685}, {1.f,.41f,.12f}, 4.f, 14);
    Pad({-39,6,715}, {1.f,.34f,.06f}, 2.3f, 10);
    Pad({-8,10,641}, {1.f,.62f,.27f}, 8.f, 22);
    Pad({25,16,660}, {.39f,.66f,1.f}, 7.f, 20);
}

void AFlightSector::SetBounce(FLinearColor DustTint, uint32 MapId)
{
    // Let the belt colour the shadow side of the hull and silhouetted rock.
    // Keep a cool component even in the hot sectors so steel reads as steel.
    const FLinearColor Blue(.37f,.64f,1.f);
    const float Peak = FMath::Max3(DustTint.R, DustTint.G, DustTint.B);
    const float Mix = MapId && Peak > 0.f ? .62f : 0.f;
    Bounce->SetLightColor(FMath::Lerp(Blue, DustTint / FMath::Max(.01f, Peak), Mix));
    // Light travels along the forward vector. Lift the reflected light
    // from below the flight plane, leaving solar shadows on the top deck.
    const FVector Rim = MapId ? -Sun->GetForwardVector() + FVector(.15, .12, .02)
                              : FVector(.71, -.67, .32);
    Bounce->SetWorldRotation(Rim.Rotation());
}

void AFlightSector::BuildSky()
{
    Sky = Model(TEXT("/Engine/BasicShapes/Sphere.Sphere"), FVector::ZeroVector, 60000.);
    Sky->SetCastShadow(false);
    SkySurface = Sky->CreateDynamicMaterialInstance(0, TrialAsset<UMaterialInterface>(TEXT("M_Orbit")));
    // The same analytic shading on an opaque surface at the actual radius
    // occludes the far side of the orbital wreckage. The sky supplies the limb.
    Colony = Model(TEXT("/Engine/BasicShapes/Sphere.Sphere"), FVector::ZeroVector, 1.);
    Colony->SetCastShadow(false);
    Colony->SetMaterial(0, SkySurface);
    Sun = NewObject<UDirectionalLightComponent>(this);
    Bounce = NewObject<UDirectionalLightComponent>(this);
    Fill = NewObject<USkyLightComponent>(this);
    SetBackdrop(0);
    Sun->SetForwardShadingPriority(1);
    Sun->SetLightSourceAngle(1.65f);
    Sun->RegisterComponent();

    // Capture the sky once. Each sector tints it on arrival. The lower half
    // stands in for light off the belt, so only downward faces gain detail.
    Fill->SetLowerHemisphereColor(FLinearColor(.082f,.112f,.155f));
    Fill->RegisterComponent();
    Fill->RecaptureSky();

    // Broad cool bounce picks out the fractured faces on the shadow side of
    // the basalt. Keep the primary shadow direction fixed to the solar disc.
    Bounce->SetLightSourceAngle(14.f);
    Bounce->SetCastShadows(false);
    Bounce->RegisterComponent();
    auto* Grade = GetWorld()->SpawnActor<APostProcessVolume>();
    Grade->bUnbound = true;
    auto& Look = Grade->Settings;
    Look.bOverride_BloomIntensity = true;
    Look.BloomIntensity = .54f;
    Look.bOverride_BloomThreshold = true;
    Look.BloomThreshold = .8f;
    Look.bOverride_VignetteIntensity = true;
    Look.VignetteIntensity = .41f;
    Look.bOverride_LensFlareIntensity = true;
    Look.LensFlareIntensity = 0.f;
    Look.bOverride_ColorGainShadows = true;
    Look.ColorGainShadows = FVector4(.96f,1.04f,1.12f,1.05f);
    Look.bOverride_ColorSaturation = true;
    Look.ColorSaturation = FVector4(1.f,.99f,.96f,.89f);
}

UStaticMeshComponent* AFlightSector::Glow(const TCHAR* Shape, const FLinearColor& Color, const TCHAR* MaterialName)
{
    UStaticMeshComponent* Part = Model(Shape, FVector::ZeroVector, 1.);
    Part->SetCastShadow(false);
    // Keep the translucent draw ready even before the first short pulse.
    auto* Material = TrialAsset<UMaterialInterface>(MaterialName);
    bAssetsReady &= Material != nullptr;
    if (UMaterialInstanceDynamic* Surface = Part->CreateDynamicMaterialInstance(0, Material))
    {
        Surface->SetVectorParameterValue(TEXT("Tint"), Color);
        Surface->SetScalarParameterValue(TEXT("Age"), 1.f);
    }
    return Part;
}

void AFlightSector::BeginPlay()
{
    Super::BeginPlay();
#if WITH_EDITOR
    PreviewRun = MenuPreviewRun();
    if (PreviewRun)
    {
        FString Pages;
        FParse::Value(FCommandLine::Get(), TEXT("DorbitPages="), Pages);
        Pages.ParseIntoArray(PreviewPages, TEXT("+"), true);
        return;
    }
#endif
    bTest = FParse::Param(FCommandLine::Get(), TEXT("DorbitSmoke"));
    if (bTest && FApp::IsUnattended())
        FParse::Value(FCommandLine::Get(), TEXT("DorbitMotion="), MotionRun);
    bGallery = bTest || FParse::Param(FCommandLine::Get(), TEXT("DorbitTour"));
    bMenuCheck = FParse::Param(FCommandLine::Get(), TEXT("DorbitMenu"));
    FString Server;
    const bool bOffline = !FParse::Value(FCommandLine::Get(), TEXT("FlightServer="), Server);
#if WITH_EDITOR
    bHUDGallery = bOffline && bTest && FApp::IsUnattended() &&
        FParse::Value(FCommandLine::Get(), TEXT("DorbitHUDGallery="), MotionRun) && MotionRun > 0;
    bCatalog = bOffline && bTest && FApp::IsUnattended() &&
        FParse::Value(FCommandLine::Get(), TEXT("DorbitCatalog="), MotionRun) && MotionRun > 0;
    bFleetMotion = bOffline && bTest && FApp::IsUnattended() &&
        FParse::Value(FCommandLine::Get(), TEXT("DorbitFleetMotion="), MotionRun) && MotionRun > 0;
    bSalvoMotion = bOffline && bTest && FApp::IsUnattended() &&
        FParse::Value(FCommandLine::Get(), TEXT("DorbitSalvoMotion="), MotionRun) && MotionRun > 0;
    bBlastMotion = bOffline && bTest && FApp::IsUnattended() &&
        FParse::Value(FCommandLine::Get(), TEXT("DorbitBlastMotion="), MotionRun) && MotionRun > 0;
    bSectorMotion = bOffline && bTest && FApp::IsUnattended() && !bCatalog && !bFleetMotion && !bSalvoMotion &&
        FParse::Value(FCommandLine::Get(), TEXT("DorbitSectorMotion="), MotionRun) && MotionRun > 0;
    if (bOffline && bTest && FApp::IsUnattended() && !MotionRun)
    {
        if (FParse::Value(FCommandLine::Get(), TEXT("DorbitHavenMotion="), MotionRun)) Probe = EProbe::Haven;
        else if (FParse::Value(FCommandLine::Get(), TEXT("DorbitBanking="), MotionRun)) Probe = EProbe::Banking;
        else if (FParse::Value(FCommandLine::Get(), TEXT("DorbitContactMotion="), MotionRun)) Probe = EProbe::Contact;
        if (MotionRun <= 0) Probe = EProbe::None;
    }
#endif
    bJourney = bOffline && FParse::Param(FCommandLine::Get(), TEXT("DorbitJourney"));
    bReturning = bOffline && FParse::Param(FCommandLine::Get(), TEXT("DorbitReturn"));
    if (bJourney && FApp::IsUnattended())
        FParse::Value(FCommandLine::Get(), TEXT("DorbitHuntRun="), MotionRun);
    if (bReturning && FApp::IsUnattended())
        FParse::Value(FCommandLine::Get(), TEXT("DorbitRouteMotion="), MotionRun);
    bCrewReturn = bOffline && FParse::Param(FCommandLine::Get(), TEXT("DorbitCrewReturn"));
    bCrew = bCrewReturn || (bOffline && FParse::Param(FCommandLine::Get(), TEXT("DorbitCrew")));
    if (bCrew && FApp::IsUnattended() && FParse::Param(FCommandLine::Get(), TEXT("DorbitOutpost")))
    {
        FParse::Value(FCommandLine::Get(), TEXT("DorbitApproach="), MotionRun);
#if !UE_BUILD_SHIPPING
        int64 Run = 0;
        if (!MotionRun && !bCrewReturn && FParse::Value(FCommandLine::Get(), TEXT("DorbitJourneyId="), Run) &&
            Run > 0 && FParse::Value(FCommandLine::Get(), TEXT("DorbitBossMotion="), BossRun) && BossRun != Run)
            BossRun = 0;
#endif
    }
    CacheScenery(0);
    UpdateConstruction({}, false);
    BuildDust();
    BuildSky();
    for (uint32 I = 0; I < DorbitFlight::WorldContacts; ++I)
    {
        const auto Home = DorbitFlight::rosterSlot(0, I);
        const auto& Stats = Home.stats();
        const auto& P = Home.position;
        Contacts.Add(Model(UTF8_TO_TCHAR(Stats.model), FVector(P.x, P.y, P.z), Stats.scale));
        ContactModels.Add(uint32(Home.species));
        Contacts.Last()->SetVisibility(I < DorbitFlight::ContactCount);
    }
    Contacts[0]->SetWorldRotation(FRotator(0, 180, 0));
    const TCHAR* Sphere = TEXT("/Engine/BasicShapes/Sphere.Sphere");
    BuildCombatFX();
    ExhaustLight = Lamp(FVector::ZeroVector, FLinearColor(.05f,.52f,1.f), 430.f, 0);
    for (int32 I = 0; I < 4; ++I)
    {
        Jets.Add(Glow(Sphere, FLinearColor::White, TEXT("M_Exhaust")));
        Jets.Last()->SetVisibility(false);
    }
    bAssetsReady &= TrialAsset<UMaterialInterface>(TEXT("M_Orbit")) &&
        TrialAsset<UStaticMesh>(TEXT("Waymark"));
    if (!bAssetsReady)
    {
        UE_LOG(LogFlightTrial, Error, TEXT("Incomplete sector. Run Unreal/trial.py prepare before playing."));
    }
}

FVector AFlightSector::TargetPosition(uint32 Id) const
{
    return Contacts[Id - 1]->GetComponentLocation();
}

void AFlightSector::MoveTarget(const DorbitFlight::ContactView& Target, const FVector& Position, const FVector& Facing)
{
    const uint32 Id = Target.id;
    const uint32 SpeciesIndex = uint32(Target.species);
    const bool bVisible = !Target.respawn;
    auto* Unit = Contacts[Id - 1].Get();
    if (bVisible && ContactModels[Id - 1] != SpeciesIndex)
    {
        Motion[Id - 1] = {};
        // Story interceptors and new waves can reuse a slot in the same sector.
        const auto& Stats = DorbitFlight::ContactCatalog[SpeciesIndex];
        using Kind = DorbitFlight::Species;
        const TCHAR* Name = Kind(SpeciesIndex) == Kind::Harbinger ? TEXT("Overlord") :
            Kind(SpeciesIndex) == Kind::ShieldDrone ? TEXT("Skirmisher") : nullptr;
        auto* Mesh = TrialAsset<UStaticMesh>(Name ? Name : UTF8_TO_TCHAR(Stats.model));
        bAssetsReady &= Mesh != nullptr;
        Unit->EmptyOverrideMaterials();
        Unit->SetStaticMesh(Mesh);
        // Clear the shared hull's assault paint when the next wave reuses this slot.
        Unit->SetCustomPrimitiveDataFloat(1, Name ? 1.f : 0.f);
        if (Target.species == Kind::Custodian) Unit->CreateDynamicMaterialInstance(0);
        Unit->SetWorldScale3D(FVector(Stats.scale));
        ContactModels[Id - 1] = SpeciesIndex;
    }
    if (bVisible && Target.species == DorbitFlight::Species::Custodian)
    {
        if (auto* Surface = Cast<UMaterialInstanceDynamic>(Unit->GetMaterial(0)))
        {
            using Phase = DorbitFlight::LancePhase;
            const bool bArmed = Target.available() &&
                (Target.phase == Phase::WindUp || Target.phase == Phase::Locked);
            Surface->SetScalarParameterValue(TEXT("Armed"), bArmed ? 1.f : 0.f);
        }
    }
    Unit->SetVisibility(bVisible);
    if (bVisible) UpdateContactDrive(Target, Position, Facing);
    else
    {
        Unit->SetWorldLocation(Position);
        // Consume every live-to-dead edge, even when the local pulse
        // selects another victim in this snapshot.
        const auto& Flow = Motion[Id - 1];
        if (Flow.bActive && !Flow.bReturning && Flow.Life == Target.life && ContactModels[Id-1] == SpeciesIndex)
            StartBreakup(Id);
        Motion[Id - 1] = {};
    }
    if (Id == LastContactId)
    {
        DressFleet();
        ContactDrives.Flush(*ContactJets);
    }
}

// PresentCombat sends a complete roster before the per-contact poses. Reuse
// the same instance arrays for the whole wave and submit after its last ID.
void AFlightSector::BeginContactFrame(const DorbitFlight::EncounterView& View)
{
    ContactDrives.Reset();
    LastContactId = 0;
    CommandDurability = View.assault.pilots ? DorbitFlight::Assault::durability(View.assault.pilots) : 1.;
    Motion.SetNum(Contacts.Num());
    for (int32 I = 0; I < Contacts.Num(); ++I)
    {
        if (View.contacts[I].id) LastContactId = View.contacts[I].id;
        else
        {
            Contacts[I]->SetVisibility(false);
            Motion[I] = {};
        }
    }
    FVector PilotPosition = FVector::ZeroVector;
    if (auto* PC = GetWorld()->GetFirstPlayerController())
    {
        if (PC->PlayerCameraManager) ContactDrives.Camera = PC->PlayerCameraManager->GetCameraLocation();
        if (auto* Pilot = Cast<AFlightPilot>(PC->GetPawn()))
        {
            bReduceMotion = Pilot->Menu.bReducedMotion;
            PilotPosition = Pilot->Drive.Position();
            if (!Pilot->Drive.Ship.docked && !View.rescue)
                DrawCombatSignals(View, Pilot->Drive.Ship.id, Pilot->Link.IsValid());
        }
    }
    UpdateSites(View, PilotPosition);
    if (!LastContactId) ContactDrives.Flush(*ContactJets);
}

namespace
{
FLinearColor PulseTint(uint32 Ammo)
{
    switch (Ammo)
    {
    case 1: return FLinearColor(.14f, 1.65f, .73f);
    case 2: return FLinearColor(1.95f, .98f, .13f);
    case 3: return FLinearColor(1.51f, .33f, 2.25f);
    default: return FLinearColor(.32f, .92f, 1.84f);
    }
}
}

void AFlightSector::DrawCombatSignals(const DorbitFlight::EncounterView& View, uint32 LocalId, bool bNetwork)
{
    const auto WorldPoint = [](DorbitFlight::Point P) { return FVector(P.x, P.y, P.z); };
    const auto& Signals = View.signals;
    // Dashed warning lanes stay fixed in world space while the pilot moves.
    // Use the existing translucent contact batch with no collision or lights.
    if (Signals.locked)
    {
        const auto& Threat = View.contacts[Signals.locked - 1];
        const auto& Stats = DorbitFlight::ContactCatalog[uint32(Threat.species)];
        const FVector Start = WorldPoint(Signals.origin);
        const float Power = bReduceMotion ? .72f : 1.f - .5f * (Threat.warning / 24.f);
        const FLinearColor Colour = FLinearColor(2.15f, .31f, .042f) * Power;
        for (int32 Lane = 0; Lane < Stats.bolts; ++Lane)
        {
            const FVector Path = WorldPoint(Signals.ends[Lane]) - Start;
            const int32 Count = FMath::Clamp(FMath::CeilToInt(Path.Size() / 1900.), 2, 28);
            const FVector Step = Path / Count;
            for (int32 I = 0; I < Count; ++I)
            {
                const FVector A = Start + Step * (I + .14);
                const FVector B = Start + Step * (I + .86);
                if (FMath::PointDistToSegmentSquared(ContactDrives.Camera, A, B) < 400. * 400.) continue;
                ContactDrives.Connect(A, B, 65., Colour);
            }
        }
    }
    // The local muzzle and the guest escort use the tracked dual-bank rig.
    // Remote beams must never evict a simultaneous local impact.
    if (!bNetwork) return;
    for (const auto& Source : Signals.weapons)
    {
        if (!Source.shooter || Source.shooter == LocalId) continue;
        const auto& Pulse = Source.events[0];
        if (Pulse.target)
        {
            const float Fade = 1.f - float(Signals.tick - Pulse.tick) / 11.f;
            ContactDrives.Connect(WorldPoint(Pulse.muzzle), WorldPoint(Pulse.impact),
                55., PulseTint(Pulse.ammo) * Fade);
        }
        for (uint32 Channel = 1; Channel < Source.events.size(); ++Channel)
        {
            const auto& Volley = Source.events[Channel];
            if (!Volley.active) continue;
            const auto& Unit = View.contacts[Volley.target - 1];
            for (uint32 I = 0; I < Volley.count; ++I)
            {
                if (!(Volley.active & (1u << I))) continue;
                const FVector Tip = WorldPoint(Source.rockets[(Channel == 2 ? 1 : 0) + I]);
                if (FVector::DistSquared(Tip, ContactDrives.Camera) < 300. * 300.) continue;
                const FVector Tail = (Tip - WorldPoint(Unit.position)).GetSafeNormal();
                const FLinearColor GlowTint = Channel == 1 ? FLinearColor(.34f, 1.15f, 2.35f) :
                    Volley.ammo == 4 ? FLinearColor(.12f, 1.8f, 1.4f) : FLinearColor(1.42f, .52f, 2.3f);
                ContactDrives.Append(Tip, Tail, 24., 350., GlowTint);
            }
        }
    }
}

void AFlightSector::UpdateContactDrive(const DorbitFlight::ContactView& Target, const FVector& Position, const FVector& Facing)
{
    auto* Unit = Contacts[Target.id - 1].Get();
    auto& Flow = Motion[Target.id - 1];
    const auto& Spec = DorbitFlight::ContactCatalog[uint32(Target.species)];
    // Wear and emissive seams read the replicated hull fraction. No new
    // material instance is needed for each colour or damage state.
    const double Capacity = Spec.hull * (Target.species == DorbitFlight::Species::Harbinger ? CommandDurability : 1.);
    Unit->SetCustomPrimitiveDataFloat(0, float(FMath::Clamp(1. - Target.hull / Capacity, 0., 1.)));
    const double Dt = GetWorld()->GetDeltaSeconds();
    const FVector Step = Position - Unit->GetComponentLocation();
    const double SpeedLimit = FMath::Max(1., Spec.pursuit);
    FRotator Rotation = Facing.Rotation();
    if (!Flow.bActive || Target.life != Flow.Life || Dt <= 0. || Dt > .25 ||
        Step.SizeSquared() > FMath::Square(350. + 4. * SpeedLimit * Dt))
    {
        // Do not turn a respawn, sector jump or server correction into thrust.
        Flow = {};
        Flow.bActive = true;
        Flow.Life = Target.life;
    }
    else
    {
        const FVector Velocity = Rotation.UnrotateVector(Step) / Dt;
        const double Speed = FMath::Max(Velocity.X, Velocity.Size() * .6);
        const double Settle = 1. - FMath::Exp(-9. * Dt);
        const double Burn = FMath::Clamp((Speed - Flow.Speed) * Settle / (2200. * Dt), 0., 1.);
        Flow.Speed += (Speed - Flow.Speed) * Settle;
        const double Power = FMath::Clamp(.12 + .58 * Flow.Speed / SpeedLimit + .5 * Burn, .12, 1.);
        Flow.Throttle += (Power - Flow.Throttle) * (1. - FMath::Exp((Power > Flow.Throttle ? -8. : -3.) * Dt));
        const double Turn = Rotation.UnrotateVector(Unit->GetForwardVector()).Y / Dt;
        const double Side = FMath::Clamp(Velocity.Y / SpeedLimit, -1., 1.);
        Flow.Bank += (FMath::Clamp(14. * Turn - 10. * Side, -32., 32.) - Flow.Bank) * Settle;
        Flow.Slip += (FMath::Clamp(-.17 * Turn - .12 * Side, -.3, .3) - Flow.Slip) * Settle;
    }
    // Only the authored gallery banks the first Sentinel independently of
    // the server. Rolling around X preserves every other firing direction.
    Rotation.Roll = bReduceMotion ? 0. : Flow.Bank;
    if (bGallery && !VisibleSector && Target.id == 1) Unit->SetWorldLocation(Position);
    else Unit->SetWorldLocationAndRotation(Position, Rotation);

    // A withdrawn patrol still flies home. It no longer projects warnings
    // or weapons. Trace each actual incoming bolt, including the outer fan.
    Flow.Health = Target.hull / Capacity;
    Flow.bReturning = Target.returning != 0;
    if (Flow.bReturning && Target.id == ImpactTarget && PulseAge < 3.f) ClearPulse();
    const uint32 Incoming = Target.available() ? Target.incoming : 0;
    if (Incoming)
    {
        Flow.Bolts.SetNum(DorbitFlight::MaxBolts);
        for (uint32 I = 0; I < DorbitFlight::MaxBolts; ++I)
        {
            if (!(Incoming & (1u << I))) continue;
            const auto& Point = Target.bolts[I];
            const FVector Aim(Point.x, Point.y, Point.z);
            FVector& Tip = Flow.Bolts[I];
            const bool bTracked = (Flow.Incoming & (1u << I)) && FVector::DistSquared(Aim, Tip) < 5000. * 5000.;
            Tip = bTracked ? FMath::VInterpTo(Tip, Aim, Dt, 35.) : Aim;
            const double Range = FVector::Dist(ContactDrives.Camera, Tip);
            if (Range < 260.) continue;
            const float Fade = float(FMath::SmoothStep(260., 680., Range));
            ContactDrives.Bolt(Position, Tip, Fade);
        }
    }
    Flow.Incoming = Incoming;
    const double Distance = FVector::Dist(ContactDrives.Camera, Position);
    if (Distance > 150000.) return;
    const auto& Layout = DorbitFlight::AlienDrive::forModel(Target.species);
    const auto& Pose = Unit->GetComponentTransform();
    const FVector Axis = Pose.TransformVectorNoScale(FVector(-1., bReduceMotion ? 0. : Flow.Slip, 0.)).GetSafeNormal();
    const auto RGB = Layout.color;
    const FLinearColor Hue = FLinearColor::FromSRGBColor(FColor(uint8(RGB >> 16), uint8(RGB >> 8), uint8(RGB)));
    const float Power = float((.23 + Flow.Throttle) * (1. - FMath::SmoothStep(110000., 150000., Distance)));
    for (const auto& Port : Layout.ports)
    {
        if (!Port.radius) break;
        const FVector Origin = Pose.TransformPosition(FVector(Port.x, Port.y, Port.z));
        const double Radius = Port.radius * Spec.scale;
        ContactDrives.Append(Origin, Axis, Radius, Radius * Layout.reach * Flow.Throttle, Hue * Power);
    }
}

void AFlightSector::ShowAssault(const DorbitFlight::EncounterView& View, bool bRefresh)
{
    if (bRefresh && !VisibleSector && View.contacts[DorbitFlight::WorldContacts].id)
    {
        while (Contacts.Num() < int32(DorbitFlight::FleetContacts))
            Contacts.Add(Model(TEXT("Scout"), FVector::ZeroVector, 1.));
        while (ContactModels.Num() < Contacts.Num()) ContactModels.Add(MAX_uint32);
    }
    BeginContactFrame(View);
}

void AFlightSector::ShowMemory(const FVector& Centre, bool bVisible)
{
    if (bVisible && MemoryFragments.IsEmpty())
    {
        for (int32 I = 0; I < 9; ++I)
        {
            auto* Fragment = Glow(TEXT("/Engine/BasicShapes/Sphere.Sphere"),
                FLinearColor(1.f, .58f, .055f), TEXT("M_Beacon"));
            Fragment->SetWorldScale3D(FVector(.75, .75, 2.8));
            MemoryFragments.Add(Fragment);
        }
    }
    const double Phase = GetWorld()->GetTimeSeconds() * .7;
    for (int32 I = 0; I < MemoryFragments.Num(); ++I)
    {
        auto* Fragment = MemoryFragments[I].Get();
        Fragment->SetVisibility(bVisible);
        if (!bVisible) continue;
        const double Angle = I * 2.4 + Phase;
        const double Radius = 330. + 160. * (I % 3);
        const FVector Offset(Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle), 140. * (I - 4));
        Fragment->SetWorldLocationAndRotation(Centre + Offset, FRotator(Angle * 40., I * 50., Phase * 60.));
    }
}

void AFlightSector::RefreshContactModels()
{
    // ShowSector calls this once on entry, including cached return visits.
    // Vashar and Sylith replace the opaque colony with distant sky features.
    if (SkySurface) SkySurface->SetScalarParameterValue(TEXT("SectorId"), float(VisibleSector));
    Colony->SetVisibility(VisibleSector != 4 && VisibleSector != 6);
    const int32 Count = int32(DorbitFlight::rosterSize(VisibleSector));
    while (Contacts.Num() < Count)
        Contacts.Add(Model(TEXT("Scout"), FVector::ZeroVector, 1.));
    while (ContactModels.Num() < Contacts.Num()) ContactModels.Add(MAX_uint32);
    for (auto& Contact : Contacts) Contact->SetVisibility(false);
    ClearSites();
    Motion.Reset();
    ContactJets->ClearInstances();
}

void AFlightSector::ResetTargets()
{
#if WITH_EDITOR
    if (PreviewRun) return;
#endif
    Motion.Reset();
    ContactJets->ClearInstances();
    ClearSites();
    for (int32 I = 0; I < Contacts.Num(); ++I) Contacts[I]->SetVisibility(!VisibleSector && I < int32(DorbitFlight::ContactCount));
    ClearCombatFX();
    ShotIndex = 0;
}

void AFlightSector::SetDrive(const UStaticMeshComponent& Hull, uint32 HullIndex, float Power, bool bBoost)
{
    const auto Ports = GetExhausts(HullIndex);
    if (!Hull.IsVisible() || !Hull.GetStaticMesh() || Ports.IsEmpty() || Jets.IsEmpty())
    {
        Throttle = 0.f;
        for (const auto& Jet : Jets) Jet->SetVisibility(false);
        if (ExhaustLight) ExhaustLight->SetIntensity(0.f);
        return;
    }
    const FTransform& HullTransform = Hull.GetComponentTransform();
    float Demand = bBoost ? 1.f : FMath::Min(Power * .46f, .55f);
    if (const auto* Pilot = Cast<AFlightPilot>(Hull.GetOwner()))
    {
        const double Forward = FVector::DotProduct(Pilot->Drive.Velocity(), Hull.GetForwardVector());
        if (Pilot->Drive.Ship.cruising) Demand = FMath::Max(Demand, .30f);
        // Keep only the hot grille while reversing. A hard cut on rescue
        // prevents the previous boost from flashing across a fresh hull.
        Demand *= float(1. - FMath::SmoothStep(100., 1000., -Forward));
    }
    const auto Profile = DorbitFlight::Exhaust::ForHull(HullIndex);
    auto Linear = [](unsigned RGB)
    {
        return FLinearColor::FromSRGBColor(FColor(uint8(RGB >> 16), uint8(RGB >> 8), uint8(RGB)));
    };
    const float Response = Demand > Throttle ? Profile.Rise : Profile.Fall;
    Throttle += (Demand - Throttle) * (1.f - FMath::Exp(-Response * GetWorld()->GetDeltaSeconds()));
    // Cruise tops out at .55. Use the filtered upper range for boost heat
    // so the lens cools with its jet when the pilot releases the key.
    const float Boost = FMath::SmoothStep(.55f, 1.f, Throttle);
    const float Thrust = FMath::Max(.12f, Throttle);
    const FLinearColor Hot(.342f, .787f, 1.f);
    const auto Ion = Linear(Profile.Ion);
    const auto Lens = FMath::Lerp(Linear(Profile.Lens), Hot, .18f + .28f * Boost);
    FVector Centre = FVector::ZeroVector;
    double MaxRadius = 0.;
    for (int32 I = 0; I < Jets.Num(); ++I)
    {
        const bool bActive = Ports.IsValidIndex(I);
        Jets[I]->SetVisibility(bActive);
        if (!bActive) continue;
        const auto& Port = Ports[I];
        Centre += Port.Origin;
        MaxRadius = FMath::Max(MaxRadius, double(Port.Radius));
        const double Length = Profile.Extent(Port.Radius, Thrust, Boost);
        const FVector Nozzle = Port.Origin - FVector(.5 * Length, 0., 0.);
        // The sphere encloses both the aperture and the expanding gas. The
        // shader measures each in the banked nozzle frame, in centimetres.
        Jets[I]->SetWorldTransform(FTransform(HullTransform.GetRotation(),
            HullTransform.TransformPosition(Nozzle), FVector(Length + 8. * Port.Radius,
                6. * Port.Radius, 6. * Port.Radius) * .01));
        if (auto* Surface = Cast<UMaterialInstanceDynamic>(Jets[I]->GetMaterial(0)))
        {
            Surface->SetVectorParameterValue(TEXT("Axis"), DirectionColor(-HullTransform.GetUnitAxis(EAxis::X)));
            Surface->SetVectorParameterValue(TEXT("Lateral"), DirectionColor(HullTransform.GetUnitAxis(EAxis::Y)));
            Surface->SetVectorParameterValue(TEXT("Gas"), Ion);
            Surface->SetVectorParameterValue(TEXT("Lens"), Lens);
            Surface->SetVectorParameterValue(TEXT("Shape"), FLinearColor(Profile.Width, Profile.Height, Profile.NeckPower));
            Surface->SetVectorParameterValue(TEXT("Drive"), FLinearColor(Thrust, Boost, float(Profile.Shape)));
            Surface->SetScalarParameterValue(TEXT("Seed"), bReduceMotion ? -1.f : I * .37f);
            Surface->SetScalarParameterValue(TEXT("Extent"), Length);
            Surface->SetScalarParameterValue(TEXT("Radius"), Port.Radius);
        }
    }
    ExhaustLight->SetWorldLocation(HullTransform.TransformPosition(Centre / Ports.Num() - FVector(MaxRadius * 2., 0., 0.)));
    ExhaustLight->SetLightColor(FMath::Lerp(Ion, Hot, .18f + .28f * Boost));
    ExhaustLight->SetIntensity(32.f + 235.f * Throttle);
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDorbitExhaustTest, "Dorbit.Flight.Exhaust",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FDorbitExhaustTest::RunTest(const FString& Parameters)
{
    using namespace DorbitFlight;
    const auto Slot = Exhaust::ForHull(Waymark);
    TestTrue(TEXT("Waymark has a flat slot"), Slot.Shape == Exhaust::Aperture::Slot && Slot.Width > 2.f * Slot.Height);
    TestTrue(TEXT("Waymark boost neck in centimetres"), FMath::IsNearlyEqual(Slot.Extent(14., 1., 1.), 218.4, .001));
    const auto Reactor = Exhaust::ForHull(shipModel("aegis"));
    const auto Watchpost = Exhaust::ForHull(shipModel("defcom"));
    TestTrue(TEXT("Reactor lenses differ while the gas matches"), Reactor.Ion == Watchpost.Ion && Reactor.Lens != Watchpost.Lens);
    const auto Driftward = Exhaust::ForHull(shipModel("yamato"));
    TestTrue(TEXT("Driftward's lower pair has shorter amber plumes"), Driftward.Ion == 0xff922c &&
        Driftward.Extent(7., 1., 1.) < Driftward.Extent(13.5, 1., 1.));
    return true;
}
#endif

namespace
{
UInstancedStaticMeshComponent* EffectBatch(AActor& Owner, UStaticMesh* Mesh, UMaterialInterface* Surface, int32 Channels)
{
    auto* Part = NewObject<UInstancedStaticMeshComponent>(&Owner);
    Part->SetStaticMesh(Mesh);
    Part->SetMaterial(0, Surface);
    Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Part->SetGenerateOverlapEvents(false);
    Part->SetCastShadow(false);
    Part->SetCanEverAffectNavigation(false);
    Part->SetNumCustomDataFloats(Channels);
    Part->RegisterComponent();
    return Part;
}
}

UInstancedStaticMeshComponent* AFlightSector::NewRemoteJets(AActor& PilotActor) const
{
    // Share the resident plane and material. A separate batch lets network
    // disconnects clear the wing without disturbing the encounter.
    if (!ContactJets || !ContactJets->GetStaticMesh() || !ContactJets->GetMaterial(0)) return nullptr;
    return EffectBatch(PilotActor, ContactJets->GetStaticMesh(), ContactJets->GetMaterial(0), 3);
}

void AFlightSector::BuildCombatFX()
{
    const TCHAR* Plane = TEXT("/Engine/BasicShapes/Plane.Plane");
    Shield = Glow(TEXT("/Engine/BasicShapes/Sphere.Sphere"), FLinearColor(.06f,1.7f,4.6f), TEXT("M_Shield"));
    Shield->SetWorldScale3D(FVector(9.3));
    for (int32 I = 0; I < 2; ++I)
        Beams.Add(Glow(Plane, FLinearColor(.32f,.92f,1.84f)));
    Strike = Glow(Plane, FLinearColor::White, TEXT("M_Strike"));
    for (int32 I = 0; I < 2; ++I)
        Muzzles.Add(Glow(Plane, FLinearColor(.16f,.66f,1.8f), TEXT("M_Strike")));
    for (int32 I = 0; I < FlightBreakup::Capacity; ++I)
    {
        auto* Wreck = Model(Plane, FVector::ZeroVector, 1.);
        Wreck->SetCastShadow(false);
        Wrecks.Add(Wreck);
        auto* Flare = Glow(Plane, FLinearColor(1.f,.38f,.06f), TEXT("M_Strike"));
        Flare->SetTranslucentSortPriority(1);
        CastChecked<UMaterialInstanceDynamic>(Flare->GetMaterial(0))->SetScalarParameterValue(TEXT("Kill"), 1.f);
        Flares.Add(Flare);
    }
    BlastLight = Lamp(FVector::ZeroVector, FLinearColor::FromSRGBColor(FColor(255,160,74)), 1000.f, 0);
    // A broad source inside the gas, without a singularity on nearby plates.
    BlastLight->SetUseInverseSquaredFalloff(false);
    BlastLight->SetLightFalloffExponent(2.f);
    Flash = Lamp(FVector::ZeroVector, FLinearColor::White, 1900.f, 0);
    MuzzleLight = Lamp(FVector::ZeroVector, FLinearColor(.07f,.54f,1.f), 520.f, 0);

    auto Batch = [this](UStaticMesh* Mesh, const TCHAR* Name, int32 Channels = 1)
    {
        auto* Surface = TrialAsset<UMaterialInterface>(Name);
        bAssetsReady &= Mesh && Surface;
        return EffectBatch(*this, Mesh, Surface, Channels);
    };
    ContactJets = Batch(Beams[0]->GetStaticMesh(), TEXT("M_AlienDrive"), 3);
    Clouds = Batch(Beams[0]->GetStaticMesh(), TEXT("M_Detonation"), 6);
    Embers = Batch(Beams[0]->GetStaticMesh(), TEXT("M_BlastSpark"));
    Embers->SetTranslucentSortPriority(1);
    Transit = Batch(Beams[0]->GetStaticMesh(), TEXT("M_Tracer"));
    Tracers = Batch(Beams[0]->GetStaticMesh(), TEXT("M_Tracer"));
    ShieldCells = Batch(Beams[0]->GetStaticMesh(), TEXT("M_ShieldCell"));
    for (const TCHAR* Shape : {TEXT("HullFin"), TEXT("HullWedge"), TEXT("HullKeel")})
        Shrapnel.Add(Batch(TrialAsset<UStaticMesh>(Shape), TEXT("M_Spall")));
    ClearCombatFX();
}

void AFlightSector::ClearPulse()
{
    PulseAge = 3.f;
    bShieldStrike = bShieldBreak = bDetonating = false;
    Flash->SetIntensity(0);
    MuzzleLight->SetIntensity(0);
    for (auto& Beam : Beams) Beam->SetVisibility(false);
    ShieldCells->ClearInstances();
    Shield->SetVisibility(false);
    Strike->SetVisibility(false);
    for (auto& Muzzle : Muzzles) Muzzle->SetVisibility(false);
    Tracers->ClearInstances();
    bBarrierHit = false;
    Fragments.Reset();
}

namespace
{
constexpr float ShieldBreachDelay = .09f;
const FLinearColor HullFlashColor = FLinearColor::FromSRGBColor(FColor(255,175,80));
}

void AFlightSector::FireLaser(uint32 Id, const FVector& Start, const FVector& End, EFlightImpact Impact, bool bLocalShot, uint32 Ammo)
{
    if (Motion.IsValidIndex(Id - 1) && Motion[Id - 1].bReturning) return;
    ClearPulse();
    ImpactTarget = Id;
    const auto* Unit = Contacts[Id - 1].Get();
    const auto& Pose = Unit->GetComponentTransform();
    const double Size = Pose.GetScale3D().X;
    const auto Model = ContactModels[Id - 1];
    const auto& Shape = DorbitFlight::AlienDrive::forModel(Model < std::size(DorbitFlight::ContactCatalog)
        ? DorbitFlight::Species(Model) : DorbitFlight::Species::Sentinel);
    bShowBeams = bLocalShot;
    if (bShowBeams)
    {
        const FLinearColor Light = PulseTint(Ammo);
        for (auto& Beam : Beams)
            CastChecked<UMaterialInstanceDynamic>(Beam->GetMaterial(0))->SetVectorParameterValue(TEXT("Tint"), Light);
        MuzzleLight->SetLightColor(Light);
    }
    ImpactNormal = (Start - End).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
    LocalImpact = Pose.InverseTransformVectorNoScale(ImpactNormal);
    // Intersect the ray with the authored ellipsoid, then with the hull.
    // These are cosmetic offsets. Collision and weapon range stay server-side.
    ShieldAxes = FVector(Shape.shield.x, Shape.shield.y, Shape.shield.z) * Size;
    bBarrierHit = Model == uint32(DorbitFlight::Species::Harbinger) && Barrier && Barrier->IsVisible() &&
        Impact == EFlightImpact::Shield;
    if (bBarrierHit)
    {
        ShieldAxes = FVector(5800.);
        auto* Field = CastChecked<UMaterialInstanceDynamic>(Barrier->GetMaterial(0));
        Field->SetVectorParameterValue(TEXT("Hit"), DirectionColor(ImpactNormal));
        Field->SetScalarParameterValue(TEXT("Age"), 0.f);
    }
    const FVector Ray = LocalImpact / ShieldAxes;
    ShieldReach = 1. / Ray.Size();
    ShieldHit = Ray * ShieldReach;
    Shield->SetWorldScale3D(ShieldAxes * .02);
    FVector Body = ShieldAxes * .63;
    if (Shape.hull.x > 0) Body = FVector(Shape.hull.x, Shape.hull.y, Shape.hull.z) * Size;
    else if (const UStaticMesh* Mesh = Unit->GetStaticMesh())
    {
        const FBoxSphereBounds Bounds = Mesh->GetBounds();
        Body = (Bounds.BoxExtent + Bounds.Origin.GetAbs()) * Size;
    }
    HullReach = FMath::Min(ShieldReach, 8. + 1. / (LocalImpact / Body.ComponentMax(FVector(1.))).Size());
    // Bound the screen coverage and lighting cost for very large bosses.
    ImpactScale = FMath::Clamp(FMath::Sqrt(Size / 1.15), .85, 1.75);
    bShieldBreak = Impact == EFlightImpact::ShieldBreak;
    bShieldStrike = bShieldBreak || Impact == EFlightImpact::Shield;
    bDetonating = Impact == EFlightImpact::Destruction;
    BurstCenter = bDetonating ? End : End + ImpactNormal * (bShieldStrike ? ShieldReach : HullReach);
    Shield->SetVisibility(bShieldStrike && !bBarrierHit);
    CastChecked<UMaterialInstanceDynamic>(Shield->GetMaterial(0))->SetVectorParameterValue(
        TEXT("Hit"), DirectionColor(ShieldHit));
    const FLinearColor Color = bShieldStrike ? FLinearColor(.07f,.52f,1.f) : HullFlashColor;
    FlashPower = bDetonating ? 0.f : 4200.f * float(ImpactScale);
    if (bReduceMotion) FlashPower *= .45f;
    Flash->SetLightColor(Color);
    auto* Surface = CastChecked<UMaterialInstanceDynamic>(Strike->GetMaterial(0));
    Surface->SetVectorParameterValue(TEXT("Tint"), Color);

    // Independent fans of related velocities read as jets from separate ruptures.
    FRandomStream Random(7319 + ++ShotIndex);
    FVector U, V;
    ImpactNormal.FindBestAxisVectors(U, V);
    const int32 Fans = bDetonating ? 0 : bReduceMotion ? 1 : (bShieldBreak ? 8 : (bShieldStrike ? 3 : 5));
    const float Phase = Random.FRandRange(0.f, 2.f * PI);
    for (int32 Fan = 0; Fan < Fans; ++Fan)
    {
        const float Angle = Phase + Fan * 2.f * PI / Fans + Random.FRandRange(-.35f,.35f);
        const FVector Across = U * FMath::Cos(Angle) + V * FMath::Sin(Angle);
        const FVector Direction = (Across + ImpactNormal * Random.FRandRange(.12f,.84f)).GetSafeNormal();
        const float Speed = Random.FRandRange(.48f,1.f) * 4100.f * float(ImpactScale);
        const FVector Origin = BurstCenter + Across * 15.;
        const int32 Count = Random.RandRange(4, 9);
        for (int32 I = 0; I < Count; ++I)
        {
            const FVector Velocity = (Direction + Random.VRand() * (I % 3 ? .13 : .47)) * Speed * Random.FRandRange(.32f,1.2f);
            Fragments.Add(FEjecta{Origin, Velocity, float(Random.FRandRange(0.,.034)), float(Random.FRandRange(.16,.38)),
                float(Random.FRandRange(7.,20.)), float(Random.FRandRange(.021,.071))});
        }
    }
    UpdateCombatFX(0.f);
}

void AFlightSector::TrackLaser(const FVector& Start, const FVector& HullRight)
{
    if (!bShowBeams || PulseAge >= .18f) return;
    const FVector Target = bDetonating ? BurstCenter : TargetPosition(ImpactTarget);
    const FVector Delta = Target - Start;
    const double Distance = Delta.Size();
    const double Radius = bShieldStrike && !(bShieldBreak && PulseAge >= ShieldBreachDelay) ? ShieldReach : HullReach;
    for (auto& Beam : Beams) Beam->SetVisibility(Distance > Radius);
    if (Distance <= Radius)
    {
        for (auto& Muzzle : Muzzles) Muzzle->SetVisibility(false);
        return;
    }
    const FVector Surface = bDetonating ? Target + ImpactNormal * Radius :
        Target + Contacts[ImpactTarget-1]->GetComponentQuat().RotateVector(LocalImpact) * Radius;
    const FVector Path = Surface - Start;
    // Keep a consistent core and halo even when looking nearly down the beam.
    auto* PC = GetWorld()->GetFirstPlayerController();
    if (!PC || !PC->PlayerCameraManager) return;
    const FVector Eye = PC->PlayerCameraManager->GetCameraLocation();
    // Both banks follow the hull's roll and converge at the original aim point.
    for (int32 I = 0; I < Beams.Num(); ++I)
    {
        const FVector Offset = HullRight * (I ? 102. : -102.);
        const FVector Ray = Path - Offset;
        const FVector Port = Start + Offset + Ray.GetSafeNormal() * 47.;
        const FQuat Bloom = FRotationMatrix::MakeFromZX(Eye - Port, HullRight).ToQuat();
        Muzzles[I]->SetWorldTransform(FTransform(Bloom, Port, FVector(1.7,1.7,1.)));
        const FQuat Facing = FRotationMatrix::MakeFromXZ(Ray, Eye - Start - Offset).ToQuat();
        Beams[I]->SetWorldTransform(FTransform(Facing, Start + Offset + Ray * .5, FVector(Ray.Size() * .01, .49, 1.)));
    }
    MuzzleLight->SetWorldLocation(Start + Path.GetSafeNormal() * 194.);
}

void AFlightSector::ScatterShield(float Age)
{
    // Sample the same hex lattice as M_Shield and lift its cells off the
    // unit sphere before applying the shield's axes and current bank.
    const FVector U = FVector::CrossProduct(ShieldHit, FMath::Abs(ShieldHit.Z) < .94 ?
        FVector::UpVector : FVector::RightVector).GetSafeNormal();
    const FVector V = FVector::CrossProduct(ShieldHit, U);
    const FQuat Frame = Shield->GetComponentQuat();
    const double Pitch = FMath::Sqrt((ShieldAxes * U).Size() * (ShieldAxes * V).Size()) / 415.;
    FRandomStream Random(375 + ShotIndex);
    const bool bNew = ShieldCells->GetInstanceCount() == 0;
    ParticleTransforms.Reset();
    for (int32 Row = -4; Row <= 4; ++Row)
    {
        for (int32 Col = -4; Col <= 4; ++Col)
        {
            const FVector Offset = (U * (Col + .5 * (Row & 1)) + V * (.8660254 * Row)) / 4.15;
            const double R = Offset.Size();
            if (R > .88 || R < .36) continue;
            const FVector Cell = Offset + ShieldHit * FMath::Sqrt(1. - R*R);
            const FVector Normal = Frame.RotateVector((Cell / ShieldAxes).GetSafeNormal());
            const double T = FMath::Max(0., Age - .063 * R);
            const FVector Drift = (Normal + Frame.RotateVector(Offset)) * Random.FRandRange(630.,1430.) + Random.VRand() * 335.;
            // Peel the two banks away from the breach along the tilted seam.
            const double Bank = FVector::DotProduct(Offset, V + U * .26) < 0. ? -1. : 1.;
            const double Peel = bReduceMotion ? 0. : .74 * Bank * (1. - FMath::Square(1. - T / .65));
            const FVector Pos = TargetPosition(ImpactTarget) + Frame.RotateVector((Cell + V * Peel) * ShieldAxes) + Drift * T;
            const FQuat Spin(Random.VRand(), T * Random.FRandRange(-15.,15.));
            const FQuat Rest = FRotationMatrix::MakeFromZX(Normal, Frame.RotateVector(U * ShieldAxes)).ToQuat();
            const double Scale = Pitch * (1.-.94*FMath::SmoothStep(.11,.41,T));
            ParticleTransforms.Emplace(Spin * Rest, Pos, FVector(Scale));
            if (!bNew)
                ShieldCells->SetCustomDataValue(ParticleTransforms.Num()-1, 0,
                    FMath::SmoothStep(0.,.04,T) * (1.-FMath::SmoothStep(.06,.32,T)), false);
        }
    }
    if (bNew) ShieldCells->AddInstances(ParticleTransforms, false, true, false);
    else ShieldCells->BatchUpdateInstancesTransforms(0, ParticleTransforms, true, true, true);
}

void AFlightSector::UpdateCombatFX(float Age)
{
    const bool bBreach = bShieldBreak && Age >= ShieldBreachDelay;
    if (bBreach && PulseAge < ShieldBreachDelay)
    {
        Flash->SetLightColor(HullFlashColor);
        CastChecked<UMaterialInstanceDynamic>(Strike->GetMaterial(0))->SetVectorParameterValue(TEXT("Tint"), HullFlashColor);
    }
    PulseAge = Age;
    if (Age >= (bDetonating ? 2.4f : .41f))
    {
        ClearPulse();
        return;
    }
    auto* PC = GetWorld()->GetFirstPlayerController();
    if (!PC || !PC->PlayerCameraManager) return;
    const FVector Eye = PC->PlayerCameraManager->GetCameraLocation();
    const bool bAtShield = bShieldStrike && !bBreach;
    // Restart only the hull flash. Reduced motion keeps a single fading pulse.
    const bool bSecondFlash = bBreach && !bReduceMotion;
    const float FlashAge = bSecondFlash ? Age - ShieldBreachDelay : Age;
    const FQuat Frame = Contacts[ImpactTarget - 1]->GetComponentQuat();
    const FVector Contact = bDetonating ? BurstCenter + ImpactNormal * HullReach : TargetPosition(ImpactTarget) +
        Frame.RotateVector(LocalImpact) * (bAtShield ? ShieldReach : HullReach);
    Flash->SetWorldLocation(Contact);
    Flash->SetIntensity(FlashAge < .14f ? FlashPower * FMath::Exp(-FlashAge * 28.f) : 0.f);
    MuzzleLight->SetIntensity(bShowBeams && !bReduceMotion ? 930.f * FMath::Exp(-Age * 26.f) : 0.f);
    auto SetAge = [](UStaticMeshComponent* Effect, float T)
    {
        Effect->SetVisibility(T >= 0.f && T < 1.f);
        if (Effect->IsVisible())
            CastChecked<UMaterialInstanceDynamic>(Effect->GetMaterial(0))->SetScalarParameterValue(TEXT("Age"), T);
    };
    for (auto& Beam : Beams) SetAge(Beam, bShowBeams ? Age / .18f : 1.f);
    for (auto& Muzzle : Muzzles) SetAge(Muzzle, bShowBeams && !bReduceMotion ? Age / .115f : 1.f);
    if (bShieldStrike && !bBarrierHit)
    {
        Shield->SetWorldLocationAndRotation(TargetPosition(ImpactTarget), Frame);
        SetAge(Shield, Age / (bShieldBreak ? ShieldBreachDelay : .38f));
        if (bShieldBreak) ScatterShield(Age);
    }
    const FVector Right = PC->PlayerCameraManager->GetCameraRotation().RotateVector(FVector::RightVector);
    const FQuat View = FRotationMatrix::MakeFromZX(Eye - Contact, Right).ToQuat();
    const float Span = float(ImpactScale) * (bAtShield ? 9.f : 11.f);
    Strike->SetWorldTransform(FTransform(View, Contact, FVector(Span, Span, 1.)));
    SetAge(Strike, FlashAge / (bSecondFlash ? .18f : .24f));

    const bool bNewTracers = Tracers->GetInstanceCount() == 0;
    bool bTracersRemaining = false;
    ParticleTransforms.Reset();
    for (int32 I = 0; I < Fragments.Num(); ++I)
    {
        const FEjecta& Piece = Fragments[I];
        const float T = Age - Piece.Delay;
        bTracersRemaining |= T < Piece.Lifetime;
        const FVector Tip = Piece.Origin + Piece.Velocity * FMath::Clamp(T, 0.f, Piece.Lifetime);
        const float Heat = (1.f - T / Piece.Lifetime) * FMath::SmoothStep(270., 740., FVector::Dist(Eye, Tip));
        const FVector Axis = Piece.Velocity.GetSafeNormal();
        const double Trail = bShieldStrike ? Piece.TrailSeconds : Piece.TrailSeconds * 1.65;
        const double Length = 24. + Piece.Velocity.Size() * FMath::Min(double(FMath::Max(T,0.f)),Trail) * FMath::Max(Heat,0.f);
        const bool bLive = T >= 0.f && Heat > 0.f;
        ParticleTransforms.Emplace(FRotationMatrix::MakeFromXZ(Axis, Eye - Tip).ToQuat(),
            Tip - Axis * (.5 * Length), bLive ? FVector(Length * .01, Piece.Size * .01, 1.) : FVector(.0001));
        if (!bNewTracers) Tracers->SetCustomDataValue(I, 0, bLive ? (bShieldStrike ? -Heat : Heat) : 0.f, false);
    }
    if (!bTracersRemaining)
    {
        if (!bNewTracers) Tracers->ClearInstances();
        Fragments.Reset();
    }
    else if (bNewTracers) Tracers->AddInstances(ParticleTransforms, false, true, false);
    else Tracers->BatchUpdateInstancesTransforms(0, ParticleTransforms, true, true, true);
}

void AFlightSector::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    TimeInFlight += DeltaSeconds;
#if WITH_EDITOR
    if (PreviewRun) return TickMenuPreview();
#endif
    if (VisibleSector == 0)
    {
        UpdateField();
        if (Sweep && !DishRim.IsEmpty())
        {
            const int32 Index = int32(FMath::Frac(TimeInFlight * .48f) * DishRim.Num()) % DishRim.Num();
            Sweep->SetWorldLocation(DishRim[Index]);
        }
        if (bGallery)
        {
            const double Phase = TimeInFlight * .37;
            Contacts[0]->SetWorldRotation(FRotator(3 * FMath::Sin(Phase), 180 + 18 * FMath::Sin(Phase), -9 * FMath::Cos(Phase)));
        }
        for (int32 I = 0; I < Spinning.Num(); ++I)
        {
            const double Rate = (I % 2 ? .77 : -.56) * DeltaSeconds;
            Spinning[I]->AddLocalRotation(FRotator(Rate * .56, Rate, Rate * .3));
        }
    }
    UpdateBreakup(DeltaSeconds);
    if (PulseAge < 3.f) UpdateCombatFX(PulseAge + DeltaSeconds);
    APlayerController* PC = GetWorld()->GetFirstPlayerController();
    if (SkySurface && PC && PC->PlayerCameraManager)
    {
        const FVector Camera = PC->PlayerCameraManager->GetCameraLocation();
        Drift(Camera, PC->PlayerCameraManager->GetCameraRotation(), DeltaSeconds);
        const auto* Pilot = Cast<AFlightPilot>(PC->GetPawn());
        TransitStreaks(Camera, PC->PlayerCameraManager->GetCameraRotation(), Pilot ? Pilot->Drive.Ship.jumpCooldown : 0);
        Sky->SetWorldLocation(Camera);
        const FVector Offset = (MapPoint(FVector::ZeroVector) - Camera) * .003;
        SkySurface->SetVectorParameterValue(TEXT("PlanetOffset"), DirectionColor((PlanetOffset + Offset) * PlanetScale));
        SkySurface->SetVectorParameterValue(TEXT("MoonOffset"), DirectionColor(MoonOffset + Offset));
    }
#if WITH_EDITOR
    uint64 ConsoleRun = 0;
    if (bMenuCheck && FParse::Value(FCommandLine::Get(),TEXT("DorbitMenuGallery="),ConsoleRun))
        return CheckMenuGallery(ConsoleRun);
#endif
    if (bTest) RunSmokeTest();
#if !UE_BUILD_SHIPPING
    else if (bMenuCheck && FParse::Param(FCommandLine::Get(),TEXT("DorbitPreferences"))) CheckPreferences();
    else if (bMenuCheck && FParse::Param(FCommandLine::Get(),TEXT("DorbitServices"))) CheckServices();
#endif
    else if (bMenuCheck) CheckLaunchMenu();
    else if (bCrew) CheckCrew();
    else if (bCheckRoutes) CheckRoutes();
    else if (bJourney || bReturning) CheckUpgrade();
}

void AFlightSector::CheckLaunchMenu()
{
    using Page = FFlightLaunch::EPage;
    auto* PC = GetWorld()->GetFirstPlayerController();
    auto* Pilot = PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    if (TimeInFlight > 35.f)
    {
        UE_LOG(LogFlightTrial, Error, TEXT("Menu check timed out at step %d"), MenuStep);
        FPlatformMisc::RequestExit(false);
        return;
    }
    if (!Pilot || TimeInFlight < .8f + MenuStep * .25f) return;
    const auto Key = [&](FKey Name, bool bDown = true)
    {
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(Name, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
    };
    const auto Capture = [](const TCHAR* Name)
    {
        FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / Name), false, false);
    };
    const auto& Menu = Pilot->MainMenu;
    // Expiry uses real time. Once the deadline passes, fixed-step input may
    // be several seconds behind. Leave the normal processing interval for
    // each key transition and its associated menu action.
    if (MenuStep >= 68 && Waiting > 0) { --Waiting; return; }
    if (MenuStep >= 61 && MenuStep <= 80 && !Waiting)
        UE_LOG(LogFlightTrial, Display, TEXT("DORBIT_RECOVERY step=%d passed=%d page=%d row=%d writer=%d console=%d docked=%d"),
            MenuStep, int32(bAssetsReady), int32(Menu.Page), Menu.Row, int32(Pilot->CanResetGuest()),
            int32(Pilot->FirstFlight.InConsole()), int32(Pilot->Drive.Ship.docked));
    if (MenuStep >= 68) Waiting = 14;
    switch (MenuStep++)
    {
    case 0:
        bAssetsReady &= Menu.Page == Page::Home && !Pilot->Guest && !Pilot->Link && Pilot->Menu.Path.IsEmpty();
        Capture(TEXT("MainMenu.png"));
        PC->SetMouseLocation(960, 540);
        Key(EKeys::W);
        Key(EKeys::N);
        break;
    case 1:
        Key(EKeys::W, false);
        Key(EKeys::N, false);
        Key(EKeys::Gamepad_DPad_Down);
        break;
    case 2:
        Key(EKeys::Gamepad_DPad_Down, false);
        Key(EKeys::Gamepad_FaceButton_Bottom);
        break;
    case 3:
        bAssetsReady &= Menu.Page == Page::Address && Menu.Row == 2 && !Pilot->HasWaypoint();
        bAssetsReady &= Pilot->Menu.Pad.bActive && !PC->bShowMouseCursor;
        Key(EKeys::Gamepad_FaceButton_Bottom, false);
        Capture(TEXT("Connection.png"));
        PC->SetMouseLocation(1010, 540);
        break;
    case 4:
        // No pressed key or button between this mouse move and the assertion.
        bAssetsReady &= !Pilot->Menu.Pad.bActive && PC->bShowMouseCursor;
        UE_LOG(LogFlightTrial, Display, TEXT("DORBIT_POINTER pad=%d cursor=%d"),
            int32(Pilot->Menu.Pad.bActive), int32(PC->bShowMouseCursor));
        Key(EKeys::Up);
        break;
    case 5: Key(EKeys::Up, false); Key(EKeys::Gamepad_FaceButton_Left); break;
    case 6:
        bAssetsReady &= Pilot->Menu.Pad.bActive && Menu.Port == TEXT("0");
        Key(EKeys::Gamepad_FaceButton_Left, false);
        Key(EKeys::Down);
        break;
    case 7: Key(EKeys::Down, false); Key(EKeys::Enter); break;
    case 8:
        bAssetsReady &= Menu.Page == Page::Address && Menu.Row == 1 && Menu.Port == TEXT("0") &&
            !Menu.Notice.IsEmpty() && !Pilot->Joining && !Pilot->Guest;
        Key(EKeys::Enter, false);
        Key(EKeys::Escape);
        break;
    case 9: Key(EKeys::Escape, false); Key(EKeys::Up); break;
    case 10: Key(EKeys::Up, false); Key(EKeys::Right); break;
    case 11:
        bAssetsReady &= !Menu.Visible() && Pilot->Guest && Pilot->Solo && !Pilot->bSaveError &&
            Pilot->FirstFlight.InConsole() && Pilot->Drive.Ship.docked && !Pilot->bStation;
        Key(EKeys::Right, false);
        Capture(TEXT("Preflight.png"));
        break;
    case 12: Key(EKeys::B); break;
    case 13:
        bAssetsReady &= Pilot->bStation && Pilot->Panel == EServicePanel::Services;
        Key(EKeys::B, false);
        break;
    case 14: Key(EKeys::Escape); break;
    case 15:
        bAssetsReady &= !Pilot->bStation && Pilot->FirstFlight.InConsole();
        Key(EKeys::Escape, false);
        break;
    case 16: Key(EKeys::Gamepad_FaceButton_Bottom); break;
    case 17: Key(EKeys::Gamepad_FaceButton_Bottom, false); break;
    case 18:
        bAssetsReady &= !Pilot->FirstFlight.InConsole() && !Pilot->Drive.Ship.docked && Pilot->FirstFlight.Showing;
        bAssetsReady &= !Pilot->ShowRadar();
        Capture(TEXT("FirstFlight.png"));
        break;
    case 19: Key(EKeys::W); break;
    case 20: Key(EKeys::F7); break;
    case 21:
        PausedX = Pilot->Drive.Ship.x;
        bAssetsReady &= Menu.Page == Page::Home && PausedX > 0.;
        Key(EKeys::W, false);
        Key(EKeys::F7, false);
        Key(EKeys::F6);
        break;
    case 22:
        bAssetsReady &= Pilot->Menu.bOpen;
        Key(EKeys::F6, false);
        Key(EKeys::Escape);
        break;
    case 23:
        bAssetsReady &= !Pilot->Menu.bOpen && Menu.Page == Page::Home && Pilot->Drive.Ship.x == PausedX;
        Key(EKeys::Escape, false);
        Key(EKeys::Enter);
        break;
    case 24: Key(EKeys::Enter, false); break;
    case 25:
        bAssetsReady &= !Menu.Visible() && !Menu.bReleasing && Pilot->Drive.Ship.x > PausedX &&
            !Pilot->FirstFlight.InConsole() && !Pilot->Link && !Pilot->bSaveError;
        Key(EKeys::F5);
        break;
    case 26:
        bAssetsReady &= Pilot->Deck.bOpen && !Pilot->Chart.bOpen && Pilot->Deck.Path.IsEmpty();
        Key(EKeys::F5, false);
        Capture(TEXT("Cockpit.png"));
        break;
    case 27: Key(EKeys::Gamepad_RightShoulder); break;
    case 28:
        bAssetsReady &= Pilot->Deck.Page == FFlightDeck::Shortcuts;
        Key(EKeys::Gamepad_RightShoulder, false);
        Capture(TEXT("Quickslots.png"));
        Key(EKeys::Gamepad_DPad_Right);
        break;
    case 29:
        bAssetsReady &= Pilot->Deck.Slots[0] == FFlightDeck::Pulse2;
        Key(EKeys::Gamepad_DPad_Right, false);
        Key(EKeys::Gamepad_FaceButton_Top);
        break;
    case 30: Key(EKeys::Gamepad_FaceButton_Top, false); Key(EKeys::Escape); break;
    case 31: Key(EKeys::Escape, false); break;
    case 32:
        bAssetsReady &= !Pilot->Deck.bOpen && Pilot->Deck.Slots[0] == FFlightDeck::Pulse1;
        // Opt the disposable profile in for the later Radar capture.
        if (!Pilot->Deck.ShouldShow(FFlightDeck::Radar,Pilot->IntroductionStep()))
            Pilot->Deck.Toggle(FFlightDeck::Radar);
        Key(EKeys::Gamepad_Special_Left);
        break;
    case 33:
        bAssetsReady &= Pilot->Chart.bOpen && !Pilot->Chart.bNetwork;
        Key(EKeys::Gamepad_Special_Left, false);
        Capture(TEXT("SectorChart.png"));
        break;
    case 34: Key(EKeys::Gamepad_RightShoulder); break;
    case 35:
        bAssetsReady &= Pilot->Chart.bOpen && Pilot->Chart.bNetwork;
        Key(EKeys::Gamepad_RightShoulder, false);
        Capture(TEXT("NetworkChart.png"));
        break;
    case 36: case 38: case 40: Key(EKeys::Right); break;
    case 37: case 39: Key(EKeys::Right, false); break;
    case 41:
        Key(EKeys::Right, false);
        Capture(TEXT("NetworkRoute.png"));
        break;
    case 42: Key(EKeys::Enter); break;
    case 43:
        Key(EKeys::Enter, false);
        bAssetsReady &= !Pilot->Chart.bOpen && Pilot->DestinationIndex == 3 && Pilot->HasWaypoint();
        bAssetsReady &= Pilot->ShowRadar();
        Capture(TEXT("Radar.png"));
        break;
    case 44: Key(EKeys::N); break;
    case 45:
        Key(EKeys::N, false);
        bAssetsReady &= Pilot->Chart.bOpen && Pilot->Chart.bJournal;
        Capture(TEXT("Discovery.png"));
        break;
    case 46: Key(EKeys::Escape); break;
    case 47: Key(EKeys::Escape, false); break;
    case 48: Key(EKeys::F4); break;
    case 49:
        Key(EKeys::F4, false);
        bAssetsReady &= Pilot->Chart.bOpen && !Pilot->Chart.bJournal && !Pilot->Chart.bNetwork;
        bAssetsReady &= !Pilot->Menu.Pad.bActive && PC->bShowMouseCursor;
        PC->SetMouseLocation(1100, 500);
        Key(EKeys::MouseScrollUp);
        break;
    case 50:
        Key(EKeys::MouseScrollUp, false);
        bAssetsReady &= FMath::IsNearlyEqual(Pilot->Chart.Zoom, 1.2, .001);
        Key(EKeys::LeftMouseButton);
        break;
    case 51:
        bAssetsReady &= Pilot->Chart.bPressed;
        PC->SetMouseLocation(1220, 560);
        break;
    case 52:
        UE_LOG(LogFlightTrial, Display, TEXT("DORBIT_CHART_INPUT zoom=%.2f yaw=%.2f drag=%d"),
            Pilot->Chart.Zoom, Pilot->Chart.Yaw, int32(Pilot->Chart.bRotating));
        bAssetsReady &= Pilot->Chart.bRotating && Pilot->Chart.Yaw > 0.;
        Key(EKeys::LeftMouseButton, false);
        Capture(TEXT("ChartDrag.png"));
        break;
    case 53:
        bAssetsReady &= Pilot->Chart.bOpen && !Pilot->Chart.bPressed && Pilot->DestinationIndex == 3;
        Key(EKeys::Home);
        break;
    case 54:
        Key(EKeys::Home, false);
        bAssetsReady &= Pilot->Chart.Zoom == 1. && Pilot->Chart.Yaw < 0.;
        Key(EKeys::M);
        break;
    case 55: Key(EKeys::M, false); break;
    case 56:
    {
        // The M4 choice survives the journal, chart pan, reset and closing
        // without selecting a new marker.
        bAssetsReady &= !Pilot->Chart.bOpen && Pilot->DestinationIndex == 3 && Pilot->HasWaypoint() &&
            Pilot->Waypoint != FFlightChart::Dynamic && !Pilot->Combat.Selected;
        FVector2D Pixel;
        float Radius;
        if (Pilot->ProjectContact(*PC, 1, Pixel, Radius))
            PC->SetMouseLocation(FMath::RoundToInt(Pixel.X), FMath::RoundToInt(Pixel.Y));
        else bAssetsReady = false;
        Key(EKeys::Tab);
        break;
    }
    case 57:
        bAssetsReady &= Pilot->Combat.Selected == 1 && Pilot->Waypoint == FFlightChart::Dynamic &&
            Pilot->DestinationIndex == INDEX_NONE && !Pilot->Drive.Navigator.enabled() &&
            Pilot->Chart.Selection.Key.kind == DorbitFlight::Navigation::Kind::Hostile &&
            Pilot->Chart.Selection.Key.id == 1 && Pilot->Chart.Selection.Key.map == Pilot->Drive.Ship.map &&
            Pilot->Chart.Selection.Key.life == Pilot->Combat.View.contacts[0].life &&
            Pilot->Chart.Selection.Range == DorbitFlight::Navigation::ShipRange;
        Key(EKeys::Tab, false);
        Key(EKeys::SpaceBar);
        break;
    case 58: Key(EKeys::SpaceBar, false); Key(EKeys::Tab); break;
    case 59:
        bAssetsReady &= Pilot->Combat.Selected == 1 && Pilot->Combat.bAuto &&
            Pilot->Waypoint == FFlightChart::Dynamic && Pilot->DestinationIndex == INDEX_NONE &&
            Pilot->Chart.Selection.Key.id == 1 && Pilot->Chart.Selection.Key.life == Pilot->Combat.View.contacts[0].life;
        Key(EKeys::Tab, false);
        PC->SetMouseLocation(45, 490);
        Key(EKeys::LeftMouseButton);
        break;
    case 60:
        Key(EKeys::LeftMouseButton, false);
        bAssetsReady &= !Pilot->Combat.Selected && !Pilot->Combat.bAuto && !Pilot->HasWaypoint() &&
            Pilot->DestinationIndex == INDEX_NONE && !Pilot->Drive.Navigator.enabled() &&
            Pilot->Chart.Selection.Key.kind != DorbitFlight::Navigation::Kind::Hostile;
        bAssetsReady &= !Pilot->Chart.bOpen && Pilot->Chart.bRevealed && !Menu.Visible() &&
            !Pilot->Link && !Pilot->bSaveError && Pilot->CanResetGuest();
        Key(EKeys::F7);
        break;
    case 61: Key(EKeys::F7, false); Key(EKeys::Up); break;
    case 62: Key(EKeys::Up, false); Key(EKeys::Enter); break;
    case 63:
        Key(EKeys::Enter, false);
        bAssetsReady &= Menu.Page == Page::ConfirmReset && !Menu.Row;
        Capture(TEXT("GuestReset.png"));
        Key(EKeys::Escape);
        break;
    case 64:
        Key(EKeys::Escape, false);
        bAssetsReady &= Menu.Page == Page::Home && Pilot->CanResetGuest();
        Key(EKeys::Up);
        break;
    case 65: Key(EKeys::Up, false); Key(EKeys::Enter); break;
    case 66:
        Key(EKeys::Enter, false);
        bAssetsReady &= Menu.Page == Page::ConfirmReset;
        break;
    case 67:
        if (Menu.Page == Page::ConfirmReset)
        {
            // The opaque menu can run much faster than the fixed-step clock.
            // Pace this probe while testing the real five-second expiry.
            FPlatformProcess::Sleep(1.f/60.f);
            --MenuStep;
            ++Waiting;
            break;
        }
        Waiting = 14;
        bAssetsReady &= Menu.Page == Page::Home && !Menu.Notice.IsEmpty() && Pilot->CanResetGuest();
        Key(EKeys::Up);
        break;
    case 68: Key(EKeys::Up, false); Key(EKeys::Enter); break;
    case 69: Key(EKeys::Enter, false); Key(EKeys::Down); break;
    case 70:
        bAssetsReady &= Menu.Page == Page::ConfirmReset && Menu.Row == 1;
        Key(EKeys::Down, false);
        Key(EKeys::Enter);
        break;
    case 71: Key(EKeys::Enter, false); break;
    case 72:
        bAssetsReady &= Pilot->CanResetGuest() && !Menu.Visible() && Pilot->FirstFlight.InConsole() &&
            Pilot->Drive.Ship.docked && !Pilot->bStation;
        Key(EKeys::LeftShift);
        Key(EKeys::Tab);
        break;
    case 73:
        bAssetsReady &= Pilot->Console.navigating && Pilot->Console.focus == Station::Overview;
        Key(EKeys::LeftShift, false);
        Key(EKeys::Tab, false);
        Key(EKeys::Down);
        break;
    case 74:
        bAssetsReady &= Pilot->Console.focus == int(EServicePanel::Lasers);
        Key(EKeys::Down, false);
        Key(EKeys::Enter);
        break;
    case 75:
        bAssetsReady &= Pilot->bStation && Pilot->Panel == EServicePanel::Lasers;
        Key(EKeys::Enter, false);
        Key(EKeys::Gamepad_LeftShoulder);
        Key(EKeys::Gamepad_RightShoulder);
        break;
    case 76:
        bAssetsReady &= Pilot->Console.navigating && Pilot->Console.focus == int(EServicePanel::Lasers);
        Key(EKeys::Gamepad_LeftShoulder, false);
        Key(EKeys::Gamepad_RightShoulder, false);
        Key(EKeys::Gamepad_DPad_Down);
        break;
    case 77:
        bAssetsReady &= Pilot->Console.focus == int(EServicePanel::Shipyard);
        Key(EKeys::Gamepad_DPad_Down, false);
        Key(EKeys::Gamepad_FaceButton_Bottom);
        break;
    case 78:
        bAssetsReady &= Pilot->bStation && Pilot->Panel == EServicePanel::Shipyard && Pilot->ViewerImage;
        Key(EKeys::Gamepad_FaceButton_Bottom, false);
        PC->SetMouseLocation(132,165);
        break;
    case 79:
        Key(EKeys::LeftMouseButton);
        break;
    case 80:
        Key(EKeys::LeftMouseButton, false);
        UE_LOG(LogFlightTrial, Display, TEXT("DORBIT_CONSOLE_INPUT passed=%d page=%d"),int32(bAssetsReady),Pilot->ConsolePage());
        if (bAssetsReady && Pilot->CanResetGuest() && !Menu.Visible() &&
            Pilot->FirstFlight.InConsole() && Pilot->Drive.Ship.docked && !Pilot->bStation)
        {
            UE_LOG(LogFlightTrial, Display, TEXT("DORBIT_RESET_OK escape=1 expiry=1 confirmed=1 docked=1"));
            UE_LOG(LogFlightTrial, Display, TEXT("DORBIT_MENU_OK invalid_port=1 guest=1 resumed=1 preflight=1 cockpit=1 chart=1 pad=1 retarget=1"));
        }
        else
        {
            UE_LOG(LogFlightTrial, Error, TEXT("Menu navigation, isolation or guest resume failed"));
        }
        FPlatformMisc::RequestExit(false);
        break;
    }
}

#if WITH_EDITOR
// Use the same Roll Call state, sector geometry and chase camera as flight.
// Only the initial mission progress and the approach pose are scripted.
bool AFlightSector::CheckRollCallShot(AFlightPilot& Pilot, APlayerController& PC, int32 Shot)
{
    namespace Q = DorbitFlight::RollCall;
    const auto At = [](DorbitFlight::Vector P) { return FVector(P.x, P.y, P.z); };
    const FVector Bell = At(Q::Towers[1]) - FVector(0,0,3600);
    const FVector FirstSpan = (At(Q::Towers[0]) + At(Q::Towers[1])) * .5 - FVector(0,0,3600);
    const FVector Choir = (At(Q::Towers[0]) + At(Q::Towers[2])) * .5 - FVector(0,8250,3600);
    struct FShot
    {
        const TCHAR* Name;
        int32 Job, Step;
        FVector Focus, Approach; // Local centre in cm and pilot offset in metres.
        double Yaw, Pitch;
        int32 Instances;
    };
    const FShot Views[] = {
        {TEXT("FerryTransponder"), Q::Rescue, 0, At(Q::Signals[0]), {-39,-12,19}, 16,-3, 15},
        {TEXT("Lifeboat"), Q::Rescue, 1, At(Q::Signals[1]), {-14,-7,4}, 32,-6, 9},
        {TEXT("SlingRing"), Q::Run, 0, At(Q::Rings[0]), At(Q::ringNormal(0)) * -123., 29,5, 400},
        {TEXT("BellTower"), Q::Bells, 0, Bell, {-64,-18,3}, 23,-3, 54},
        {TEXT("Memorial"), Q::Bells, Q::Length[Q::Bells], Choir, {0,330,145}, 8,4, 98}
    };
    if (Shot < 0 || Shot >= int32(UE_ARRAY_COUNT(Views))) return false;
    const auto& Site = Views[Shot];
    const bool bMemorial = Site.Step == Q::Length[Site.Job];
    const int32 Tick = MotionTick++;
    if (Tick == 0)
    {
        Pilot.ResetFlight();
        auto& Jobs = Pilot.Solo->pilot(0).jobs;
        Jobs.steps[Site.Job] = uint8(Site.Step);
        if (bMemorial) Jobs.endings[Site.Job] = 1; // Connect the families.
        else Jobs.tracked = int8(Site.Job);
        if (!Jobs.valid()) return false;
        const FVector Start = Site.Focus + Site.Approach * 100.;
        Pilot.TourPose(Start, (Site.Focus - Start).Rotation() + FRotator(Site.Pitch, Site.Yaw, 0.));
        Pilot.Drive.Ship.map = uint32(Site.Job);
    }
    if (Tick == 4)
    {
        FAssetCompilingManager::Get().FinishAllCompilation();
        for (auto* Part : Mission.Parts)
            for (auto* Material : Part->GetMaterials())
                if (Material) Material->GetBaseMaterial()->EnsureIsComplete();
        IStreamingManager::Get().StreamAllResources(10.f);
    }
    if (Tick == 24)
    {
        // Check for geometry at the real destination. The course has an open
        // centre, and the memorial adds a band halfway along the first span.
        const FVector Anchor = bMemorial ? FirstSpan : Site.Focus;
        const double Radius = Site.Job == Q::Run ? Q::RingRadius + 300. : 0.;
        bool bAtSite = false;
        int32 Instances = 0;
        for (auto* Part : Mission.Parts)
        {
            if (!Part->IsRegistered() || !Part->IsVisible() || !Part->GetStaticMesh()) return false;
            Instances += Part->GetInstanceCount();
            for (int32 I = 0; I < Part->GetInstanceCount() && !bAtSite; ++I)
            {
                FTransform Pose;
                if (!Part->GetInstanceTransform(I, Pose, true)) return false;
                bAtSite = FMath::Abs(FVector::Dist(Pose.GetLocation(), Anchor) - Radius) < 1.;
            }
        }
        FVector2D Pixel = FVector2D::ZeroVector;
        const bool bInView = PC.ProjectWorldLocationToScreen(Site.Focus, Pixel, true);
        const bool bBlocked = GetWorld()->LineTraceTestByChannel(PC.PlayerCameraManager->GetCameraLocation(),
            Site.Focus, ECC_Visibility, FCollisionQueryParams(SCENE_QUERY_STAT(RollCallSight), false, &Pilot));
        if (!bAtSite || Instances != Site.Instances || VisibleSector != uint32(Site.Job) ||
            Pilot.Drive.Ship.map != VisibleSector || !Pilot.HullMesh->IsVisible() || !bInView ||
            Pixel.X < 400 || Pixel.X > 1200 || Pixel.Y < 220 || Pixel.Y > 680 || bBlocked)
        {
            UE_LOG(LogFlightTrial, Error, TEXT("%s sector %u, instances %d/%d, anchor %d, pixel %.1f %.1f, blocked %d"),
                Site.Name, uint32(VisibleSector), Instances, Site.Instances, int32(bAtSite), Pixel.X, Pixel.Y, int32(bBlocked));
            return false;
        }
        const FString File = FString::Printf(TEXT("RollCall-%lld/%s.png"), MotionRun, Site.Name);
        FScreenshotRequest::RequestScreenshot(
            FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / File), false, false);
    }
    if (Tick != 27) return true;
    UE_LOG(LogFlightTrial, Display, TEXT("DORBIT_FLEET_SITE %s"), Site.Name);
    MotionTick = 0;
    ++SmokeStep;
    if (Shot + 1 == int32(UE_ARRAY_COUNT(Views)))
    {
        UE_LOG(LogFlightTrial, Display, TEXT("DORBIT_FLEET_OK hulls=%d"), int32(DorbitFlight::ShipCatalog.size()));
        bTest = false;
        UKismetSystemLibrary::QuitGame(this, &PC, EQuitPreference::Quit, true);
    }
    return true;
}

void AFlightSector::CheckSalvoMotion()
{
    auto* PC = GetWorld()->GetFirstPlayerController();
    auto* Pilot = PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    auto Fail = [this](const TCHAR* Reason)
    {
        UE_LOG(LogFlightTrial, Error, TEXT("Salvo failed at tick %d: %s"), MotionTick, Reason);
        bTest = false;
        FPlatformMisc::RequestExit(false);
    };
    if (TimeInFlight > 8.f) return Fail(TEXT("timeout"));
    if (!Pilot || TimeInFlight < 1.f) return;
    if (!bAssetsReady || !Pilot->bTrial || !Pilot->Solo || Pilot->Guest || Pilot->Link ||
        !Pilot->Menu.Path.IsEmpty() || !Pilot->Deck.Path.IsEmpty() || Pilot->IsHUDHidden())
        return Fail(TEXT("expected the offline gallery and flight HUD"));
    const int32 Tick = MotionTick++;
    if (Tick == 0)
    {
        // Put the disposable gallery pilot in range of both real Map One Scouts.
        Pilot->ResetFlight();
        if (FParse::Param(FCommandLine::Get(), TEXT("DorbitSalvoSide")))
            Pilot->TourPose(FVector(64900., 2100., 29200.), FRotator(-68., 28., 0.));
        else Pilot->TourPose(FVector(46500., 9050., 5000.), FRotator(6., 11., 0.));
        Pilot->Solo->seed(5489u);
        auto& Rack = Pilot->Solo->pilot(0).rockets;
        Rack.capacity = Rack.loaded = 3;
        Rack.ammo[DorbitFlight::FirstLauncherRound] = 100;
    }
    if (Tick == 30 || Tick == 36)
    {
        Pilot->SelectTarget(Tick == 30 ? 2 : 3);
        // Gallery input omits equipment bindings. Exercise the same command
        // construction, simulation, acknowledgement and FX path as F and G.
        Pilot->QueueRocket(Tick == 30 ? Pilot->Kite : Pilot->Rook);
    }
    const auto& View = Pilot->Combat.View;
    if (Tick == 70 || Tick == 262)
        UE_LOG(LogFlightTrial, Display, TEXT("Salvo tick=%d press=%u result=%u flying=%u ammo=%u/%u hits=%u misses=%u"),
            Tick, View.handledPress, uint32(View.rocketResult), View.inFlight, View.rockets[0], View.rockets[4], View.hits, View.missed);
    if (Tick == 70 && (View.inFlight != 4 || View.projectiles[0].target != 2 || View.projectiles[3].target != 3 ||
        !Pilot->EquipmentFX || !Pilot->EquipmentFX->HasWake())) return Fail(TEXT("missing simultaneous paths"));
    if (Tick >= 20 && Tick < 260 && Tick % 2 == 0)
    {
        const auto File = FString::Printf(TEXT("Salvo-%lld/Frame-%03d.png"), MotionRun, (Tick - 20) / 2);
        FScreenshotRequest::RequestScreenshot(
            FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / File), false, false);
    }
    if (Tick != 262) return;
    if (View.inFlight || View.rockets[0] != 99 || View.rockets[4] != 97 || View.hits + View.missed != 4 ||
        !Pilot->EquipmentFX || Pilot->EquipmentFX->HasWake()) return Fail(TEXT("resolution or smoke expiry"));
    UE_LOG(LogFlightTrial, Display, TEXT("DORBIT_SALVO_OK frames=120 hits=%u missed=%u"), View.hits, View.missed);
    FPlatformMisc::RequestExit(false);
}

void AFlightSector::CheckFleetMotion()
{
    using namespace DorbitFlight;
    auto* PC = GetWorld()->GetFirstPlayerController();
    auto* Pilot = PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    auto Fail = [this](const TCHAR* Reason)
    {
        UE_LOG(LogFlightTrial, Error, TEXT("Fleet motion failed on hull %d tick %d: %s"), SmokeStep, MotionTick, Reason);
        bTest = false;
        FPlatformMisc::RequestExit(false);
    };
    if (TimeInFlight > 25.f) return Fail(TEXT("timeout"));
    if (!Pilot || TimeInFlight < 1.f) return;
    if (!bAssetsReady || !Pilot->bTrial || !Pilot->Solo || Pilot->Guest || Pilot->Link ||
        !Pilot->Menu.Path.IsEmpty() || !Pilot->Deck.Path.IsEmpty()) return Fail(TEXT("gallery unavailable"));

    const auto* HUD = Cast<AFlightHUD>(PC->GetHUD());
    if (!HUD || !HUD->bShowHUD || Pilot->IsHUDHidden() || Pilot->IsInspecting() ||
        !PC->PlayerCameraManager || PC->GetViewTarget() != Pilot) return Fail(TEXT("missing HUD or chase camera"));
    const uint32 Index = uint32(SmokeStep);
    if (Index >= ShipCatalog.size())
    {
        if (!CheckRollCallShot(*Pilot, *PC, SmokeStep - int32(ShipCatalog.size())))
            Fail(TEXT("missing or obstructed Roll Call site"));
        return;
    }
    const FString Name = UTF8_TO_TCHAR(ShipCatalog[Index].name);
    const auto Key = [PC](FKey Code, bool bDown)
    {
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(Code, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
    };
    const int32 Tick = MotionTick++;
    if (Tick == 0)
    {
        // Reset the in-memory gallery for an identical departure. The normal
        // simulation and PresentCombat select the model, camera and exhaust.
        StageGalleryHull(*Pilot, Index);
    }
    if (Tick == 4)
    {
        // The initial shader warmup only visits the starting Waymark.
        FAssetCompilingManager::Get().FinishAllCompilation();
        for (auto* Material : Pilot->HullMesh->GetMaterials())
            if (Material) Material->GetBaseMaterial()->EnsureIsComplete();
        IStreamingManager::Get().StreamAllResources(10.f);
        Key(EKeys::W, true);
    }
    if (Tick == 26) Key(EKeys::D, true);
    if (Tick == 40) Key(EKeys::LeftShift, true);
    if (Tick == 60) Key(EKeys::D, false);
    if (Tick == 80)
    {
        Key(EKeys::LeftShift, false);
        Key(EKeys::W, false);
    }

    // One second at 30 Hz, with two simulation steps per frame. Leave
    // extra ticks for the final readback and key releases before resetting.
    if (Tick >= 20 && Tick < 80 && Tick % 2 == 0)
    {
        const UStaticMesh* Mesh = Pilot->HullMesh->GetStaticMesh();
        if (!Mesh || Mesh->GetName() != Name || !Pilot->HullMesh->IsVisible() ||
            Pilot->Combat.View.yard.active != Index || Pilot->Drive.Ship.model != Index ||
            Pilot->SpeedMetres() < 1.f) return Fail(TEXT("expected moving hull"));
        if (Tick == 20)
        {
            const auto& View = Pilot->Combat.View;
            const auto ShieldCapacity = shipStats(ownerProfile(View)).generators.shield;
            if (ShieldCapacity <= 0. || ShieldCapacity != Pilot->Solo->pilot(0).generators.shield ||
                View.pilotShield != ShieldCapacity) return Fail(TEXT("incorrect starting shield gauge"));
        }
        const int32 Ports = GetExhausts(Index).Num();
        if (!Ports || Ports > Jets.Num()) return Fail(TEXT("invalid exhaust count"));
        for (int32 I = 0; I < Jets.Num(); ++I)
            if (Jets[I]->IsVisible() != (I < Ports)) return Fail(TEXT("incorrect nozzle visibility"));
        if (Tick == 54 && (!Pilot->Drive.Ship.boost || Throttle < .8f || Pilot->VerticalFov < 67.f ||
            FMath::Abs(Pilot->HullMesh->GetRelativeRotation().Roll) < 3.)) return Fail(TEXT("missing bank or boost"));
        const FString File = FString::Printf(TEXT("Fleet-%lld/%02d-%s-%03d.png"),
            MotionRun, SmokeStep, *Name, (Tick - 20) / 2);
        FScreenshotRequest::RequestScreenshot(
            FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / File), false, false);
    }
    if (Tick != 82) return;
    UE_LOG(LogFlightTrial, Display, TEXT("DORBIT_FLEET_CLIP %s frames=30"), *Name);
    MotionTick = 0;
    ++SmokeStep;
}
#endif

void AFlightSector::RunSmokeTest()
{
#if WITH_EDITOR
    if (Probe != EProbe::None) return CheckGalleryProbe();
    if (bHUDGallery) return CheckHUDGallery();
    if (bCatalog) return CheckCatalog();
    if (bSectorMotion) return CheckSectorMotion();
    if (bFleetMotion) return CheckFleetMotion();
    if (bSalvoMotion) return CheckSalvoMotion();
    if (bBlastMotion) return CheckBlastMotion();
#endif
    APlayerController* PC = GetWorld()->GetFirstPlayerController();
    AFlightPilot* Pilot = PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    // Sample the rendered hunt and boost at 30 Hz from a fixed 60 Hz
    // simulation. Readback stalls make this unsuitable for frame timing.
    if (MotionRun > 0 && TimeInFlight >= 2.f && MotionTick < 600)
    {
        if (MotionTick % 2 == 0)
        {
            const FString Frame = FString::Printf(TEXT("Motion-%lld/Frame-%03d.png"), MotionRun, MotionTick / 2);
            FScreenshotRequest::RequestScreenshot(
                FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / Frame), false, false);
        }
        ++MotionTick;
    }
    auto Capture = [this](const TCHAR* Name)
    {
        if (MotionRun > 0) return;
        const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / Name);
        FScreenshotRequest::RequestScreenshot(File, false, false);
    };
    // Exercise modal input before the tour's first movement command.
    if (Pilot && SmokeStep == 0 && MenuStep < 6 && TimeInFlight > .5f + MenuStep * .2f)
    {
        const auto Key = [&](FKey Name, bool bDown = true)
        {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(Name, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
        };
        const auto& Menu = Pilot->Menu;
        switch (MenuStep++)
        {
        case 0:
            Key(EKeys::F6);
            break;
        case 1:
            Key(EKeys::F6, false);
            Key(EKeys::Down);
            Key(EKeys::W);
            Key(EKeys::N);
            break;
        case 2:
            Key(EKeys::Down, false);
            Key(EKeys::N, false);
            Key(EKeys::Right);
            break;
        case 3:
            bAssetsReady &= Menu.bOpen && Menu.bInvert && Menu.Path.IsEmpty() && !Pilot->HasWaypoint();
            Capture(TEXT("FlightMenu.png"));
            Key(EKeys::Right, false);
            Key(EKeys::Escape);
            Key(EKeys::H);
            break;
        case 4:
            bAssetsReady &= Menu.bOpen && Menu.bReleasing && !Pilot->IsHUDHidden();
            Key(EKeys::Escape, false);
            Key(EKeys::H, false);
            Key(EKeys::W, false);
            break;
        case 5:
            bAssetsReady &= !Menu.bOpen && !Pilot->HasWaypoint() && Pilot->SpeedMetres() < .01f;
            if (!bAssetsReady) UE_LOG(LogFlightTrial, Error, TEXT("Flight menu or input isolation failed"));
            break;
        }
    }
    else if (Pilot && SmokeStep == 0 && TimeInFlight > 2.f)
    {
        CheckField();
        Capture(TEXT("Approach.png"));
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::N, IE_Pressed, 1.f));
        SmokeStep = 1;
    }
    else if (Pilot && SmokeStep == 1 && TimeInFlight > 3.f)
    {
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::N, IE_Released, 0.f));
        if (!Pilot->HasWaypoint())
        {
            UE_LOG(LogFlightTrial, Error, TEXT("Navigation did not select Outpost 01"));
            bAssetsReady = false;
        }
        PC->SetMouseLocation(960, 540);
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Tab, IE_Pressed, 1.f));
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::SpaceBar, IE_Pressed, 1.f));
        SmokeStep = 2;
    }
    else if (Pilot && ((SmokeStep >= 2 && SmokeStep <= 6) || (SmokeStep >= 25 && SmokeStep <= 29)))
    {
        const bool bClose = SmokeStep >= 25;
        const int32 Phase = SmokeStep - (bClose ? 25 : 2);
        const bool bFiring = Beams.Num() == 2 && Beams[0]->IsVisible() && Beams[1]->IsVisible();
        const bool bFragments = ShieldCells->GetInstanceCount() > 0;
        if (Phase == 0 && bFiring && Shield->IsVisible() && !bShieldBreak && PulseAge >= .083f)
        {
            if (!bClose)
            {
                PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Tab, IE_Released, 0.f));
                PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::SpaceBar, IE_Released, 0.f));
            }
            Capture(bClose ? TEXT("CloseShield.png") : TEXT("Impact.png"));
            ++SmokeStep;
        }
        else if (Phase == 1 && bShieldBreak && bFragments && PulseAge >= .1f && PulseAge < .21f)
        {
            if (Shield->IsVisible() || !Strike->IsVisible())
            {
                UE_LOG(LogFlightTrial, Error, TEXT("Expected exposed hull and visible strike %.3f s after shield break"), PulseAge);
                bAssetsReady = false;
            }
            Capture(bClose ? TEXT("CloseBreak.png") : TEXT("ShieldBreak.png"));
            ++SmokeStep;
        }
        else if (Phase == 2 && bFiring && !bShieldStrike && !bFragments && !bDetonating &&
                 Tracers->GetInstanceCount() > 0 && PulseAge >= .08f)
        {
            Capture(bClose ? TEXT("CloseHull.png") : TEXT("HullHit.png"));
            ++SmokeStep;
        }
        else if (Phase == 3 && Pilot->KillCount() == 1 && bDetonating &&
                 Shrapnel[0]->GetInstanceCount() > 0 && PulseAge >= (bClose ? .24f : .2f))
        {
            Capture(bClose ? TEXT("CloseBlast.png") : TEXT("Destruction.png"));
            ++SmokeStep;
        }
        else if (Phase == 4 && bDetonating && PulseAge >= (bClose ? .94f : .6f))
        {
            if (bClose && Tracers->GetInstanceCount() != 0)
            {
                UE_LOG(LogFlightTrial, Error, TEXT("Blast sparks still present in the smoke at %.3f s"), PulseAge);
                bAssetsReady = false;
            }
            Capture(bClose ? TEXT("CloseSmoke.png") : TEXT("Debris.png"));
            ++SmokeStep;
        }
    }
    else if (PC && SmokeStep == 7 && TimeInFlight > 9.f)
    {
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::W, IE_Pressed, 1.f));
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftShift, IE_Pressed, 1.f));
        SmokeStep = 8;
    }
    else if (Pilot && SmokeStep == 8 && TimeInFlight > 11.5f)
    {
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::W, IE_Released, 0.f));
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftShift, IE_Released, 0.f));
        if (Pilot->SpeedMetres() > 70.f && Pilot->GetActorLocation().X > 9000.)
        {
            Capture(TEXT("Boost.png"));
            SmokeStep = 9;
        }
        else SmokeStep = -1;
    }
    else if (Pilot && SmokeStep == 9 && TimeInFlight > 14.f && Pilot->SpeedMetres() < 1.f)
    {
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::C, IE_Pressed, 1.f));
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::H, IE_Pressed, 1.f));
        SmokeStep = 10;
    }
    else if (Pilot && SmokeStep == 10 && TimeInFlight > 15.f && Pilot->IsInspecting() && Pilot->IsHUDHidden())
    {
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::C, IE_Released, 0.f));
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::H, IE_Released, 0.f));
        Capture(TEXT("Waymark.png"));
        SmokeStep = 11;
    }
    else if (Pilot && SmokeStep == 11 && TimeInFlight > 21.f && Pilot->KillCount() == 1 && Contacts[0]->IsVisible())
    {
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::R, IE_Pressed, 1.f));
        SmokeStep = 12;
    }
    else if (SmokeStep == 12 && Pilot && TimeInFlight > 22.f)
    {
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::R, IE_Released, 0.f));
        if (Pilot->KillCount() != 0 || Pilot->IsInspecting() || Pilot->IsHUDHidden() || Pilot->HasWaypoint() ||
            !Pilot->GetActorLocation().IsNearlyZero() || !Contacts[0]->IsVisible())
            SmokeStep = -1;
        else
        {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::H, IE_Pressed, 1.f));
            SmokeStep = 13;
        }
    }
    else if (Pilot && SmokeStep >= 13 && SmokeStep < 23)
    {
        static const FKey Stops[] = {EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five};
        static const TCHAR* Photos[] = {TEXT("Docks.png"), TEXT("Channel.png"), TEXT("Wreck.png"),
            TEXT("Gate.png"), TEXT("Aegis.png")};
        const int32 Index = (SmokeStep - 13) / 2;
        const float Start = 22.25f + 2.5f * Index;
        if (SmokeStep % 2 == 1 && TimeInFlight > Start)
        {
            if (Index == 0) PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::H, IE_Released, 0.f));
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(Stops[Index], IE_Pressed, 1.f));
            ++SmokeStep;
        }
        else if (SmokeStep % 2 == 0 && TimeInFlight > Start + 2.f)
        {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(Stops[Index], IE_Released, 0.f));
            if (TourStop != Index + 1 || !Pilot->IsHUDHidden() || !Pilot->GetActorLocation().Equals(LastStop, 1.))
                SmokeStep = -1;
            else
            {
                Capture(Photos[Index]);
                ++SmokeStep;
            }
        }
    }
    // Review the same encounter from close range with the HUD still hidden.
    // Reuse real targeting, damage and effect timing throughout the pass.
    else if (Pilot && SmokeStep == 23 && TimeInFlight > 35.f)
    {
        Pilot->TourPose(FVector(6200.,-900.,-420.), FRotator(12.,-33.,0.));
        ++SmokeStep;
    }
    else if (Pilot && SmokeStep == 24 && TimeInFlight > 35.3f)
    {
        Pilot->SelectTarget();
        Pilot->ToggleFire();
        ++SmokeStep;
    }
    if (TimeInFlight > 43.f)
    {
        bTest = false;
        const bool bDebrisRemaining = Shrapnel.ContainsByPredicate(
            [](const auto& Batch) { return Batch->GetInstanceCount() != 0; });
        if (bAssetsReady && SmokeStep == 30 && !bDetonating && !bDebrisRemaining)
        {
            UE_LOG(LogFlightTrial, Display, TEXT("DORBIT_TRIAL_SMOKE_OK"));
        }
        else
        {
            UE_LOG(LogFlightTrial, Error, TEXT("Trial failed at step %d"), SmokeStep);
        }
        UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, true);
    }
}

// Private-desktop packaged check using a separate automation profile. Drive
// the same keys as a player. Script the view direction and supply a fixed
// cargo box after the hunt to test refining independently of random loot.
void AFlightSector::CheckUpgrade()
{
    auto* PC = GetWorld()->GetFirstPlayerController();
    auto* Pilot = PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    if (!Pilot || ++JourneyTick < 60) return;
    const auto& View = Pilot->Combat.View;
    const auto& Ship = Pilot->Drive.Ship;
    auto Key = [&](FKey Name, bool bDown = true)
    {
        if (Name == EKeys::N) PC->InputKey(FInputKeyEventArgs::CreateSimulated(
            EKeys::LeftAlt, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(Name, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
    };
    auto Next = [&](FKey Name)
    {
        Key(Name);
        Waiting = 14;
        ++SmokeStep;
    };
    const auto& Parked = View.yard.parked[DorbitFlight::Waymark];
    const auto& Reserves = Parked.boosts.groups;
    const auto* Hunt = DorbitFlight::Hunts::find(View, DorbitFlight::Species::Sentinel);
    const bool bDone = Pilot->HullMesh->GetStaticMesh() &&
        Pilot->HullMesh->GetStaticMesh()->GetFName() == FName(TEXT("Pinhole")) &&
        View.revision == 20 && View.yard.active == 0 && Ship.model == 0 && Ship.speed == 3200 &&
        View.lasers == 1 && View.owned == 3 && !View.stored && View.bay.slots[0] == 1 &&
        Parked.lasers[0] == 1 && !Parked.lasers[1] && Parked.lasers[2] == 1 &&
        Parked.cargo[6] == 1 && !View.cargo && !View.boosts.groups[DorbitFlight::EngineBoost].remaining &&
        Reserves[DorbitFlight::LaserBoost].resource == DorbitFlight::FoundryBalance::Violetite &&
        Reserves[DorbitFlight::LaserBoost].remaining == 10 && Reserves[DorbitFlight::EngineBoost].remaining >= 590 &&
        View.foundry.robots[1].count == 1 && View.foundry.robots[1].bonusPercent() == 1 &&
        View.foundry.started() && !View.foundry.enabled[1] && View.rounds >= 9906 && View.rounds <= 9922 &&
        View.pulse[0] == 200 && View.rockets[0] == 99 &&
        (bReturning || (View.rounds == 10000 - 2 * int(View.shots) && View.hits + View.missed == 1)) &&
        Hunt && Hunt->run == 3 && Hunt->progress == 1 &&
        View.credits >= 135 && !Ship.docked && View.pilotHull == 104000 && !View.pilotShield &&
        (bReturning || (SmokeStep == 52 && View.credits == BeforeCargoSale + 50));
    if (bDone || Pilot->bSaveError || JourneyTick > 3600 || (bReturning && JourneyTick > 120))
    {
        if (bDone && !Pilot->bSaveError)
        {
            UE_LOG(LogFlightTrial, Display, TEXT("DORBIT_UPGRADE_OK returning=%d credits=%u rounds=%d revision=%u"),
                int32(bReturning), View.credits, View.rounds, View.revision);
            if (bReturning)
            {
                bCheckRoutes = true;
                JourneyTick = SmokeStep = Waiting = 0;
                return;
            }
        }
        else
        {
            UE_LOG(LogFlightTrial, Error, TEXT("Upgrade failed step=%d pos=%.0f %.0f %.0f credits=%u rounds=%d cargo=%d hull=%.0f response=%u"),
                SmokeStep, Ship.x, Ship.y, Ship.z, View.credits, View.rounds, View.cargo, View.pilotHull, View.result);
        }
        UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, true);
        return;
    }
    if (bReturning) return;
    if (MotionRun > 0 && SmokeStep >= 4 && !Ship.docked)
    {
        if (MotionTick == 0 && !Pilot->DepartureShot.Active()) JourneyTick = 3601;
        if (SmokeStep == 8)
        {
            if (View.kills == 1 && MotionTick > 255 && !Pilot->DepartureShot.Active() &&
                !Pilot->IsHUDHidden() && !Ship.rescue)
                UE_LOG(LogFlightTrial, Display, TEXT("DORBIT_HUNT_OK frames=%d kills=1"), (MotionTick+1)/2);
            UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, true);
            return;
        }
        if (MotionTick % 2 == 0)
        {
            const FString Frame = FString::Printf(TEXT("Hunt-%lld/Frame-%04d.png"), MotionRun, MotionTick/2);
            FScreenshotRequest::RequestScreenshot(
                FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / Frame), false, false);
        }
        ++MotionTick;
    }
    if (Waiting)
    {
        if (Waiting == 7 && SmokeStep == 20 && Pilot->bForecast &&
            Pilot->ForecastOre == DorbitFlight::FoundryBalance::Sunsteel && Pilot->ForecastHour == 24)
        {
            const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Forecast.png"));
            FScreenshotRequest::RequestScreenshot(File, false, false);
        }
        if (Waiting == 7 && SmokeStep == 46 && Pilot->Panel == EServicePanel::Shipyard)
        {
            const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Shipyard.png"));
            FScreenshotRequest::RequestScreenshot(File, false, false);
        }
        if (Waiting == 7 && SmokeStep == 43 && Pilot->Panel == EServicePanel::Boosts)
        {
            const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Boosts.png"));
            FScreenshotRequest::RequestScreenshot(File, false, false);
        }
        if (Waiting == 7 && SmokeStep == 32 && Pilot->Panel == EServicePanel::Cargo && Pilot->CargoIndex == 6)
        {
            const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Cargo.png"));
            FScreenshotRequest::RequestScreenshot(File, false, false);
        }
        if (Waiting == 7 && SmokeStep == 20 && Pilot->bCollectors && View.revision == 9)
        {
            const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Collectors.png"));
            FScreenshotRequest::RequestScreenshot(File, false, false);
        }
        if (Waiting == 14)
            for (const FKey& Name : {EKeys::Enter, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Six, EKeys::Seven, EKeys::Left, EKeys::LeftShift,
                EKeys::Five, EKeys::Tab, EKeys::SpaceBar, EKeys::W, EKeys::R, EKeys::P, EKeys::N, EKeys::B,
                EKeys::T, EKeys::F, EKeys::G, EKeys::O, EKeys::K, EKeys::U, EKeys::Up, EKeys::Down, EKeys::Right})
                Key(Name, false);
        --Waiting;
        return;
    }
    switch (SmokeStep)
    {
    case 0: Next(EKeys::Enter); break;
    case 1: if (Ship.docked) Next(EKeys::Two); break;
    case 2: if (View.stored) Next(EKeys::Three); break;
    case 3:
        if (View.lasers == 2 && !Hunt)
        {
            Key(EKeys::Five);
            Waiting = 14;
        }
        else if (Hunt) Next(EKeys::Enter);
        break;
    case 4:
        if (!Ship.docked && !Pilot->DepartureShot.Active()) { Key(EKeys::W); ++SmokeStep; }
        break;
    case 5:
        if (Ship.x > 15300) { Key(EKeys::W, false); ++SmokeStep; }
        break;
    case 6:
        if (Pilot->SpeedMetres() < 1.f)
        {
            PC->SetMouseLocation(960, 540);
            Key(EKeys::Tab);
            Next(EKeys::SpaceBar);
        }
        break;
    case 7:
        if (!View.handledPress && Pilot->HasTarget())
        {
            Key(EKeys::F);
            Waiting = 14;
            return;
        }
        if (bEvading)
        {
            Key(EKeys::X, false);
            Key(EKeys::A, false);
            Key(EKeys::D, false);
            bEvading = false;
        }
        if (View.phase == DorbitFlight::LancePhase::Locked && !Ship.cooldown)
        {
            Key(Ship.y > 0 ? EKeys::A : EKeys::D);
            Key(EKeys::X);
            bEvading = true;
        }
        if (View.kills == 1 && View.loot) ++SmokeStep;
        break;
    case 8:
    {
        const FVector Delta = FVector(View.drop.x, View.drop.y, View.drop.z) - Pilot->GetActorLocation();
        Pilot->SetActorRotation(Delta.Rotation());
        const double Speed = Pilot->SpeedMetres();
        const bool bAccelerate = !View.cargo && Delta.Size() > 600. + Speed * Speed * 100. / 120.;
        if (PC->IsInputKeyDown(EKeys::W) != bAccelerate) Key(EKeys::W, bAccelerate);
        if (View.cargo && Speed < .1) ++SmokeStep;
        break;
    }
    case 9:
    {
        // Check the actual pilot input path before flying home. A missing
        // cancellation fails immediately, even if the ship later arrives.
        const bool bActive = Pilot->Drive.Navigator.enabled();
        if (bActive != (RouteTest == 1 || RouteTest == 3 || RouteTest == 5))
        {
            UE_LOG(LogFlightTrial, Error, TEXT("Unexpected route state at cancellation step %d"), RouteTest);
            JourneyTick = 3601;
            return;
        }
        switch (RouteTest)
        {
        case 0:
        case 2:
        case 3:
        case 4: Key(EKeys::P); break;
        case 1: Key(EKeys::W); break;
        case 5: Key(EKeys::N); break;
        default:
            if (!Pilot->HasWaypoint())
            {
                Key(EKeys::N);
                Next(EKeys::P);
                return;
            }
            Key(EKeys::N);
            break;
        }
        ++RouteTest;
        Waiting = 14;
        break;
    }
    case 10:
        if (Pilot->Drive.Navigator.status() == DorbitFlight::FlightAutopilot::Status::Arrived &&
            Pilot->SpeedMetres() < .1 && !Ship.locked) Next(EKeys::Enter);
        break;
    case 11: if (Ship.docked) Next(EKeys::One); break;
    case 12: if (!View.cargo) Next(EKeys::Two); break;
    case 13: if (View.stored) Next(EKeys::Three); break;
    case 14:
        if (Ship.docked && View.lasers == 3) Next(EKeys::Enter);
        break;
    case 15:
        if (!Ship.docked && View.pilotHull < 116000) Next(EKeys::R);
        break;
    case 16:
        if (View.revision != 7) break;
        // Switch both selectors and exercise no-launcher and unload feedback.
        if (View.handledPress == 1)
        {
            Key(EKeys::K);
            Key(EKeys::O);
            Waiting = 14;
        }
        else if (View.handledPress == 2 && View.launcherType == 5 && Pilot->Kite == 1)
        {
            Key(EKeys::G);
            Waiting = 14;
        }
        else if (View.handledPress == 3 && View.rocketResult == DorbitFlight::RocketResult::Unfitted)
        {
            Key(EKeys::U);
            Waiting = 14;
        }
        else if (View.handledPress == 4 && View.rocketResult == DorbitFlight::RocketResult::Unloaded)
        {
            Key(EKeys::B);
            Key(EKeys::Tab);
            Key(EKeys::Up);
            Next(EKeys::T);
        }
        break;
    case 17:
        if (Pilot->Panel == EServicePanel::Armory) Next(EKeys::One);
        break;
    case 18:
        if (View.revision == 8) { Key(EKeys::Down); Next(EKeys::Tab); }
        break;
    case 19:
        if (Pilot->Panel == EServicePanel::Foundry && Pilot->ModuleIndex == 1) Next(EKeys::Six);
        break;
    case 20:
        if (Pilot->bForecast && Pilot->ForecastOre == DorbitFlight::FoundryBalance::Sunsteel)
        {
            Key(EKeys::Down);
            Key(EKeys::Left);
            Key(EKeys::Four); // A power command in the forecast must do nothing.
            Waiting = 14;
        }
        else if (Pilot->bForecast && Pilot->ForecastOre == DorbitFlight::FoundryBalance::Violetite &&
            Pilot->ForecastHour == 23 && View.revision == 8 && View.foundry.enabled[1])
        {
            Key(EKeys::Six);
            Waiting = 14;
        }
        else if (!Pilot->bForecast && !Pilot->bCollectors && View.revision == 8)
        {
            Key(EKeys::Seven);
            Waiting = 14;
        }
        else if (Pilot->bCollectors && View.revision == 8 && Pilot->CollectorIndex == 0)
        {
            Key(EKeys::Down);
            Key(EKeys::Four); // A robot order must never change module power.
            Waiting = 14;
        }
        else if (Pilot->bCollectors && Pilot->CollectorIndex == 1 && View.revision == 8 && View.foundry.enabled[1])
        {
            Key(EKeys::One);
            Waiting = 14;
        }
        else if (Pilot->bCollectors && View.revision == 9 && View.foundry.robots[1].count == 1)
        {
            Key(EKeys::Seven);
            Waiting = 14;
        }
        else if (!Pilot->bForecast && !Pilot->bCollectors && View.revision == 9)
        {
            Key(EKeys::Four);
            Waiting = 14;
        }
        else if (!Pilot->bForecast && !Pilot->bCollectors && View.revision == 10) Next(EKeys::Tab);
        break;
    case 21:
        if (Pilot->Panel == EServicePanel::Research) Next(EKeys::One);
        break;
    case 22:
        if (View.result == uint32(DorbitFlight::StationResult::NeedPoint)) Next(EKeys::Tab);
        break;
    case 23:
        if (Pilot->Panel == EServicePanel::Extras) Next(EKeys::One);
        break;
    case 24:
        if (View.result == uint32(DorbitFlight::StationResult::InsufficientCredits)) Next(EKeys::Tab);
        break;
    case 25:
        if (Pilot->Panel == EServicePanel::Generators) Next(EKeys::Three);
        break;
    case 26:
        if (View.result == uint32(DorbitFlight::StationResult::EmptySlot)) { Key(EKeys::Up); Next(EKeys::Tab); }
        break;
    case 27:
        if (Pilot->Panel == EServicePanel::Lasers && Pilot->LaserIndex == 4) Next(EKeys::One);
        break;
    case 28:
        if (View.result == uint32(DorbitFlight::StationResult::RewardLaser)) { Key(EKeys::Right); Next(EKeys::Tab); }
        break;
    case 29:
        if (Pilot->Panel == EServicePanel::Shipping && Pilot->Manifest[0] == 1) Next(EKeys::One);
        break;
    case 30:
        if (View.result == uint32(DorbitFlight::StationResult::NoTransport) && !View.cargo && View.credits >= 85)
        {
            // This isolated guest needs one of each alloy made from the same
            // 20 Frostspar. Leave five Cinderite for two different sales.
            DorbitFlight::Cargo Box{25, 20, 20, 9, 9};
            DorbitFlight::collectCargo(Pilot->Solo->pilot(0).cargo, Box);
            BeforeCargoSale = View.credits;
            Key(EKeys::Up);
            Next(EKeys::Tab);
        }
        break;
    case 31:
        if (Pilot->Panel == EServicePanel::Cargo && View.cargo == 83) Next(EKeys::Up);
        break;
    case 32:
        if (Pilot->CargoIndex == 6) Next(EKeys::Three);
        break;
    case 33:
        if (View.revision == 11 && View.hold[6] == 1 && View.hold[0] == 5 && View.cargo == 6) Next(EKeys::Down);
        break;
    case 34:
        Key(EKeys::Right);
        Next(EKeys::Down);
        break;
    case 35:
        if (Pilot->CargoIndex == 0 && Pilot->CargoAmount == 2) Next(EKeys::One);
        break;
    case 36:
        if (View.revision == 12 && View.hold[0] == 3 && View.credits == BeforeCargoSale + 20) Next(EKeys::Two);
        break;
    case 37:
        if (View.revision == 13 && View.cargo == 1)
        {
            DorbitFlight::Cargo Box{0, 0, 0, 1, 1, 0, 0, 1};
            DorbitFlight::collectCargo(Pilot->Solo->pilot(0).cargo, Box);
            Next(EKeys::Tab);
        }
        break;
    case 38:
        if (Pilot->Panel == EServicePanel::Boosts && View.cargo == 4) Next(EKeys::One);
        break;
    case 39:
        if (View.revision == 14) Next(EKeys::Down);
        break;
    case 40:
        if (Pilot->BoostIndex == 1) Next(EKeys::Four);
        break;
    case 41:
        if (View.revision == 15 && Ship.speed == 4510) Next(EKeys::Up);
        break;
    case 42:
        Key(EKeys::Up);
        Next(EKeys::One);
        break;
    case 43:
        if (View.result == uint32(DorbitFlight::StationResult::ConfirmBoost) && View.revision == 15 && View.cargo == 2)
        {
            Key(EKeys::LeftShift);
            Next(EKeys::One);
        }
        break;
    case 44:
        if (View.revision == 16 && View.lasers == 3 && View.cargo == 1 && Ship.speed == 4510 &&
            View.pilotHull == 116000 && View.pilotShield == 1000) Next(EKeys::Tab);
        break;
    case 45:
        if (Pilot->Panel == EServicePanel::Shipyard && Pilot->ShipIndex == 0) Next(EKeys::One);
        break;
    case 46:
        // Some Shipyard layouts arm the purchase on the first press. Confirm
        // only the unchanged Pinhole offer, never a new quote after a timeout.
        if (View.revision == 17) ++SmokeStep;
        else if (View.revision == 16 && Pilot->Panel == EServicePanel::Shipyard && Pilot->ShipIndex == 0 &&
            Pilot->ServicePointer.confirmed(Pilot->ServicePointer.armed, Pilot->ServiceOffer(), FPlatformTime::Seconds()))
            Next(EKeys::One);
        break;
    case 47:
        if (View.revision == 17 && View.yard.owns(0) && View.yard.active == DorbitFlight::Waymark) Next(EKeys::Tab);
        break;
    case 48:
        // Store the second laser on Waymark, then fit that unit to Pinhole.
        if (Pilot->Panel == EServicePanel::Lasers && Pilot->LaserSlot == 1) Next(EKeys::Three);
        else { Key(EKeys::Tab); Waiting = 14; }
        break;
    case 49:
        if (View.revision != 18 || View.stored != 1) break;
        if (Pilot->Panel == EServicePanel::Shipyard) Next(EKeys::Two);
        else { Key(EKeys::Tab); Waiting = 14; }
        break;
    case 50:
        if (View.revision == 19 && View.yard.active == 0 && !View.lasers) Next(EKeys::Tab);
        break;
    case 51:
        if (Pilot->Panel == EServicePanel::Services) Next(EKeys::Three);
        break;
    }
}

// This guest flies to Comms Check, tracks a job and jumps with the escort.
void AFlightSector::CheckCrew()
{
    auto* PC = GetWorld()->GetFirstPlayerController();
    auto* Pilot = PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    if (!Pilot) return;
#if !UE_BUILD_SHIPPING
    if (Pilot->IsCockpitCheck()) return;
    if (FParse::Param(FCommandLine::Get(), TEXT("DorbitStoryCheck")))
    {
        bCrew = false;
        if (!Pilot->bCrewCheck || !Pilot->Guest || Pilot->Link || Pilot->bSaveError ||
            !DorbitFlight::checkPackagedCampaign({Pilot->Shapes.GetData(), Pilot->Shapes.Num()}))
            UE_LOG(LogFlightTrial, Error, TEXT("Packaged campaign check failed"));
        UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, true);
        return;
    }
#endif
    const auto& View = Pilot->Combat.View;
    const auto& Story = View.campaign.state;
    const int32 Tracked = View.jobs.state.tracked;
    const bool bOutpost = FParse::Param(FCommandLine::Get(), TEXT("DorbitOutpost"));
    if (++JourneyTick > (bOutpost ? 4500 : 1500) || Pilot->bSaveError || !Pilot->Escort || !Pilot->bCampaign)
    {
        UE_LOG(LogFlightTrial, Error, TEXT("Crew check failed stage=%d returning=%d step=%d tracked=%d revision=%u panel=%d"),
            SmokeStep, int32(bCrewReturn), int32(Story.step), Tracked, View.revision, int32(Pilot->Panel));
        UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, true);
        return;
    }
    const auto Key = [&](FKey Name, bool bDown)
    {
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(Name, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
    };
    if (Waiting)
    {
        if (Waiting == 5 && CrewKey.IsValid())
        {
            Key(CrewKey, false);
            if (CrewKey == EKeys::N) Key(EKeys::LeftAlt, false);
            if (bOutpost && SmokeStep == 3 && CrewKey == EKeys::Right) Key(EKeys::One,false);
            CrewKey = FKey();
        }
        --Waiting;
        return;
    }
    const auto Press = [&](FKey Name)
    {
        if (Name == EKeys::N) Key(EKeys::LeftAlt, true);
        // Request a permanent specialization on the same tick as changing
        // the path. Only navigation should take effect. Step 3 buys it later.
        if (bOutpost && SmokeStep == 2 && Name == EKeys::Right) Key(EKeys::One,true);
        Key(Name, true);
        CrewKey = Name;
        ++SmokeStep;
        Waiting = 5;
    };
    const auto Capture = [&](const TCHAR* Name)
    {
        FScreenshotRequest::RequestScreenshot(
            FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / Name), false, false);
        ++SmokeStep;
        Waiting = 5;
    };
#if !UE_BUILD_SHIPPING
    if (!bCrewReturn && bOutpost)
        return CheckOutpost(*Pilot, PC, Press, Capture);
#endif
    // Only after capturing and checking the unchanged return profile, fly
    // through one cache and one hostile story site on this disposable guest.
    if (bCrewReturn && SmokeStep >= 2)
    {
        namespace Field = DorbitFlight::Expedition;
        namespace Mission = DorbitFlight::Campaign;
        const auto Cache = Field::memory(0);
        auto& Ship = Pilot->Drive.Ship;
        const auto& Survey = View.expedition.state;
        constexpr uint8 FirstLight = uint8(Mission::index("first_light"));
        if (!Pilot->Solo || Ship.map || Ship.rescue) return;
        switch (SmokeStep)
        {
        case 2:
            if (Survey.receiving(Ship) && MemoryFragments.Num() == 9 && MemoryFragments[0]->IsVisible())
                Capture(TEXT("LostMemory.png"));
            return;
        case 3:
            DorbitFlight::SectorRoutes::place(Ship, Cache);
            ++SmokeStep;
            return;
        case 4:
            if (Survey.recovered(0) && !MemoryFragments[0]->IsVisible() && View.credits == 20300 && View.points == 2)
            {
                auto& Live = Pilot->Solo->pilot(0);
                Live.campaign = {FirstLight};
                DorbitFlight::SectorRoutes::place(Ship, Mission::site(Live.campaign, 0).position);
                Ship.yaw = 180;
                Pilot->SetActorRotation(FRotator(0., Ship.yaw, 0.));
                ++SmokeStep;
            }
            return;
        case 5:
            if (View.campaign.intercept == FirstLight + 1 && !View.contacts[DorbitFlight::ContactCount].respawn &&
                Contacts[DorbitFlight::ContactCount]->IsVisible())
                Capture(TEXT("FirstLight.png"));
            return;
        case 6:
        {
            // After verifying the tracked job and intercept, stage a shared
            // defense warning during the guest's real Far dish scan. Another
            // pilot can already have commissioned the outpost in this sector.
            auto& World = *Pilot->Solo;
            auto& Live = World.pilot(0);
            Live.jobs.tracked = -1;
            const auto Axis = Mission::flightPoint(Mission::Hubs[0]) - Ship.position();
            const auto Facing = FVector(Axis.x, Axis.y, Axis.z).Rotation();
            Ship.yaw = float(Facing.Yaw + 6.);
            Ship.pitch = float(Facing.Pitch);
            Pilot->SetActorRotation(FRotator(Ship.pitch, Ship.yaw, 0.));
            DorbitFlight::Ship Ships[DorbitFlight::Capacity]{Ship};
            std::mt19937 Random(24);
            for (int I = 0; I < DorbitFlight::Assault::FirstDelay && !World.assault.active(); ++I)
                World.assault.advance(World.fight(0), Ships, World.gates.keys, Live.defender(), true, false, Random);
            ++SmokeStep;
            return;
        }
        case 7:
            if (View.assault.phase == DorbitFlight::Assault::Phase::Warning && Tracked < 0 &&
                Story.step == FirstLight && View.campaign.scanning >= 60)
                Capture(TEXT("DefenseScan.png"));
            return;
        case 8:
        {
            // Stage a remote discovery on this disposable return pilot. Fly
            // the journal with speech off and leave the actual ship in M1.
            auto& Remote = Pilot->Solo->pilot(0).expedition;
            Remote.signals |= Field::State::bit(4, 0);
            Remote.archive |= Field::State::bit(4, 0);
            Pilot->Radio.Level = 0;
            Key(EKeys::N, true);
            CrewKey = EKeys::N;
            Waiting = 5;
            ++SmokeStep;
            return;
        }
        case 9:
            if (Pilot->Chart.bJournal && !Pilot->Chart.Ledger) Press(EKeys::Left);
            return;
        case 10:
            if (Pilot->Chart.Ledger == 4) Press(EKeys::Down);
            return;
        case 11:
            if (Pilot->Chart.Record == 0 && Survey.recording(4, 0) == 0) Press(EKeys::Home);
            return;
        case 12:
            if (!Pilot->Radio.IsReplayingRecord(7, 0) && !Pilot->Radio.Level && Pilot->Chart.bJournal)
                Capture(TEXT("RemoteReport.png"));
            return;
        case 13:
            UE_LOG(LogFlightTrial, Display, TEXT("DORBIT_ARCHIVE_OK map=7 slot=0 speech=0"));
            UE_LOG(LogFlightTrial, Display, TEXT("DORBIT_INTERCEPT_OK memory=1 contacts=%u"),
                View.contacts[DorbitFlight::ContactCount].id);
            UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, true);
            return;
        }
    }
    namespace Hunts = DorbitFlight::Hunts;
    const bool bHunts = Hunts::count(View) == 3 && Hunts::valid(View) &&
        Hunts::find(View, DorbitFlight::Species::Scout) && Hunts::find(View, DorbitFlight::Species::Sentinel) &&
        Hunts::find(View, DorbitFlight::Species::Heavy);
    const bool bSaved = bHunts && Story.step == 1 && Tracked == DorbitFlight::RollCall::Rescue;
    if (JourneyTick < 45 || Pilot->Action || (!Pilot->Drive.Ship.docked && !Pilot->Escort->flying())) return;
    if (!bCrewReturn)
    {
        switch (SmokeStep)
        {
        case 0:
            if (!Pilot->Drive.Ship.docked && !Hunts::count(View)) Press(EKeys::Enter);
            return;
        case 1:
            if (Pilot->Drive.Ship.docked && Pilot->Panel == EServicePanel::Services) Press(EKeys::Eight);
            return;
        case 2:
        case 4:
        case 6:
            if (Pilot->Panel == EServicePanel::Hunts && Pilot->HuntBoard.selected == SmokeStep / 2 - 1)
                Press(EKeys::Five);
            return;
        case 3:
        case 5:
            if (Hunts::count(View) == (SmokeStep - 1) / 2) Press(EKeys::Down);
            return;
        case 7:
            if (bHunts && Pilot->Drive.Ship.docked) Capture(TEXT("HuntBoard.png"));
            return;
        case 8:
            Press(EKeys::Tab);
            return;
        case 9:
            if (Pilot->Panel == EServicePanel::Services && Pilot->Drive.Ship.docked) Capture(TEXT("HuntsDocked.png"));
            return;
        case 10:
            Press(EKeys::Enter);
            return;
        case 11:
            if (!Pilot->Drive.Ship.docked && !Pilot->bStation && bHunts) Capture(TEXT("HuntsFlight.png"));
            return;
        case 12:
            if (Story.step == 0 && Tracked == -1) Press(EKeys::L);
            return;
        case 13:
            if (Pilot->bStation && Pilot->Panel == EServicePanel::Journal) Capture(TEXT("Journal.png"));
            return;
        case 14:
            Pilot->Waypoint = INDEX_NONE;
            Press(EKeys::N);
            return;
        case 15:
            if (Pilot->bStation && Pilot->Panel == EServicePanel::Journal && Pilot->Waypoint == 0)
            {
                UE_LOG(LogFlightTrial, Display, TEXT("DORBIT_JOURNAL_MARKER selected=0"));
                Press(EKeys::L);
            }
            return;
        case 16:
            if (!Pilot->bStation && Story.step == 0) Press(EKeys::Z);
            return;
        case 17:
            if (Story.step == 1 && !Pilot->Drive.Navigator.enabled()) Press(EKeys::PageUp);
            return;
        case 18:
            if (Pilot->bStation && Pilot->Panel == EServicePanel::RollCall) Press(EKeys::Three);
            return;
        case 19:
            if (bSaved) Capture(TEXT("RollCall.png"));
            return;
        case 20:
            Press(EKeys::PageUp);
            return;
        case 21:
            if (!Pilot->bStation && !Pilot->HasWaypoint())
            {
                Key(EKeys::Gamepad_LeftShoulder, true);
                Press(EKeys::Gamepad_FaceButton_Top);
            }
            return;
        case 22:
            Key(EKeys::Gamepad_LeftShoulder, false);
            if (Pilot->Drive.Navigator.enabled() && Pilot->Waypoint == FFlightChart::Dynamic &&
                Pilot->Chart.Selection.Key.kind == DorbitFlight::Navigation::Kind::Job)
                Press(EKeys::P);
            return;
        case 23:
            if (Pilot->Drive.Navigator.enabled()) return;
            DorbitFlight::SectorRoutes::place(Pilot->Drive.Ship, DorbitFlight::SectorRoutes::link(0, 1)->position);
            Press(EKeys::J);
            return;
        case 24:
            if (Pilot->Drive.Ship.map == 1 && VisibleSector == 1 && Pilot->Escort->ship.map == 1)
                Capture(TEXT("CrewJump.png"));
            return;
        case 25:
            Press(EKeys::Z);
            return;
        case 26:
            if (Pilot->DestinationIndex != 0 || !Pilot->Drive.Navigator.enabled() || !Pilot->HasWaypoint()) return;
            UE_LOG(LogFlightTrial, Display, TEXT("DORBIT_GUIDANCE_OK pad_job=1 cancel=1 story_gate=1"));
            Press(EKeys::Z);
            return;
        }
    }
    else if (!SmokeStep && bSaved && !Pilot->bStation && Pilot->Drive.Ship.map == 0 && Pilot->Escort->ship.map == 0)
    {
        Capture(TEXT("CrewReturn.png"));
        return;
    }
    if (!SmokeStep) return;
    if (!bSaved || Pilot->bStation || !Pilot->EscortMesh || !Pilot->EscortMesh->IsVisible()) return;
    UE_LOG(LogFlightTrial, Display,
        TEXT("DORBIT_CREW_OK returning=%d step=%d tracked=%d hunts=%d credits=%u revision=%u"),
        int32(bCrewReturn), int32(Story.step), Tracked, Hunts::count(View), View.credits, View.revision);
    if (bCrewReturn)
    {
        const auto Cache = DorbitFlight::Expedition::memory(0);
        DorbitFlight::SectorRoutes::place(Pilot->Drive.Ship, Cache - DorbitFlight::Vector{7500., 0., 0.});
        ++SmokeStep;
        return;
    }
    UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, true);
}


#if !UE_BUILD_SHIPPING
// Reuse the crew check's isolated guest, tick limit, key releases and capture delays.
void AFlightSector::CheckOutpost(AFlightPilot& Pilot, APlayerController* PC, TFunctionRef<void(FKey)> Press,
    TFunctionRef<void(const TCHAR*)> Capture)
{
    using namespace DorbitFlight;
    namespace A = DorbitFlight::Assault;
    const auto& View = Pilot.Combat.View;
    auto& Craft = Pilot.Drive.Ship;
    if (JourneyTick < 45 || Pilot.Action || !Pilot.bCrewCheck || !Pilot.Guest || !Pilot.Solo ||
        Pilot.Link || Craft.map || Craft.rescue || Pilot.IsHUDHidden()) return;
    if (SmokeStep > 21) return CheckDefense(Pilot, PC, Capture);
    auto& Solo = *Pilot.Solo;
    auto& Live = Solo.pilot(0);
    const auto& Fit = View.utilities.hulls[Waymark];
    const auto Grade = View.engineering.fitted[Waymark].lasers[0];
    const bool bConfirmed = View.handled == Pilot.Request && View.result == uint32(StationResult::Ok);
    switch (SmokeStep)
    {
    case 0:
        if (View.revision || View.credits != 18000 || Grade || View.utilities.owned[2] ||
            View.campaign.state.step || !View.foundry.started() || Craft.docked) return;
        // Fund one controller and two laser levels. Freeze production across UTC minute boundaries.
        Live.credits += Utilities::Catalog[2].price;
        Pilot.Guest->production.enabled[FoundryBalance::Solar] = 0;
        Pilot.Guest->production.stock[FoundryBalance::Emberglass] = 6;
        Pilot.Guest->production.stock[FoundryBalance::Jadesteel] = 3;
        Pilot.Escort->enabled = false;
        return Press(EKeys::Enter);
    case 1:
        if (Craft.docked && Pilot.bStation && Pilot.Panel == EServicePanel::Services) Press(EKeys::Zero);
        return;
    case 2:
        if (Pilot.Panel == EServicePanel::Engineering) Press(EKeys::Right);
        return;
    case 3:
        if (Pilot.Workshop.alternate && !Grade && !View.revision && View.credits == 1518000 &&
            Pilot.DisplayedUpgrade.ready && Pilot.DisplayedUpgrade.order[5] == Engineering::MaxLevel+1) Press(EKeys::One);
        return;
    case 4:
        if (bConfirmed && View.revision == 1 && View.credits == 1517750 &&
            View.foundry.stock[FoundryBalance::Emberglass] == 4 && View.foundry.stock[FoundryBalance::Jadesteel] == 2 &&
            Grade == Engineering::MaxLevel + 1 && Live.laserGrades[0] == Grade &&
            Pilot.bStation && Pilot.Panel == EServicePanel::Engineering) Capture(TEXT("Engineering.png"));
        return;
    case 5: case 6: case 7: case 8: case 9:
        return Press(EKeys::Tab); // Back to Services, then Extras.
    case 10:
        if (Pilot.Panel == EServicePanel::Extras && !Pilot.bUtilities) Press(EKeys::Right);
        return;
    case 11: case 12:
        return Press(EKeys::Down);
    case 13:
        if (Pilot.bUtilities && Pilot.UtilityIndex == 2) Press(EKeys::One);
        return;
    case 14:
        if (bConfirmed && View.revision == 2 && View.credits == 17750 && View.utilities.owned[2] == 1 &&
            !Fit.fitted) Press(EKeys::Two);
        return;
    case 15:
        if (bConfirmed && View.revision == 3 && Fit.fitted == Utilities::Ammo && !Fit.enabled) Press(EKeys::Four);
        return;
    case 16:
        if (bConfirmed && View.revision == 4 && Fit.enabled == Utilities::Ammo && Pilot.bStation &&
            Pilot.Panel == EServicePanel::Extras && Pilot.bUtilities) Capture(TEXT("Utilities.png"));
        return;
    case 17:
        // The defense HUD unlocks before Aegis is commissioned at the end of Long Distance.
        Live.campaign = {uint8(Campaign::index("ore_tax"))};
        return Press(EKeys::Enter);
    case 18:
    {
        if (Craft.docked || Pilot.bStation || !Solo.commissioned || Solo.assault.active()) return;
        // Skip only the quiet timer and warning. SectorWorld launches and flies the wave.
        Ship Ships[Capacity]{Craft};
        std::mt19937 Random(24);
        const auto Advance = [&] {
            Solo.assault.advance(Solo.fight(0), Ships, Solo.gates.keys, Live.defender(), Solo.commissioned, false, Random);
        };
        for (int I = 0; I < A::FirstDelay && !Solo.assault.active(); ++I) Advance();
        for (int I = 1; I < A::WarningTicks; ++I) Advance();
        ++SmokeStep;
        return;
    }
    }

    const auto& Event = View.assault;
    if (Event.phase != A::Phase::Fighting || Event.wave != 1 || Event.left != 3 ||
        !validRoster(View, 0) || Emitters.Num() != 3 || Contacts.Num() < int32(FleetContacts)) return;
    const int32 Lane = Event.lanes == 1 ? 0 : Event.lanes == 2 ? 1 : 2;
    auto* Core = Emitters[Lane].Get();
    const auto& Scout = View.contacts[WorldContacts];
    if (Event.lanes != (1 << Lane) || !Core->IsVisible() || !Core->GetStaticMesh() ||
        Scout.respawn || !Contacts[WorldContacts]->IsVisible() || !Contacts[WorldContacts]->GetStaticMesh()) return;
    const FVector BeaconPoint = Core->GetComponentLocation();
    // Cycle to a different emitter so the attack indicator and selection
    // cannot accidentally pass as the same cue in the flight capture.
    const auto& SelectedEmitter = A::Emitters[(Lane + 1) % 3];
    const FVector SelectedPoint(SelectedEmitter.point.x, SelectedEmitter.point.y, SelectedEmitter.point.z);
    if (SmokeStep == 19)
    {
        if (!Pilot.HasWaypoint() || !Pilot.WaypointPosition().Equals(SelectedPoint))
        {
            Press(EKeys::N);
            --SmokeStep;
            return;
        }
        // Meet the Scouts broadside with the lead ship clear of the radio panel on the left.
        const FVector Delta = TargetPosition(Scout.id) - BeaconPoint;
        if (Delta.Size() > 19000.) return;
        const FVector Aim = BeaconPoint + Delta * .7;
        const FVector Position = Aim + FVector::CrossProduct(Delta, FVector::UpVector).GetSafeNormal() * 22500.
            + FVector(0., 0., 4000.);
        SectorRoutes::place(Craft, {Position.X, Position.Y, Position.Z});
        Pilot.SetActorRotation((Aim - Position).Rotation());
        ++SmokeStep;
        Waiting = 12;
        return;
    }
    if (SmokeStep == 20)
    {
        if (!Pilot.HasWaypoint() || !Pilot.WaypointPosition().Equals(SelectedPoint)) return;
        FVector2D Pixel;
        float Radius;
        if (!PC->PlayerCameraManager || !PC->ProjectWorldLocationToScreen(BeaconPoint, Pixel, true) ||
            Pixel.X < 64 || Pixel.X > 1510 || Pixel.Y < 220 || Pixel.Y > 880 ||
            !Pilot.ClearSight(PC->PlayerCameraManager->GetCameraLocation(), BeaconPoint) ||
            !Pilot.ProjectContact(*PC, Scout.id, Pixel, Radius) || Pixel.X < 650) return;
        return Capture(TEXT("Assault.png"));
    }
    if (Grade != Engineering::MaxLevel + 1 || Fit.enabled != Utilities::Ammo) return;
    CheckApproach(Pilot, *PC);
    if (SmokeStep != 22) return;
    UE_LOG(LogFlightTrial, Display,
        TEXT("DORBIT_OUTPOST_OK hunter=%u quartermaster=1 credits=%u revision=%u wave=%u scouts=%u lane=%d arrived=%s"),
        Engineering::level(Grade), View.credits, View.revision, Event.wave, Event.left, Lane + 1,
        UTF8_TO_TCHAR(SelectedEmitter.name));
}

void AFlightSector::CheckDefense(AFlightPilot& Pilot, APlayerController* PC, TFunctionRef<void(const TCHAR*)> Capture)
{
    using namespace DorbitFlight;
    namespace A = DorbitFlight::Assault;
    const auto& View = Pilot.Combat.View;
    const auto& Event = View.assault;
    auto& Craft = Pilot.Drive.Ship;
    auto& Solo = *Pilot.Solo;
    auto& Live = Solo.pilot(0);
    const Field MapOne{Pilot.Shapes.GetData(), Pilot.Shapes.Num()};
    const auto Fail = [&] {
        UE_LOG(LogFlightTrial, Error, TEXT("Outpost defense failed step=%d phase=%u wave=%u left=%u stage=%u mask=%u volley=%u"),
            SmokeStep, uint32(Event.phase), uint32(Event.wave), uint32(Event.left), uint32(Event.stage),
            uint32(Event.credited), uint32(Live.volley));
        UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, true);
    };
    if (Craft.docked || Pilot.Escort->enabled || !validRoster(View, 0) || Event.pilots != 1 ||
        Contacts.Num() < int32(FleetContacts)) return Fail();

    // As in the portable defense test, accelerate the disposable pilot's laser.
    // The real lock, sight line, damage, generations, wave credit and awards
    // still go through the guest's SectorWorld. Never edit the fleet or event.
    const auto Fire = [&](uint32 Slot) {
        const auto& Enemy = Solo.fight(0).enemies[WorldContacts + Slot];
        Ship Ships[Capacity]{Craft};
        DorbitFlight::Input Commands[Capacity]{};
        auto& Shot = Commands[0];
        Shot.fire = 1;
        Shot.target = Enemy.id;
        Shot.encounter = Enemy.life;
        Shot.life = Craft.life;
        for (const float Yaw : {0.f, 90.f, -90.f, 180.f})
        {
            Ship Facing;
            Facing.yaw = Yaw;
            const auto Origin = Enemy.position - rotate(Facing, {5000., 0., 0.});
            if (SectorRoutes::protectedArea(0, Origin) || !clearSegment(MapOne, Origin, Enemy.position)) continue;
            SectorRoutes::place(Ships[0], Origin);
            Shot.yaw = Ships[0].yaw = Yaw;
            Ships[0].pitch = 0.f;
            if (!Shot.valid(View.contactCount(0))) return false;
            const double Damage = Live.fittedDamage;
            Live.reload = 0;
            Live.fittedDamage = 500000.;
            Solo.advance(Ships, Commands, MapOne);
            Live.fittedDamage = Damage;
            Pilot.Guest->progress(Ships[0], Live, Solo.campaignTick());
            return Live.volley == Volley::Fired && validRoster(Solo.view(0), 0);
        }
        return false;
    };
    const auto Visible = [&](uint32 Slot, Species Kind) {
        const auto& Unit = View.contacts[WorldContacts + Slot];
        const auto* Mesh = Contacts[WorldContacts + Slot].Get();
        return Unit.species == Kind && Unit.available() && Mesh->IsVisible() && Mesh->GetStaticMesh();
    };
    const auto LeadOnScreen = [&] {
        FVector2D Pixel;
        float Radius;
        return Pilot.ProjectContact(*PC, WorldContacts + 1, Pixel, Radius) &&
            Pixel.X >= 640 && Pixel.X <= 1350 && Pixel.Y >= 200 && Pixel.Y <= 770;
    };
    Ship Parked[Capacity]{Craft};
    SectorRoutes::place(Parked[0], {});
    std::mt19937 Random(24);
    const auto AdvanceClock = [&] {
        Solo.assault.advance(Solo.fight(0), Parked, Solo.gates.keys, Live.defender(), Solo.commissioned, false, Random);
    };
    switch (SmokeStep)
    {
    case 22: case 25: case 28: case 38:
    {
        // Clear each ordinary wave, including the first of a second assault.
        if (SmokeStep == 22) Pilot.Drive.CancelRoute();
        const uint32 Wave = SmokeStep == 38 ? 1 : 1 + (SmokeStep - 22) / 3;
        if (Event.phase != A::Phase::Fighting || Event.wave != Wave || Event.left != (Wave == 1 ? 3 : 4)) return Fail();
        for (uint32 I = 0; I < Event.left; ++I) if (!Fire(I)) return Fail();
        const auto Interval = Solo.view(0).assault;
        if (Interval.phase != A::Phase::Interval || Interval.credited != (1u << Wave) - 1) return Fail();
        Craft = Parked[0];
        for (int I = 1; I < A::IntervalTicks; ++I) AdvanceClock();
        DefenseCredits = Live.credits;
        ++SmokeStep;
        return;
    }
    case 23: case 26: case 29:
    {
        // Frame the actual lead craft after the next wave has reused the slots.
        const uint32 Wave = 2 + (SmokeStep - 23) / 3;
        if (Event.phase != A::Phase::Fighting || Event.wave != Wave || Event.left != (Wave == 4 ? 2 : 4)) return Fail();
        // Clear the distant Sentinel before the optional uninterrupted take.
        if (BossRun && Wave == 4 && !Fire(1)) return Fail();
        const auto Aim = TargetPosition(WorldContacts + 1);
        const FVector Position = Aim + FVector(-18500., 0., 6600.);
        SectorRoutes::place(Craft, {Position.X, Position.Y, Position.Z});
        Pilot.SetActorRotation((Aim - Position).Rotation());
        ++SmokeStep;
        Waiting = BossRun && Wave == 4 ? 30 : 12;
        if (BossRun && Wave == 4)
        {
            MotionTick = 0;
            Pilot.Waypoint = Pilot.DestinationIndex = INDEX_NONE;
        }
        return;
    }
    case 24:
        if (!Visible(0, Species::Sentinel) || !Visible(1, Species::Sentinel) ||
            !Visible(2, Species::Scout) || !Visible(3, Species::Scout) || !LeadOnScreen()) return Fail();
        return Capture(TEXT("AssaultWave2.png"));
    case 27:
        if (!Visible(0, Species::Heavy) || !Visible(1, Species::Sentinel) ||
            !Visible(2, Species::Scout) || !Visible(3, Species::Scout) || !LeadOnScreen()) return Fail();
        return Capture(TEXT("AssaultWave3.png"));
    case 30:
        if (BossRun) return CheckBossMotion(Pilot, *PC);
        if (Event.stage != A::Stage::Shield || !Visible(0, Species::Harbinger) ||
            !Visible(1, Species::Sentinel) || !LeadOnScreen()) return Fail();
        return Capture(TEXT("Harbinger.png"));
    case 31:
        // Remove the escort, break the shield, then challenge the active barrier.
        if (!Fire(1) || !Fire(0) || !Fire(0)) return Fail();
        ++SmokeStep;
        Waiting = 8;
        return;
    case 32:
        if (Event.stage != A::Stage::Barrier || Event.escorts != 3 || Event.left != 4 ||
            View.contacts[WorldContacts].hull != 70000 || View.contacts[WorldContacts].shield != 30000 ||
            !Visible(0, Species::Harbinger) || !LeadOnScreen()) return Fail();
        for (uint32 I = 2; I < 5; ++I) if (!Visible(I, Species::ShieldDrone)) return Fail();
        return Capture(TEXT("HarbingerBarrier.png"));
    case 33:
        if (!Fire(2) || !Fire(3) || !Fire(4)) return Fail();
        ++SmokeStep;
        Waiting = 8;
        return;
    case 34:
        if (Event.stage != A::Stage::Exposed || Event.escorts || Event.left != 1 ||
            View.contacts[WorldContacts].shield || !Visible(0, Species::Harbinger) || !LeadOnScreen()) return Fail();
        return Capture(TEXT("HarbingerExposed.png"));
    case 35:
        // The hull itself pays 10,000 credits in addition to the four-wave award.
        DefenseCredits = Live.credits + 70000;
        if (!Fire(0) || Live.credits != DefenseCredits || Live.points != View.points + 4 ||
            Live.pulse[2] != View.pulse[2] + 5000) return Fail();
        ++SmokeStep;
        Waiting = 8;
        return;
    case 36:
        if (Event.phase != A::Phase::Victory || Event.wave != 4 || Event.credited != 15 || Event.jam ||
            View.credits != DefenseCredits || Pilot.Guest->profile.credits != View.credits ||
            Pilot.Guest->profile.points != View.points || Pilot.Guest->profile.arms.pulse != View.pulse) return Fail();
        return Capture(TEXT("OutpostVictory.png"));
    case 37:
        Craft = Parked[0];
        Pilot.SetActorRotation(FRotator::ZeroRotator);
        for (int I = 0; I < A::Aftermath + A::Recurrence &&
            Solo.assault.view(Solo.gates.keys[0]).phase != A::Phase::Warning; ++I) AdvanceClock();
        if (Solo.assault.view(Solo.gates.keys[0]).phase != A::Phase::Warning) return Fail();
        for (int I = 1; I < A::WarningTicks; ++I) AdvanceClock();
        ++SmokeStep;
        return;
    case 39:
    {
        // Stay in the protected berth. Batch up to four simulated seconds per
        // rendered frame, stopping at the first defeat or the 15-minute limit.
        if (Event.phase != A::Phase::Fighting || Event.wave != 2 || SiegeTicks >= 900 * 60) return Fail();
        DorbitFlight::Input Idle[Capacity]{};
        Idle[0].life = Craft.life;
        for (int I = 0; I < 240 && Solo.assault.running(); ++I, ++SiegeTicks)
            Solo.advance(Parked, Idle, MapOne);
        Craft = Parked[0];
        if (!Solo.assault.running()) ++SmokeStep;
        return;
    }
    case 40:
        if (Event.phase != A::Phase::Defeat || Event.credited != 1 || Event.jam != 600 ||
            !Solo.gates.relayJammed || Event.integrity[0] || Event.integrity[1] || Event.integrity[2] ||
            View.credits != DefenseCredits + 2250 || Pilot.Guest->profile.credits != View.credits) return Fail();
        return Capture(TEXT("OutpostDefeat.png"));
    case 41:
        break;
    default:
        return Fail();
    }
    UE_LOG(LogFlightTrial, Display,
        TEXT("DORBIT_DEFENSE_OK waves=4 drones=3 exposed=1 victory=15 defeat=1 jam=%u"), uint32(Event.jam));
    UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, true);
}
#endif

// Only the isolated return guest receives parts, after all economy checks.
// Assembly, travel, the countdown and combat use the real authority.
void AFlightSector::CheckArena(AFlightPilot* Pilot, APlayerController* PC)
{
    namespace Gates = DorbitFlight::GalaxyGates;
    auto& Ship = Pilot->Drive.Ship;
    const auto& View = Pilot->Combat.View;
    const auto& Run = View.gate;
    if (++JourneyTick > 1800 || !bReturning || !Pilot->Guest || !Pilot->Solo || Pilot->bSaveError || Ship.rescue)
    {
        UE_LOG(LogFlightTrial, Error, TEXT("Arena failed stage=%d map=%u phase=%u wave=%u result=%u"),
            ArenaStep, Ship.map, uint32(Run.phase), Run.wave, View.result);
        UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, true);
        return;
    }
    if (Waiting)
    {
        if (CrewKey.IsValid())
        {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(CrewKey, IE_Released, 0.f));
            CrewKey = FKey();
        }
        --Waiting;
        return;
    }
    if (Pilot->Action || Ship.jumpCooldown) return;
    if (ArenaStep == 5 && Ship.map == Gates::Vashar && ArenaCruiseTick < 24)
    {
        const auto Key = [&](FKey Name, bool bDown)
        {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(Name, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
        };
        if (Ship.cruising || Pilot->Menu.Pad.bCruise ||
            (ArenaCruiseTick == 10 && Ship.velocity().squared() < 1.) ||
            (ArenaCruiseTick == 16 && !Pilot->Menu.Pad.bActive))
        {
            UE_LOG(LogFlightTrial, Error, TEXT("Arena cruise check failed at tick %d"), ArenaCruiseTick);
            JourneyTick = 1801;
            return;
        }
        switch (ArenaCruiseTick++)
        {
        case 0: Key(EKeys::W,true); Key(EKeys::V,true); break;
        case 10: Key(EKeys::V,false); break;
        case 12: Key(EKeys::Gamepad_LeftThumbstick,true); break;
        case 16: Key(EKeys::Gamepad_LeftThumbstick,false); break;
        case 20: Key(EKeys::W,false); break;
        }
        return;
    }
    const auto Press = [&](FKey Name)
    {
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(Name, IE_Pressed, 1.f));
        CrewKey = Name;
        ++ArenaStep;
        Waiting = 4;
    };
    switch (ArenaStep)
    {
    case 0:
        // Let normal settlement persist the drop before assembly.
        Pilot->Solo->pilot(0).gates.gates[0].parts = Gates::Catalog[0].cost;
        Press(EKeys::B);
        return;
    case 1:
        if (Pilot->bStation && Pilot->Panel == EServicePanel::Services) Press(EKeys::Nine);
        return;
    case 2:
        if (Pilot->Panel == EServicePanel::Galaxy && Run.progress.gates[0].parts == Gates::Catalog[0].cost)
            Press(EKeys::Two);
        return;
    case 3:
        if (Run.openMap() == Gates::Vashar && !Run.progress.gates[0].parts && View.revision == 21)
            Press(EKeys::Three);
        return;
    case 4:
        if (!Pilot->bStation && Pilot->HasWaypoint())
        {
            DorbitFlight::SectorRoutes::place(Ship, Gates::Catalog[0].portal);
            Press(EKeys::J);
        }
        return;
    case 5:
    {
        if (Ship.map != Gates::Vashar || VisibleSector != Ship.map || Run.phase != Gates::Phase::Fighting ||
            Run.wave != 1 || Run.pilots != 1 || Run.lives != Gates::Lives ||
            !DorbitFlight::validRoster(View, Ship.map)) return;
        int32 Active = 0;
        for (uint32 I = 0; I < DorbitFlight::rosterSize(Ship.map); ++I)
        {
            const bool bAlive = !View.contacts[I].respawn;
            if (Contacts[I]->IsVisible() != bAlive) return;
            if (bAlive)
            {
                if (!Contacts[I]->GetStaticMesh() ||
                    Contacts[I]->GetStaticMesh()->GetFName() != FName(TEXT("Shardling"))) return;
                ++Active;
            }
        }
        if (Active != 3) return;
        UE_LOG(LogFlightTrial, Display, TEXT("DORBIT_ARENA_OK map=%u wave=%u active=%d cruise_blocked=keyboard,pad"), Ship.map, Run.wave, Active);
        FScreenshotRequest::RequestScreenshot(
            FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Arena.png")), false, false);
        ++ArenaStep;
        Waiting = 5;
        if (MotionRun > 0) MotionTick = 60;
        return;
    }
    case 6: Press(EKeys::M); return;
    case 7: case 9:
    {
        const bool bNetwork = ArenaStep == 9;
        if (!Pilot->Chart.bOpen || Pilot->Chart.bNetwork != bNetwork ||
            (bNetwork && Pilot->Chart.Pins.Num() != 6)) return;
        const TCHAR* File = bNetwork ? TEXT("ArenaNetwork.png") : TEXT("ArenaLocal.png");
        FScreenshotRequest::RequestScreenshot(
            FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / File), false, false);
        ++ArenaStep;
        return;
    }
    case 8: Press(EKeys::Tab); return;
    case 10: Press(EKeys::Escape); return;
    }
}

// The standalone test puts the returning automation guest beside each
// departure. Production input, jump validation, roster changes and sector
// switching still run. The portable and wire suites cover the approach.
void AFlightSector::CheckRoutes()
{
    using namespace DorbitFlight::SectorRoutes;
    // Select M3, then M5, then home. Intermediate jumps must retain the
    // final destination and point at the next gate without another Alt+M.
    struct FLeg { uint32 From, To, Goal; };
    static constexpr FLeg Route[] = {
        {0, 1, 2}, {1, 2, 2}, {2, 3, LastLight}, {3, LastLight, LastLight},
        {LastLight, 3, 0}, {3, 1, 0}, {1, 0, 0}
    };
    auto* PC = GetWorld()->GetFirstPlayerController();
    auto* Pilot = PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    if (!Pilot) return;
    // Sample one second after each outbound arrival and the first arena
    // wave. The pilot, contacts and visual effects keep ticking normally.
    // Only the next scripted input waits for the clip to finish.
    if (MotionRun > 0 && MotionTick > 0)
    {
        if (MotionTick % 2 == 0)
        {
            const int32 Clip = ArenaStep == 6 ? 4 : SmokeStep - 1;
            const int32 Frame = Clip * 30 + (60 - MotionTick) / 2;
            const FString Path = FString::Printf(TEXT("Route-%lld/Frame-%03d.png"), MotionRun, Frame);
            FScreenshotRequest::RequestScreenshot(
                FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / Path), false, false);
        }
        --MotionTick;
        return;
    }
    if (SmokeStep == int32(UE_ARRAY_COUNT(Route)))
    {
        if (ArenaStep < 11 || (ArenaStep == 11 && Waiting))
        {
            CheckArena(Pilot, PC);
            return;
        }
        ArenaStep = 12;
        // After the real guest journey, preview the widest fitting panels.
        // Freeze the pawn and change only its local HUD snapshot. The saved
        // account and simulation still hold the Pinhole flown through the gates.
        constexpr uint32 Longspan = DorbitFlight::shipModel("goliath");
        static_assert(DorbitFlight::ShipCatalog[Longspan].lasers == DorbitFlight::MaxLasers);
        static_assert(DorbitFlight::ShipCatalog[Longspan].generators == DorbitFlight::MaxGenerators);
        Pilot->SetActorTickEnabled(false);
        Pilot->Combat.View.yard.active = Longspan;
        Pilot->Combat.View.yard.owned |= 1u << Longspan;
        Pilot->bStation = true;
        Pilot->LaserSlot = DorbitFlight::MaxLasers - 1;
        Pilot->SlotIndex = DorbitFlight::MaxGenerators - 1;
        Pilot->Panel = Waiting < 5 ? EServicePanel::Lasers : EServicePanel::Generators;
        if (Waiting == 3 || Waiting == 8)
        {
            const TCHAR* File = Waiting == 3 ? TEXT("LongspanLasers.png") : TEXT("LongspanGenerators.png");
            FScreenshotRequest::RequestScreenshot(
                FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / File), false, false);
        }
        if (++Waiting >= 11) UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, true);
        return;
    }
    const auto [From, To, Goal] = Route[SmokeStep];
    auto& Ship = Pilot->Drive.Ship;
    const auto& View = Pilot->Combat.View;
    const auto& Parked = View.yard.parked[DorbitFlight::Waymark];
    const bool bFleetIntact = View.revision == 20 && Ship.model == 0 && View.yard.active == Ship.model &&
        Ship.speed == 3200 && View.lasers == 1 && View.bay.slots[0] == 1 && Parked.cargo[6] == 1 &&
        Parked.boosts.groups[DorbitFlight::LaserBoost].remaining == 10 &&
        Parked.boosts.groups[DorbitFlight::EngineBoost].remaining >= 590;
    if (++JourneyTick > 1800 || Pilot->bSaveError || !bAssetsReady || Ship.rescue || !bFleetIntact)
    {
        UE_LOG(LogFlightTrial, Error, TEXT("Gate check failed leg=%d map=%u expected=%u visible=%u goal=%u marker=%d result=%u"),
            SmokeStep, Ship.map, To, VisibleSector, Goal, Pilot->Waypoint, View.result);
        UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, true);
        return;
    }
    const auto Key = [&](FKey Name, bool bDown)
    {
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(Name, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
    };
    if (Waiting)
    {
        if (Waiting == 4)
        {
            Key(EKeys::M, false);
            Key(EKeys::LeftAlt, false);
            Key(EKeys::J, false);
        }
        --Waiting;
        return;
    }
    const bool bGoalSelected = Pilot->DestinationIndex != INDEX_NONE && Sectors[Pilot->DestinationIndex].id == Goal;
    if (Ship.map == From)
    {
        if (Ship.jumpCooldown || Pilot->Action) return;
        if (!bGoalSelected)
        {
            Key(EKeys::LeftAlt, true);
            Key(EKeys::M, true);
            Waiting = 4;
            return;
        }
        const auto* Gate = DorbitFlight::SectorRoutes::link(From, To);
        if (!Gate || !Pilot->HasWaypoint()) return;
        const FVector Point = Pilot->WaypointPosition();
        if ((Gate->position - DorbitFlight::Vector{Point.X, Point.Y, Point.Z}).squared() > 1.) return;
        place(Ship, Gate->position);
        Key(EKeys::J, true);
        Waiting = 4;
        return;
    }
    if (Ship.map != To || VisibleSector != To || !Ship.jumpCooldown ||
        Ship.life != View.life || View.result != uint32(DorbitFlight::StationResult::Ok) ||
        nearby(To, Ship.position()) != DorbitFlight::SectorRoutes::link(To, From) ||
        !protectedArea(To, Ship.position())) return;
    if (To == Goal ? (Pilot->HasWaypoint() || Pilot->DestinationIndex != INDEX_NONE) :
        (!bGoalSelected || !Pilot->HasWaypoint())) return;
    const auto* Roster = DorbitFlight::sectorContacts(To);
    for (uint32 Index = 0; Index < DorbitFlight::ContactCount; ++Index)
    {
        const auto& Home = (*Roster)[Index];
        const auto Mesh = Contacts[Index]->GetStaticMesh();
        if (View.contacts[Index].species != Home.species || !Mesh ||
            Mesh->GetFName() != FName(UTF8_TO_TCHAR(Home.stats().model))) return;
    }
    if (To != 0)
    {
        const auto& Facing = View.contacts[0].facing;
        const FVector Expected = FVector(Facing.x, Facing.y, Facing.z).GetSafeNormal();
        if (!Contacts[0]->GetForwardVector().Equals(Expected, 0.001)) return;
    }

    if (SmokeStep < 4)
    {
        const FString Name = FString::Printf(TEXT("Sector%d.png"), SmokeStep + 2);
        FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / Name), false, false);
        if (MotionRun > 0) MotionTick = 60;
    }
    if (++SmokeStep == int32(UE_ARRAY_COUNT(Route)))
    {
        UE_LOG(LogFlightTrial, Display, TEXT("DORBIT_ROUTES_OK jumps=%d map=%u"), SmokeStep, Ship.map);
        Waiting = JourneyTick = 0;
    }
}
