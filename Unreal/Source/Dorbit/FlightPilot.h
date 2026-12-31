#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "GameFramework/Pawn.h"
#include "OfflineWingman.h"
#include "FlightAutopilot.h"
#include "FlightMenu.h"
#include "FlightRadio.h"
#include "FlightDeck.h"
#include "OrbitalFeedback.h"
#include "StationConsole.h"
#include "FlightChart.h"
#include "FlightLaunch.h"
#include "FirstFlight.h"
#include "BayDeparture.h"
#include "FoundryForecast.h"
#include "RollCallGuide.h"
#include "TradeDraft.h"
#include "EngineeringBoard.h"
#include "FlightPilot.generated.h"

namespace DorbitFlight { struct PilotAccount; class GuestStore; }
class AFlightSector;
class FFlightLink;
class UFont;
class UTexture2D;
class UTextureRenderTarget2D;
class USceneCaptureComponent2D;
class UStaticMesh;
class UStaticMeshComponent;

struct FWaymarkDrive
{
    DorbitFlight::Ship Ship;
    FVector Velocity() const { return {Ship.vx, Ship.vy, Ship.vz}; }
    FVector Position() const { return {Ship.x, Ship.y, Ship.z}; }
    FVector VisualOffset = FVector::ZeroVector;
    double Remainder = 0.;
    int32 EvadeRequest = 0;

    FVector StepDelta = FVector::ZeroVector;
    DorbitFlight::FlightAutopilot Navigator;
    float GuidedPower = 0.f;
    DorbitFlight::Vector Stick{};
    void CancelRoute()
    {
        Navigator.cancel();
        GuidedPower = 0.f;
    }
    int32 Destination = INDEX_NONE;
    uint32 MarkedGate = 0; // Portal to mark on arrival at M1.
    DorbitFlight::Vector Target{};

    // Both guest and network prediction generate a fresh command per physics
    // step. Reconciliation replays the concrete samples, never the planner.
    void Guide(DorbitFlight::Input& Command, const DorbitFlight::Ship& Source, DorbitFlight::Field Field)
    {
        if (!Navigator.enabled())
        {
            if (Stick.squared() > 0.) DorbitFlight::Gamepad::steer(Command, Source, Stick);
            return;
        }
        const auto Step = Navigator.command(Source, Field, Destination, Target, Command.fire != 0);
        Command.forward = Step.forward;
        Command.right = Step.right;
        Command.up = Step.up;
        Command.yaw = Step.yaw;
        Command.pitch = Step.pitch;
        Command.boost = Command.evade = 0;
        Command.cruise = Step.cruise;
        GuidedPower = Step.forward || Step.right || Step.up ? 1.f : 0.f;
    }

    void BufferEvade(bool bPressed, bool bReady)
    {
        if (!bReady) EvadeRequest = 0;
        else if (bPressed) EvadeRequest = 8;
    }
    bool ConsumeEvade() { return EvadeRequest > 0 && --EvadeRequest > 0; }
    FVector Presentation() const
    {
        return VisualOffset - StepDelta * (1. - Remainder / DorbitFlight::TickSeconds);
    }
    int32 Steps(float Seconds);
    static TArray<DorbitFlight::Collider> LoadField();
};

enum class EFlightImpact { Shield, ShieldBreak, Hull, Destruction };

struct FSentinelCombat
{
    DorbitFlight::EncounterView View;
    uint32 Selected = 0, Focus = 1;
    double InterceptReceiptUntil = 0.;
    double DamageUntil = 0., CargoUntil = 0.;
    double RocketReportUntil = 0.;
    uint32 RocketHits = 0, RocketLosses = 0;
    int32 CargoGain = 0;
    bool bHullHit = false;
    bool bAuto = false, bAnchored = false;
    bool CanLock(uint32 Map, uint32 Id) const
    {
        if (View.rescue || !Id || Id > View.contactCount(Map)) return false;
        const auto& Unit = View.contacts[Id - 1];
        return Unit.id == Id && Unit.available() && Unit.life && Unit.hull > 0.f;
    }
    bool SelectAmmo(FFlightDeck::EShortcut Quick, uint32 Map, uint32& Pulse, uint32& Kite);
};

UCLASS()
class DORBIT_API AFlightPilot : public APawn
{
    GENERATED_BODY()

public:
    AFlightPilot();
    virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult) override;
    virtual FVector GetVelocity() const override { return Drive.Velocity(); }

    static UStaticMesh* LoadHull(uint32 Model);
    void ResetFlight();
    void TourPose(const FVector& Location, const FRotator& Facing);
    void SelectTarget(uint32 Id = 1);
    void ToggleFire();
    float SpeedMetres() const { return Drive.Velocity().Size() / 100.0; }
    int32 KillCount() const { return int32(Combat.View.kills); }
    bool IsInspecting() const { return bInspect; }
    bool IsHUDHidden() const { return bHideHUD; }
    bool HasTarget() const { return Combat.CanLock(Drive.Ship.map, Combat.Selected); }
    bool HasWaypoint() const { return Waypoint != INDEX_NONE; }
    const TWeakObjectPtr<AFlightSector>& GetFlightSector() const { return Sector; }

private:
    friend class AFlightHUD;
    friend struct FStationPage;
    friend class AFlightSector;
    friend struct FHangarBay;
    TSharedPtr<struct FHangarBay> Hangar;
#if !UE_BUILD_SHIPPING
    friend class FIssuedFlightCheck;
    friend class FCampaignCockpitCheck;
    TSharedPtr<class FCampaignCockpitCheck> CockpitCheck;
    TSharedPtr<class FIssuedFlightCheck> IssuedCheck;
#endif
#if WITH_EDITOR
    friend class FMenuSessionCheck;
    TSharedPtr<class FMenuSessionCheck> SessionCheck;
    bool bGalleryProbe = false;
    bool bGalleryBareHull = false;
#endif
    TSharedPtr<FFlightLink> Link;
    TSharedPtr<class FFlightEquipmentFX> EquipmentFX;

    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> HullMesh;
    uint32 VisibleHull = DorbitFlight::Waymark;
    TWeakObjectPtr<AFlightSector> Sector;
    TWeakObjectPtr<APlayerController> MouseOwner;
    FFlightMenu Menu;
    FFlightRadio Radio;
    FFlightDeck Deck;
    FFlightDeck::FSlots FlightSlots() const { return Deck.VisibleSlots(Combat.View, Pulse, Kite, bCampaign); }
    bool bBarClick = false;
    FFlightLaunch MainMenu;
    Station::State Console;
    int ConsoleHit = -1;
    int ConsolePage() const;
    Station::Controls ConsoleControls() const;
    int ConsoleInput(APlayerController& PC);
    void OpenConsolePanel(int Id);
    void PreviewGuest();
    FFirstFlight FirstFlight, ParkedFirstFlight;
    void PreflightOrder(uint32 Order);
    void PollPreflight(APlayerController& PC);
    void ToggleEscort();
    void CoachFlight(APlayerController& PC, float Seconds);
    FKey LessonKey(FKey Key) const { return Deck.Key(Key); }
    bool FlightControlsHeld(APlayerController& PC) const;
    TSharedPtr<FFlightLink> Joining;
    FWaymarkDrive ParkedDrive;
    FRotator ParkedFacing = FRotator::ZeroRotator;
    TUniquePtr<DorbitFlight::OfflineWingman> ParkedEscort;
    bool IsMenuCheck() const;
    bool IsCockpitCheck() const;
    void OpenGuest();
    bool CanResetGuest() const;
    FString GuestWarning;
    TSharedPtr<DorbitFlight::GuestStore> GuestSave;
    bool PollLaunch(APlayerController& PC, float Seconds);
    void LeaveServer(const FString& Message);
    void ResetSessionControls();
    FWaymarkDrive Drive;
    FSentinelCombat Combat;
    TUniquePtr<DorbitFlight::SectorWorld> Solo;
    TSharedPtr<DorbitFlight::PilotAccount> Guest;
    TUniquePtr<DorbitFlight::OfflineWingman> Escort;
    UPROPERTY(Transient)
    TObjectPtr<UStaticMeshComponent> EscortMesh;
    uint32 EscortShots = 0;
    bool bEscortPulse = false;
    float EscortNotice = 0.f;
    void UpdateEscort(float Seconds);
    uint32 Action = 0, Request = 0, Transaction = 0;
    bool bSaveError = false, bTrial = false;
    bool bStation = false;
    EServicePanel Panel = EServicePanel::Services;
    DorbitFlight::ServiceControls::Pointer ServicePointer;
    DorbitFlight::ServiceControls::Layout ServiceLayout() const;
    DorbitFlight::ServiceControls::Offer ServiceOffer() const;
    FKey ClickService(APlayerController& Player, bool& bShift);
    bool bForecast = false, bCollectors = false;
    uint32 CollectorIndex = 0, RobotCount = 1;
    uint32 ForecastOre = 0, ForecastHour = DorbitFlight::FoundryForecast::Hours;
    bool bUtilities = false;
    uint32 UtilityIndex = 0, StoredController = 0;
    uint32 ModuleIndex = 0, SkillIndex = 0, GeneratorIndex = 0, SlotIndex = 2;
    DorbitFlight::Cargo Manifest{};
    uint32 ResourceIndex = 0;
    uint32 CargoIndex = 0, CargoAmount = 1;
    uint32 BoostIndex = 0, BoostAmount = 1;
    uint32 LaserIndex = 0, LaserSlot = 1;
    DorbitFlight::Engineering::Board Workshop;
    DorbitFlight::Engineering::Offer DisplayedUpgrade;
    void UpdateShipViewer(APlayerController& PC);
    UPROPERTY(Transient)
    TObjectPtr<UStaticMeshComponent> ViewerHull;
    UPROPERTY(Transient)
    TObjectPtr<USceneCaptureComponent2D> ViewerCamera;
    UPROPERTY(Transient)
    TObjectPtr<UTextureRenderTarget2D> ViewerImage;
    UPROPERTY(Transient)
    TArray<TObjectPtr<class UPointLightComponent>> ViewerLights;
    UPROPERTY(Transient)
    TObjectPtr<UTexture2D> ViewerPaint;
    int32 ViewerPaintMips = 0;
    double ViewerWarmUntil = 0.;
    double ViewerRefreshPaint = 0.;
    int ViewerPage = -1;
    uint32 ViewerModel = 0;
    bool bTurningHull = false;
    FVector2D ViewerPointer = FVector2D::ZeroVector;
    FVector ViewerPose = FVector::ZeroVector;
    double ViewerYaw = 36., ViewerPitch = -19., ViewerZoom = 1.;
    DorbitFlight::Cargo WorkshopOrder{};
    uint32 Pulse = 0, Kite = 0, Rook = 4;
    uint32 Batches = 1, OrderedBatches = 1, EquipmentQuantity = 1;
    uint32 Weapon = 0, Press = 0, AimTarget = 0, AimLife = 0;
    double WeaponUntil = 0.;
    double MessageUntil = 0., PayoutUntil = 0.;
    double DeliveryUntil = 0.;
    uint32 DeliveredUnits = 0, DeliveryModel = DorbitFlight::Waymark;
    uint32 ShipIndex = 0, GateIndex = 0;
    DorbitFlight::Hunts::Board HuntBoard;
    FString HuntReceipt;
    FString SurveyReceipt;
    double SurveyUntil = 0.;
    int32 JournalPage = 0, ConfirmChapter = INDEX_NONE;
    DorbitFlight::RollCall::Board JobBoard;
    bool bRadioReady = false, bCampaign = false, bCrewCheck = false;
    void UpdateJournal(const DorbitFlight::EncounterView& View);
    void StationInput(APlayerController& PC);
    void QueueRocket(uint32 Round);
    DorbitFlight::TradeDraft Trade;
    double TradeNoticeUntil = 0.;
    DorbitFlight::Cargo TradePayload{};
    bool TradeInput(APlayerController& PC, bool bMainMenu);
    void SendTrade(DorbitFlight::TradeAction Command);
    FVector2D PendingLook = FVector2D::ZeroVector;
    FVector2D Cursor = FVector2D::ZeroVector;
    float VerticalFov = 65.f;
    FBayDeparture DepartureShot;
    bool bSuggestedWaypoint = false;
    int32 Waypoint = INDEX_NONE;
    int32 DestinationIndex = INDEX_NONE;
    uint32 DisplayedMap = 0;
    float ArrivalSeconds = 0.f;
    void ChooseGate();
    void SuggestWaypoint();
    FVector WaypointPosition(int32 Id) const;
    FVector WaypointPosition() const { return WaypointPosition(Waypoint); }
    FString WaypointName(int32 Id) const;
    TArray<int32, TInlineAllocator<16>> LocalStops() const;
    FFlightChart Chart;
    bool ShowRadar() const;
    int32 IntroductionStep() const;
    void RefreshChart();
    void ClearTracking();
    void SelectPin(const FChartPin& Pin);
    bool PollChart(APlayerController& PC);
    bool bSteering = false;
    bool bHideHUD = false;
    bool bInspect = false;
#if !UE_BUILD_SHIPPING
    bool bClearanceView = false;
#endif
    bool bTrackPulse = false;
    float OrbitYaw = 0.f;

    float Lens() const { return bInspect ? 37.f : VerticalFov; }
    void FindSector();
    void PollInput(APlayerController& PC, float Seconds);
    TArray<DorbitFlight::Collider> Shapes;
    void Fly(DorbitFlight::Input Command, float Seconds);
    void PresentCombat(const DorbitFlight::EncounterView& View);
    bool ClearSight(const FVector& Start, const FVector& End) const;
    bool ProjectContact(APlayerController& PC, uint32 Id, FVector2D& Screen, float& Radius,
        float* ApparentRadius = nullptr) const;
};

UCLASS()
class DORBIT_API AFlightHUD : public AHUD
{
    GENERATED_BODY()

public:
#if WITH_EDITOR
    bool HasPreviewForecast(uint32 Ore) const { return bForecastReady && Forecast.rows[Ore].made > 0; }
#endif
    virtual void BeginPlay() override;
    virtual void DrawHUD() override;
    bool CoversFlight(const AFlightPilot& Pilot) const;
#if WITH_EDITOR
    bool bProbeBarDrawn = false;
    friend class AFlightSector;
    int32 GalleryShot = INDEX_NONE, GalleryFrame = 0;
#endif

private:
    bool ShowsConsole(const AFlightPilot& Pilot) const;
    UPROPERTY(Transient)
    TObjectPtr<UTexture2D> InstrumentMask;
    UPROPERTY(Transient)
    TObjectPtr<UFont> LabelFont;
    UPROPERTY(Transient)
    TObjectPtr<UFont> KeyFont;
    UPROPERTY(Transient)
    TObjectPtr<UFont> SpeedFont;
    UPROPERTY(Transient)
    TObjectPtr<UFont> MenuFont;
    UPROPERTY(Transient)
    TObjectPtr<UFont> GaugeFont;
    UPROPERTY(Transient)
    TArray<TObjectPtr<UTexture2D>> HullIcons;
    UPROPERTY(Transient)
    TArray<TObjectPtr<UTexture2D>> AmmoIcons;
    void DrawGauge(const AFlightPilot& Pilot, const FBox2D& Area, float Scale, FLinearColor ShieldTint,
        FLinearColor IntegrityTint, const DorbitFlight::GeneratorStats& GeneratorStats);
    void DrawWingman(const AFlightPilot& Pilot, const struct FOrbitalHUD& Art, FVector2D At, double Width,
        const FString& Heading, FLinearColor Violet, FLinearColor ShieldTint, bool bNotice);
    UPROPERTY(Transient)
    TMap<FString,TObjectPtr<UTexture2D>> ConsoleArt;
    UPROPERTY(Transient)
    TObjectPtr<class UMaterialInstanceDynamic> ConsoleShip;
    UPROPERTY(Transient)
    TObjectPtr<class UMaterialInstanceDynamic> ConsoleReflection;
    TSharedPtr<struct FStationHullProbe,ESPMode::ThreadSafe> HullProbe;
    const TCHAR* StationReply(const AFlightPilot& P) const;
    TSharedPtr<struct FStationSubjects> Subjects;
#if WITH_EDITOR
    bool CheckSubjects() const;
#endif
    void Subject(struct FStationKit& Kit,int Index,double X,double Y,double Size);
    void DrawHunts(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawGalaxy(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawServices(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawCampaign(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawRollCall(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawDoors(AFlightPilot& Pilot);
    void DrawConsole(AFlightPilot& Pilot,float Scale);
    void DrawOverview(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawFoundry(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawRobots(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawShipping(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawForecast(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawCargo(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawBoosts(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawArmory(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawExtras(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawEngineering(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawResearch(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawFitting(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawShipyard(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawConsoleShip(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawConnection(AFlightPilot& Pilot,FStationKit& Kit);
    void DrawDeck(const AFlightPilot& Pilot, float Scale);
    void DrawFlightMenu(const AFlightPilot& Pilot);
    void DrawChart(AFlightPilot& Pilot, float Scale);
    void DrawLesson(const AFlightPilot& Pilot, float Scale, float W, float H);
    static const TCHAR* TradeMessage(DorbitFlight::TradeResult Result);
    void DrawTrade(AFlightPilot& Pilot, float Scale);

    // Cache measured line breaks for the current briefing, hints and radio.
    TMap<FString, TArray<FString>> CampaignLines;
    FFlightFeedback Feedback;
    double LastRescuePulse = 0.;
    DorbitFlight::Foundry ForecastSource;
    DorbitFlight::FoundryForecast Forecast;
    bool bForecastReady = false;
};
