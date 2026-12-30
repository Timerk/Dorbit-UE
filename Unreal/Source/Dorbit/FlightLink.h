#pragma once

#include "CoreMinimal.h"
#include "FlightNetwork.h"
#include "FlightJetBatch.h"
#include "PilotAccess.h"
#include "Encounter.h"
#include "SocketSubsystem.h"
#include "Sockets.h"

class AFlightPilot;
class UStaticMeshComponent;
struct FWaymarkDrive;

// Private flight sessions only. The owner predicts between authoritative corrections.
class FFlightLink
{
public:
    explicit FFlightLink(const FString& Endpoint, bool bRequireIssued = false);
    ~FFlightLink();
    static bool IsWingman();
    static bool IsFormationFrame(const struct FImage& Frame, FIntPoint Player, FIntPoint Wingman);
    static FString ProfileRoot(bool bAutomation);
    static DorbitFlight::Input Follow(const DorbitFlight::Snapshot& State, bool bPairOnly = false);
    void Update(AFlightPilot& Pilot, UStaticMeshComponent& Hull, FWaymarkDrive& Drive,
        DorbitFlight::Input Command, DorbitFlight::Field Field, float Seconds);
    FString Status() const;
    FString Diagnostics() const;
    const DorbitFlight::EncounterView& Encounter() const { return World.encounter; }
    const DorbitFlight::Snapshot& Snapshot() const { return World; }
    bool Ready() const { return World.owner != 0; }
    bool Failed() const { return RetryAt != 0. || (bIssued && !bCredentialReady); }
    void Leave() { Disconnect(true); }

private:
#if !UE_BUILD_SHIPPING
    friend class FIssuedFlightCheck;
    bool bClosedAfterProof = false;
#endif
#if WITH_EDITOR
    friend class FMenuSessionCheck;
#endif
    void CaptureFormation(AFlightPilot& Pilot, const UStaticMeshComponent& Hull, const UStaticMeshComponent& Remote);
    void Connect();
    bool Authenticate();
    bool Exchange(double Now, DorbitFlight::Field Field);
    bool AcceptSnapshot(const DorbitFlight::Snapshot& Incoming, double Now, DorbitFlight::Field Field);
    void ReportNetwork();
    void Disconnect(bool bPlanned = false);
    void ClearViews();
    struct FShipView
    {
        TWeakObjectPtr<UStaticMeshComponent> Mesh;
        uint32 Id = 0;
        FVector Start = FVector::ZeroVector;
        uint32 Life = 0;
        uint32 Model = MAX_uint32;
        uint32 Map = MAX_uint32;
        float Throttle = 0.f;
    };
    FShipView Views[DorbitFlight::Capacity];
    TWeakObjectPtr<UInstancedStaticMeshComponent> RemoteJets;
    FFlightJetBatch RemoteDrives;
#if WITH_EDITOR
    // The trade check uses a second issued connection without changing the
    // process-wide credential or driving the player's camera and ship.
    FFlightLink(const FString& Endpoint, const FString& PilotFile);
    bool bDeferTradeSnapshots = false;
#endif
    FString Endpoint;
    FGuid Profile;
    DorbitFlight::PilotAccess::Credential Credential{};
    DorbitFlight::PilotAccess::Challenge Challenge{};
    DorbitFlight::PilotAccess::Response Response{};
    bool bIssued = false, bCredentialReady = false, bProofSent = false;
    int32 ProofBytes = 0;
    int32 WarmupFrames = 3;
    FUniqueSocket Socket;
    TArray<uint8> Outgoing;
    DorbitFlight::Prediction Owner;
    DorbitFlight::Snapshot Receiving{}, World{};
    bool bNetStats = false, bReportedNetwork = false;
    DorbitFlight::FlightNetwork::Options Simulation;
    DorbitFlight::FlightNetwork::Monitor Network;
    DorbitFlight::FlightNetwork::Inbox<DorbitFlight::Snapshot> Delayed;
    int32 Received = 0;
    uint32 SentThrough = 0;
    double LastPacket = 0;
    double ConnectedAt = 0;
    double RetryAt = 0;
    uint32 PreviousPilot = 0;
    double PairStarted = 0, BoughtAt = 0, FightPassed = 0;
    double PairPassed = 0, LastFrame = 0;
    FString Capture;
    int32 FormationFrames = 0;
    double CaptureStarted = 0.;
    FIntPoint PlayerPixel{}, WingmanPixel{};
    TArray<double> FrameMs;
    int32 ExpectedPilots = 2;
    bool bCaptured = false;
    bool bTestRoute = false;
    bool bConnected = false;
    bool bPairTest = false;
    bool bSawPartnerPulse = false, bSawPartnerRocket = false;
    int32 Pilots = 0;
};
