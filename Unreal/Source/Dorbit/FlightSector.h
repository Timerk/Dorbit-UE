#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "GameFramework/GameModeBase.h"
#include "FlightJetBatch.h"
#include "FlightBreakup.h"
#include "FlightSector.generated.h"

class UMaterialInstanceDynamic;
class UPointLightComponent;
class UDirectionalLightComponent;
class USkyLightComponent;
class UStaticMeshComponent;
class AFlightPilot;
enum class EFlightImpact;
class USphereComponent;
class UInstancedStaticMeshComponent;
namespace DorbitFlight { struct EncounterView; struct ContactView; }
namespace DorbitFlight::Expedition { struct View; }

UCLASS()
class DORBIT_API AFlightMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    AFlightMode();
    virtual void StartPlay() override;
};

UCLASS()
class DORBIT_API AFlightSector : public AActor
{
    GENERATED_BODY()

public:
    AFlightSector();
#if WITH_EDITOR
    static uint64 MenuPreviewRun();
#endif
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    FVector TargetPosition(uint32 Id) const;
    bool ShowingKillFlash(uint32 Id) const
    {
        return bDetonating && ImpactTarget == Id && PulseAge < KillFlashSeconds;
    }
    void MoveTarget(const DorbitFlight::ContactView& Target, const FVector& Position, const FVector& Facing);
    void ResetTargets();
    void FireLaser(uint32 Id, const FVector& Start, const FVector& End, EFlightImpact Impact, bool bLocalShot, uint32 Ammo);
    void TrackLaser(const FVector& Start, const FVector& HullRight);
    void SetDrive(const UStaticMeshComponent& Hull, uint32 HullIndex, float Power, bool bBoost);
    struct FNozzle
    {
        FVector Origin;
        double Radius;
    };
    TConstArrayView<FNozzle> GetExhausts(uint32 HullIndex) const
    {
        if (!Exhausts.IsValidIndex(HullIndex)) return {};
        return Exhausts[HullIndex];
    }
    UInstancedStaticMeshComponent* NewRemoteJets(AActor& PilotActor) const;
    static FVector MapPoint(const FVector& GodotMetres);
    void ShowSector(uint32 MapId);
    void ShowRift(uint32 MapId);
    void ShowAssault(const DorbitFlight::EncounterView& View, bool bRefresh);
    void ShowMemory(const FVector& Centre, bool bVisible);
    void UpdateConstruction(const DorbitFlight::Expedition::View& Log, bool bLit);
    void Visit(AFlightPilot* Pilot, int32 Stop);

private:
#if WITH_EDITOR
    friend class FMenuSessionCheck;
    friend class AFlightMode;
    uint64 PreviewRun = 0;
    TArray<FString> PreviewPages;
    void TickMenuPreview();
#endif
    UStaticMeshComponent* Model(const TCHAR* Name, const FVector& Position, double Scale);
    UStaticMeshComponent* Glow(const TCHAR* Shape, const FLinearColor& Color, const TCHAR* MaterialName = TEXT("M_Pulse"));
    UPointLightComponent* Lamp(const FVector& Position, const FLinearColor& Color, float Radius, float Power);
    void Beacon(const FVector& Position, const FLinearColor& Color, float Diameter);
    void BuildStation();
    void BuildField();
    void CacheScenery(uint32 MapId);
    void BuildDestination(uint32 MapId);
    void PlaceKit(TMap<FString, TArray<FTransform>>& Batches, TArray<UInstancedStaticMeshComponent*>* Parts = nullptr);
    void GateEffects(const FTransform& Gate);
    void SetBackdrop(uint32 MapId);
    void SetBounce(FLinearColor DustTint, uint32 MapId);
    void LightSector(uint32 MapId);
    void LightWorks(uint32 MapId);
    void UpdateField();
    void CheckField();
    void BuildDust();
    void Drift(const FVector& Eye, const FRotator& View, float Seconds);
    void BuildSky();
    void BuildCombatFX();
    void UpdateCombatFX(float Age);
    void ScatterShield(float Age);
    void ClearCombatFX();
    void ClearPulse();
    void StartBreakup(uint32 Id);
    void UpdateBreakup(float DeltaSeconds);
    void RunSmokeTest();
#if WITH_EDITOR
    void CheckCatalog();
    void CheckHUDGallery();
    void CheckMenuGallery(uint64 Run);
    bool CheckConsoleViewport(AFlightPilot& Pilot,APlayerController& PC,uint64 Run,int Tick);
    double ConsoleFrameStart = 0.;
    bool bHUDGallery = false;
    void CheckSectorMotion();
    bool bSectorMotion = false;
    FVector SectorMotionEye = FVector::ZeroVector;
    bool bCatalog = false;
    TWeakObjectPtr<class ACameraActor> CatalogCamera;
    void StageGalleryHull(AFlightPilot& Pilot, uint32 Index);
    void CheckFleetMotion();
    enum class EProbe { None, Haven, Banking, Contact };
    EProbe Probe = EProbe::None;
    void CheckGalleryProbe();
    void CheckHavenMotion(AFlightPilot* Pilot, APlayerController* PC, class AFlightHUD* HUD);
    void CheckBanking(AFlightPilot* Pilot, APlayerController* PC, AFlightHUD* HUD);
    void CheckContactMotion(AFlightPilot* Pilot, APlayerController* PC, AFlightHUD* HUD);
    void FailProbe(const TCHAR* Reason);
    void CheckSalvoMotion();
    void CheckBlastMotion();
    bool bBlastMotion = false;
    bool CheckRollCallShot(AFlightPilot& Pilot, APlayerController& PC, int32 Shot);
    bool bFleetMotion = false;
    bool bSalvoMotion = false;
#endif
    void CheckLaunchMenu();
    void CheckUpgrade();
    void CheckRoutes();
    void CheckArena(class AFlightPilot* Pilot, APlayerController* PC);
    void CheckCrew();
#if !UE_BUILD_SHIPPING
    void CheckPreferences();
    void CheckServices();
    void CheckOutpost(AFlightPilot& Pilot, APlayerController* PC, TFunctionRef<void(FKey)> Press,
        TFunctionRef<void(const TCHAR*)> Capture);
    void CheckDefense(AFlightPilot& Pilot, APlayerController* PC, TFunctionRef<void(const TCHAR*)> Capture);
    uint32 DefenseCredits = 0;
    void CheckBossMotion(AFlightPilot& Pilot, APlayerController& PC);
    int64 BossRun = 0;
    uint32 BossStart = 0, BossShots = 0, BossResearch = 0, BossAmmo = 0;
    double BossDamage = 0.;
    int32 SiegeTicks = 0;
    void CheckApproach(AFlightPilot& Pilot, APlayerController& PC);
    int32 ApproachStep = 0, ApproachTicks = 0;
    double ClosestGap = 1.e9, PeakSpeed = 0., Heading = 0.;
#endif
    bool bCrew = false, bCrewReturn = false;
    FKey CrewKey;
    bool bCheckRoutes = false;
    int32 ArenaStep = 0, ArenaCruiseTick = 0;
    bool bJourney = false, bReturning = false, bEvading = false;
    int32 JourneyTick = 0, Waiting = 0, RouteTest = 0;
    uint32 BeforeCargoSale = 0;

    // Components are owned by this actor for the life of the map.
    uint32 VisibleSector = 0, VisibleRift = 0;
    TMap<uint32, TArray<UActorComponent*>> Rifts;
    void RefreshContactModels();
    void BeginContactFrame(const DorbitFlight::EncounterView& View);
    void DrawCombatSignals(const DorbitFlight::EncounterView& View, uint32 LocalId, bool bNetwork);
    void UpdateContactDrive(const DorbitFlight::ContactView& Target, const FVector& Position, const FVector& Facing);
    TMap<uint32, TArray<UActorComponent*>> Scenery;
    // Replace just the non-colliding fixtures on a sector or stage change.
    uint32 ConstructionKey = MAX_uint32;
    TArray<UActorComponent*> Fixtures;
    TArray<UInstancedStaticMeshComponent*> ApproachLamps;
    TArray<FVector> DishRim;
    UStaticMeshComponent* Sweep = nullptr;
    FVector PlanetOffset, MoonOffset;
    double PlanetScale = 1.;
    UPROPERTY()
    TObjectPtr<UDirectionalLightComponent> Sun;
    UPROPERTY()
    TObjectPtr<UDirectionalLightComponent> Bounce;
    UPROPERTY()
    TObjectPtr<USkyLightComponent> Fill;
    struct FFreightRun
    {
        UStaticMeshComponent* Sled;
        FVector Start;
        double EndX;
        double Duration;
        double Offset;
        double Phase;
    };
    TArray<FFreightRun> Runs;
    TArray<TPair<UStaticMeshComponent*, double>> Rings;
    TArray<USphereComponent*> Rocks;
    TArray<UStaticMeshComponent*> Spinning;
    UPROPERTY()
    TArray<TObjectPtr<UMaterialInstanceDynamic>> Passage;
    FVector GateCenter = FVector::ZeroVector;
    FVector LastStop = FVector::ZeroVector;
    int32 TourStop = 0;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> Grit;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> Dust;
    TArray<FTransform> Seeds;
    TArray<FTransform> NearField;
    FVector PreviousEye = FVector::ZeroVector;
    bool bHasEye = false;
    FVector DriftSpeed = FVector::ZeroVector;

    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> Contacts;
    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> MemoryFragments;
    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> Emitters;
    // The actor owns the registered batches. A mount rebuilds only when its
    // model changes, even when the parent rotates or flies every frame.
    struct FMount
    {
        int32 ModelId = INDEX_NONE;
        TArray<UInstancedStaticMeshComponent*> Parts;
        bool Change(int32 Next);
        void Pose(const FTransform& Transform);
    };
    FMount Pylons[3], Mission;
    TArray<FMount> ContactFittings;
#if WITH_EDITOR || !UE_BUILD_SHIPPING
    bool FittingsMatch(int32 Bosses, int32 Drones) const;
#endif
    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> Barrier;
    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> Objective;
    UPROPERTY()
    TObjectPtr<UPointLightComponent> CommandLight;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> Transit;
    uint32 WaveKey = 0, CommandStage = 0;
    float WaveStart = 0.f;
    void UpdateSites(const DorbitFlight::EncounterView& View, const FVector& Position);
    void DressFleet();
    void ClearSites();
    void TransitStreaks(const FVector& Eye, const FRotator& View, uint32 Cooldown);
    uint32 ImpactTarget = 1;
    double ImpactScale = 1., ShieldReach = 465., HullReach = 260.;
    FVector ShieldAxes = FVector(465.);
    FVector ShieldHit = FVector::ForwardVector;
    FVector LocalImpact = FVector::ForwardVector;
    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> Sky;
    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> Colony;
    UPROPERTY()
    TObjectPtr<UMaterialInstanceDynamic> SkySurface;
    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> Shield;
    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> Beams;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> ShieldCells;
    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> Strike;
    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> Wrecks;
    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> Flares;
    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> Muzzles;
    UPROPERTY()
    TObjectPtr<UPointLightComponent> BlastLight;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> Clouds;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> Embers;
    FlightBreakup::FPool Blasts;
    FlightBreakup::FBatch SmokeBatch, SparkBatch, PlateBatch[3];
    TArray<FlightBreakup::FLeak> Leaks;
    float PilotVent = 0.f;
    int32 BlastIndex = 0, LeakIndex = 0;
    bool bBarrierHit = false;
    UPROPERTY()
    TObjectPtr<UPointLightComponent> Flash;
    UPROPERTY()
    TObjectPtr<UPointLightComponent> MuzzleLight;
    UPROPERTY()
    TObjectPtr<UPointLightComponent> ExhaustLight;
    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> Jets;
    TArray<TArray<FNozzle>> Exhausts;
    TArray<uint32> ContactModels;
    struct FContactMotion
    {
        uint32 Life = 0;
        double Speed = 0., Throttle = .12, Bank = 0., Slip = 0.;
        bool bActive = false, bReturning = false;
        double Health = 1.;
        float NextVent = 0.f;
        uint32 Incoming = 0;
        TArray<FVector> Bolts;
    };
    TArray<FContactMotion> Motion;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> ContactJets;
    FFlightJetBatch ContactDrives;
    uint32 LastContactId = 0;
    double CommandDurability = 1.;
    bool bReduceMotion = false, bGallery = false;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> Tracers;
    UPROPERTY()
    TArray<TObjectPtr<UInstancedStaticMeshComponent>> Shrapnel;

    struct FEjecta
    {
        FVector Origin;
        FVector Velocity;
        float Delay;
        float Lifetime;
        float Size;
        float TrailSeconds;
    };
    TArray<FEjecta> Fragments;
    TArray<FTransform> ParticleTransforms;
    FVector BurstCenter = FVector::ZeroVector;
    FVector ImpactNormal = FVector::ForwardVector;
    int32 ShotIndex = 0;

    float TimeInFlight = 0.f;
    float PulseAge = 3.f;
    bool bShowBeams = false;
    bool bShieldStrike = false;
    bool bShieldBreak = false;
    static constexpr float KillFlashSeconds = .59f;
    bool bDetonating = false;
    float FlashPower = 0.f;
    float Throttle = 0.f;
    int32 SmokeStep = 0;
    int64 MotionRun = 0;
    int32 MotionTick = 0;
    int32 MenuStep = 0;
    bool bTest = false;
    bool bMenuCheck = false;
    double PausedX = 0.;
    bool bAssetsReady = true;
};
