#pragma once

#include "CoreMinimal.h"

class UAudioComponent;
struct FDecodedRadioLine;
namespace DorbitFlight { struct EncounterView; }

// One local receiver. A snapshot can choose story progress, never a path.
struct FFlightRadio
{
    bool Play(const UObject* Context, const FString& Id);
    bool IsBusy() const;
#if !UE_BUILD_SHIPPING
    static bool CheckVoiceBank(double& LongestLineMs);
#endif
    void Clear();
    void Load(bool bSave, bool bMute);
    void Adjust(int32 Delta);
    void Observe(const DorbitFlight::EncounterView& Old, const DorbitFlight::EncounterView& View,
        bool bInitial, bool bSkipped);
    void Replay(const DorbitFlight::EncounterView& View, int32 Page, bool bJob);
    void Record(const DorbitFlight::EncounterView& View, uint32 Map, int32 Slot);
    void Tick(const UObject* Context, bool bHeld, bool bMute);
    int32 Level = 90;

private:
#if WITH_DEV_AUTOMATION_TESTS
    friend class FFlightRadioTest;
#endif
    TSharedPtr<FDecodedRadioLine, ESPMode::ThreadSafe> Decoding;
    TWeakObjectPtr<UAudioComponent> Voice;
    TArray<FString> Pending, Manual;
    FString Current, ReplayId;
    bool bPersist = false, bMuted = false, bManual = false;
    void Stop();
    void Interrupt();
    void Listen(TArray<FString> Lines);
    void Enqueue(const FString& Id);
};
