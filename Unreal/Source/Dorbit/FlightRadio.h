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
    bool QueuedBriefing(int32 Page) const;
#endif
    void Clear();
    void Load(bool bSave, bool bMute);
    void Adjust(int32 Delta);
    void Observe(const DorbitFlight::EncounterView& Old, const DorbitFlight::EncounterView& View,
        bool bInitial, bool bSkipped);
    void Replay(const DorbitFlight::EncounterView& View, int32 Page, bool bJob);
    void Record(const DorbitFlight::EncounterView& View, uint32 Map, int32 Slot);
    bool IsReplayingRecord(uint32 Map, int32 Slot) const;
    void Tick(const UObject* Context, bool bHeld, bool bMute);

    // Advance only after the HUD actually shows this page. Automatic speech
    // can restart after a menu, while text keeps its place even when muted.
    static constexpr int32 PageRows = 4;
    struct FCaption
    {
        FString Text, Debrief, Briefing;
        double Duration = 0., Seconds = 0.;
        int32 First = 0;
        bool bSeen = false, bMore = false;
    };
    void Caption(FString Text, int32 Step, bool bReset);
    const FCaption* Caption() const { return Captions.IsEmpty() ? nullptr : &Captions[0]; }
    void ReadPage(int32 Rows, double Seconds);
    void SetMaster(int32 Percent);
    int32 Master = 100;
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
    TArray<FCaption> Captions;
    bool HasVoice(const FCaption& Page) const;
    void Silence();
    void Stop();
    void Interrupt();
    void Listen(TArray<FString> Lines);
    void Enqueue(const FString& Id);
};
