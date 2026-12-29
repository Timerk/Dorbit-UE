#pragma once

#if !UE_BUILD_SHIPPING
#include "CoreMinimal.h"
#include "AudioDeviceHandle.h"
#include "PilotAccess.h"

class AFlightPilot;
class FIssuedMeter;

class FIssuedFlightCheck
{
public:
    ~FIssuedFlightCheck();
    bool Start(const FString& Mode, const FString& Server);
    void Tick(AFlightPilot& Pilot, float Seconds);

private:
    void CheckAudio(AFlightPilot& Pilot);
    void Finish(const TCHAR* Error = nullptr);

    bool bRejected = false, bFinished = false;
    double Deadline = 0., LaunchTime = 0.;
    DorbitFlight::PilotAccess::Digest FirstNonce{};
    uint32 FirstOwner = 0;
    int32 Closures = 0;
    FAudioDeviceHandle Device;
    TSharedPtr<FIssuedMeter, ESPMode::ThreadSafe> Meter;
    int32 Cue = INDEX_NONE;
    enum class EVoiceCheck { Begin, Hold, Replay };
    EVoiceCheck VoiceCheck = EVoiceCheck::Begin;
    double PreviousSignal = 0.;
};
#endif
