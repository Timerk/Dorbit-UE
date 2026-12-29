#pragma once

#if !UE_BUILD_SHIPPING
#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "CampaignCockpit.h"

class AFlightPilot;
class APlayerController;

// One independent offline writer per route. Stages 0 and 1 earn missions,
// stage 2 proves the ending came back from disk in a third process.
class FCampaignCockpitCheck
{
public:
    bool Start(const FString& Route);
    void Tick(AFlightPilot& Pilot,APlayerController& PC);
    int32 Objective = -1, Journal = -1;
    bool bActivePage = false;
    FString EndingText;
    DorbitFlight::Campaign::Channel Meter = DorbitFlight::Campaign::Channel::Unset;
private:
    enum class EPhase { Start, Flight, Journal, Replay, History, Latest, Close, Advance, Choice, Done };
    EPhase Phase = EPhase::Start;
    DorbitFlight::CampaignCockpit Flight;
    FString Channel, ExpectedCaption;
    int32 Part = -1, Frames = 0, Wait = 45;
    FKey Down;
    bool bReplay = false;

    void Present(AFlightPilot& Pilot);
    void Finish(AFlightPilot& Pilot);
    void Fail(const TCHAR* Reason);
};
#endif
