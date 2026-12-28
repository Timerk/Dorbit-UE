#pragma once

#include "CoreMinimal.h"
#include "FlightPrediction.h"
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
    explicit FFlightLink(const FString& Endpoint);
    ~FFlightLink();
    static bool IsWingman();
    static bool IsFormationFrame(const struct FImage& Frame, FIntPoint Player, FIntPoint Wingman);
    static FString ProfileRoot(bool bAutomation);
    static DorbitFlight::Input Follow(const DorbitFlight::Snapshot& State, bool bPairOnly = false);
    void Update(AFlightPilot& Pilot, UStaticMeshComponent& Hull, FWaymarkDrive& Drive,
        DorbitFlight::Input Command, DorbitFlight::Field Field, float Seconds);
    FString Status() const;
    const DorbitFlight::EncounterView& Encounter() const { return World.encounter; }
    const DorbitFlight::Snapshot& Snapshot() const { return World; }
    bool Ready() const { return World.owner != 0; }

private:
#if WITH_EDITOR
    friend class FIssuedFlightCheck;
    bool bClosedAfterProof = false;
#endif
    void CaptureFormation(AFlightPilot& Pilot, const UStaticMeshComponent& Hull, const UStaticMeshComponent& Remote);
    void Connect();
    bool Authenticate();
    bool Exchange(double Now, DorbitFlight::Field Field);
    bool AcceptSnapshot(DorbitFlight::Field Field);
    void Disconnect(bool bPlanned = false);
    struct FShipView
    {
        TWeakObjectPtr<UStaticMeshComponent> Mesh;
        uint32 Id = 0;
        FVector Start = FVector::ZeroVector;
        uint32 Life = 0;
    };
    FShipView Views[DorbitFlight::Capacity];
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
    DorbitFlight::Snapshot Incoming{}, World{};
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
    FIntPoint PlayerPixel{}, WingmanPixel{};
    TArray<double> FrameMs;
    int32 ExpectedPilots = 2;
    bool bCaptured = false;
    bool bTestRoute = false;
    bool bConnected = false;
    bool bPairTest = false;
    int32 Pilots = 0;
};
