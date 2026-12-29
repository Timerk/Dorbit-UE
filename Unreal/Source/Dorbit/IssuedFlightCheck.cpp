#include "IssuedFlightCheck.h"

#if !UE_BUILD_SHIPPING
#include "FlightLink.h"
#include "FlightPilot.h"
#include "StationRules.h"
#include "AudioDevice.h"
#include "Engine/World.h"
#include "ISubmixBufferListener.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ScopeLock.h"

DEFINE_LOG_CATEGORY_STATIC(LogIssuedFlight, Log, All);

// Observe the output of the offline main mix. Keep only levels and durations,
// never a recording. Each cue must be separated by rendered silence.
class FIssuedMeter final : public ISubmixBufferListener
{
public:
    bool IsRenderingAudio() const override { return true; }

    void OnNewSubmixBuffer(const USoundSubmix*, float* Data, int32 Count, int32 Channels,
        int32 Rate, double) override
    {
        float Level = 0.f;
        for (int32 I = 0; I < Count; ++I) Level = FMath::Max(Level, FMath::Abs(Data[I]));
        const double Duration = double(Count) / Channels / Rate;
        FScopeLock Guard(&Lock);
        Peak = FMath::Max(Peak, Level);
        if (Level > .0001f)
        {
            Signal += Duration;
            Quiet = 0.;
        }
        else Quiet += Duration;
    }

    bool HeardBriefing()
    {
        FScopeLock Guard(&Lock);
        return Signal >= .35;
    }

    bool Read(float& OutPeak, double& OutSignal, double Silence = .15)
    {
        FScopeLock Guard(&Lock);
        if (Quiet < Silence) return false;
        OutPeak = Peak;
        OutSignal = Signal;
        Peak = 0.f;
        Signal = Quiet = 0.;
        return true;
    }

private:
    FCriticalSection Lock;
    float Peak = 0.f;
    double Signal = 0., Quiet = 0.;
};

FIssuedFlightCheck::~FIssuedFlightCheck()
{
    if (Meter && Device.IsValid())
        Device->UnregisterSubmixBufferListener(Meter.ToSharedRef(), Device->GetMainSubmixObject());
}

void FIssuedFlightCheck::Finish(const TCHAR* Error)
{
    bFinished = true;
    if (Error)
    {
        UE_LOG(LogIssuedFlight, Error, TEXT("%s"), Error);
    }
    else
    {
        UE_LOG(LogIssuedFlight, Display, TEXT("DORBIT_ISSUED_%s_OK"), bRejected ? TEXT("REJECTED") : TEXT("ACCEPTED"));
    }
    FPlatformMisc::RequestExit(false);
}

bool FIssuedFlightCheck::Start(const FString& Mode, const FString& Server)
{
    // Validate before constructing a link (which could otherwise create a
    // development key) or taking the offline guest branch in BeginPlay.
    bRejected = Mode == TEXT("rejected");
    FString UserDir, Host, PortText;
    int32 Port = 0;
    if ((!bRejected && Mode != TEXT("accepted")) || !FApp::IsUnattended() ||
        !FParse::Value(FCommandLine::Get(), TEXT("UserDir="), UserDir) || UserDir.IsEmpty() ||
        FParse::Param(FCommandLine::Get(), TEXT("DorbitPairTest")) ||
        FPlatformMisc::GetEnvironmentVariable(TEXT("DORBIT_PILOT_FILE")).IsEmpty() ||
        !Server.Split(TEXT(":"), &Host, &PortText) || Host != TEXT("127.0.0.1") ||
        !LexTryParseString(Port, *PortText) || Port < 1 || Port > 65535 || PortText != LexToString(Port))
    {
        Finish(TEXT("Invalid issued flight check configuration"));
        return false;
    }
    Deadline = FPlatformTime::Seconds() + 90.;
    return true;
}

void FIssuedFlightCheck::Tick(AFlightPilot& Pilot, float Seconds)
{
    if (bFinished) return;
    if (FPlatformTime::Seconds() >= Deadline) return Finish(TEXT("Issued flight check timed out"));
    auto& Link = *Pilot.Link;
    if (!Link.bIssued || !Link.bCredentialReady || Link.Profile.IsValid())
        return Finish(TEXT("Issued pilot file was not loaded"));

    // Each new authenticated session starts in preflight. Exercise both
    // transitions without a purchase and wait out the station rate limit.
    if (!bRejected && Link.Ready() && !Link.Encounter().handled)
    {
        if (!Pilot.Drive.Ship.docked || Pilot.Drive.Ship.life)
            return Finish(TEXT("Issued pilot arrived outside preflight"));
        Pilot.PreflightOrder(DorbitFlight::Launch);
    }
    else if (!bRejected && Link.Ready() && Link.Encounter().handled == 1 && LaunchTime &&
        FPlatformTime::Seconds() >= LaunchTime + .25)
        Pilot.PreflightOrder(uint32(DorbitFlight::StationAction::ReturnToStation));
    const double Retry = Link.RetryAt;
    const auto Nonce = Link.Challenge.nonce;
    Pilot.Fly({}, Seconds);
    if (Link.RetryAt != Retry)
    {
        if (!bRejected || !Link.bClosedAfterProof || Nonce == FirstNonce)
            return Finish(TEXT("Unexpected connection failure or repeated challenge"));
        FirstNonce = Nonce;
        UE_LOG(LogIssuedFlight, Display, TEXT("DORBIT_ISSUED_CLOSED"));
        if (++Closures == 2) Finish();
        return;
    }
    if (!Link.Ready()) return;
    if (bRejected || !Link.bProofSent || Link.Pilots != 1 || Link.World.ships[0].id != Link.World.owner)
        return Finish(TEXT("Unexpected join or non-isolated server"));
    const auto& Fight = Link.Encounter();
    if (!Fight.handled) return;
    if (Fight.handled == 1)
    {
        if (Fight.result != uint32(DorbitFlight::StationResult::Ok) || !Link.World.ack ||
            Link.World.ships[0].docked || Link.World.ships[0].life != 1)
            return Finish(TEXT("Invalid launch receipt"));
        if (!LaunchTime) LaunchTime = FPlatformTime::Seconds();
        return;
    }
    if (!LaunchTime || Fight.handled != 2 || Fight.result != uint32(DorbitFlight::StationResult::Ok) ||
        !Link.World.ack || !Link.World.ships[0].docked || Link.World.ships[0].life != 2)
        return Finish(TEXT("Invalid station return receipt"));
    if (!FirstOwner)
    {
        UE_LOG(LogIssuedFlight, Display, TEXT("DORBIT_ISSUED_DOCK ack=%u"), Link.World.ack);
        FirstOwner = Link.World.owner;
        LaunchTime = 0.;
        FirstNonce = Link.Challenge.nonce;
        Link.Disconnect(true);
        Pilot.Drive = {};
        return;
    }
    if (Link.World.owner == FirstOwner || Link.Challenge.nonce == FirstNonce)
        return Finish(TEXT("Rejoin did not establish a fresh session"));
    CheckAudio(Pilot);
}

void FIssuedFlightCheck::CheckAudio(AFlightPilot& Pilot)
{
    if (!Meter)
    {
        UE_LOG(LogIssuedFlight, Display, TEXT("DORBIT_ISSUED_REJOIN ack=%u"), Pilot.Link->World.ack);
        Device = Pilot.GetWorld()->GetAudioDevice();
        if (!Device.IsValid() || !Device->IsNonRealtime()) return Finish(TEXT("No offline audio mixer"));
        Meter = MakeShared<FIssuedMeter, ESPMode::ThreadSafe>();
        Device->RegisterSubmixBufferListener(Meter.ToSharedRef(), Device->GetMainSubmixObject());
        // Unattended runs normally disable feedback. Use the launcher's fresh UserDir.
        Pilot.Menu.Load(FPaths::ProjectSavedDir() / TEXT("IssuedFlight.ini"));
        return;
    }
    using ECue = FFlightMenu::ECue;
    static constexpr ECue Cues[] = {ECue::Click, ECue::Pulse, ECue::Damage, ECue::Engine, ECue::Deck,
        ECue::Space, ECue::Music, ECue::Music, ECue::Music};
    static const TCHAR* Names[] = {TEXT("CLICK"), TEXT("LASER"), TEXT("DAMAGE"), TEXT("DRIVE"), TEXT("BELL"),
        TEXT("SPACE"), TEXT("MUSIC"), TEXT("THREAT"), TEXT("MUTED")};
    static_assert(UE_ARRAY_COUNT(Cues) == UE_ARRAY_COUNT(Names));
    const bool bVoice = Cue == int32(UE_ARRAY_COUNT(Cues));
    float Peak;
    double Signal;
    if (bVoice && VoiceCheck == EVoiceCheck::Begin)
    {
        Pilot.Radio.Tick(&Pilot, false, false);
        if (!Meter->HeardBriefing()) return;
        Pilot.Radio.Tick(&Pilot, true, false);
        VoiceCheck = EVoiceCheck::Hold;
        return;
    }
    if (bVoice && VoiceCheck == EVoiceCheck::Hold)
    {
        // Hold the receiver longer than the 8.27-second source clip.
        Pilot.Radio.Tick(&Pilot, true, false);
        if (!Meter->Read(Peak, Signal, 9.)) return;
        if (Signal >= 2.) return Finish(TEXT("Radio continued playing under the menu"));
        Pilot.Radio.Tick(&Pilot, false, false);
        if (!Pilot.Radio.IsBusy()) return Finish(TEXT("Held voice was lost"));
        VoiceCheck = EVoiceCheck::Replay;
        return;
    }
    // Pauses in a spoken line can exceed the meter's silence threshold.
    if (bVoice)
    {
        Pilot.Radio.Tick(&Pilot, false, false);
        if (Pilot.Radio.IsBusy()) return;
    }
    if (!Meter->Read(Peak, Signal)) return;
    if (bVoice)
    {
        if (Peak < .001f || Signal < 7. || Signal > 8.4)
            return Finish(TEXT("Expected only the complete Roll Call briefing after the hold"));
        UE_LOG(LogIssuedFlight, Display, TEXT("DORBIT_ISSUED_VOICE peak=%.5f active_ms=%.1f held_ms=9000"), Peak, Signal * 1000.);
        return Finish();
    }
    if (Cue == INDEX_NONE)
    {
        if (Signal > 0.) return Finish(TEXT("Expected silence before feedback"));
    }
    else if (Cue == int32(UE_ARRAY_COUNT(Cues)) - 1)
    {
        Pilot.Menu.bMuted = false;
        if (Signal > 0.) return Finish(TEXT("Unexpected sound while muted"));
        UE_LOG(LogIssuedFlight, Display, TEXT("DORBIT_ISSUED_MUTED"));
    }
    else
    {
        // Click through the first music pad have increasing duration even with
        // mixer block rounding and quiet tails below the meter threshold.
        const bool bThreat = Cue == int32(UE_ARRAY_COUNT(Cues)) - 2;
        if (Peak < .001f || Peak >= 1.f || (bThreat ? Signal < 3. : Signal < PreviousSignal + .01))
            return Finish(TEXT("Missing or indistinct feedback in the offline mix"));
        PreviousSignal = Signal;
        UE_LOG(LogIssuedFlight, Display, TEXT("DORBIT_ISSUED_%s peak=%.5f active_ms=%.1f"), Names[Cue], Peak, Signal * 1000.);
    }
    if (++Cue == int32(UE_ARRAY_COUNT(Cues)))
    {
        double LongestLineMs;
        if (!FFlightRadio::CheckVoiceBank(LongestLineMs))
            return Finish(TEXT("Incomplete or corrupt dialogue bank"));
        UE_LOG(LogIssuedFlight, Display, TEXT("DORBIT_RADIO_BANK count=201 longest_decode_ms=%.3f"), LongestLineMs);
        // A rejoin may have queued the first campaign line. Isolate the
        // interrupted briefing so another clip cannot satisfy the meter.
        Pilot.Radio.Clear();
        if (!Pilot.Radio.Play(&Pilot, TEXT("roll_0_brief")))
            Finish(TEXT("Could not start the Roll Call briefing"));
        return;
    }
    Pilot.Menu.bMuted = Cue == int32(UE_ARRAY_COUNT(Cues)) - 1;
    Pilot.Menu.Play(&Pilot, Cues[Cue], 0.f, 1.f, Cue == int32(UE_ARRAY_COUNT(Cues)) - 2 ? 8 : 0);
}
#endif
