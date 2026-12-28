#include "FlightMenu.h"
#include "RollCallGuide.h"

#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Sound/SoundWaveProcedural.h"

void FFlightMenu::EngineNoise(const UObject* Context, bool bBoost)
{
    const double Now = FPlatformTime::Seconds();
    if (Now < NextEngine) return;
    NextEngine = Now + .33;
    Play(Context, ECue::Engine, 0.f, bBoost ? 1.f : .45f);
}

void FFlightMenu::JobSounds(const UObject* Context, const DorbitFlight::Ship& Ship,
    const DorbitFlight::RollCall::View& Before, const DorbitFlight::RollCall::View& Current)
{
    namespace Job = DorbitFlight::RollCall;
    switch (Job::signal(Before, Current))
    {
    case Job::Signal::RescueLock: Play(Context, ECue::Latch); break;
    case Job::Signal::Crossing: Play(Context, ECue::Crossing); break;
    case Job::Signal::TooSlow: Play(Context, ECue::Miss); break;
    case Job::Signal::Keel: Play(Context, ECue::Keel); break;
    case Job::Signal::Deck: Play(Context, ECue::Deck); break;
    case Job::Signal::Crown: Play(Context, ECue::Crown); break;
    case Job::Signal::Hollow: Play(Context, ECue::Hollow); break;
    case Job::Signal::Quiet: break;
    }
    if (Current.state.tracked != Job::Rescue || Current.state.steps[Job::Rescue] != 1 || Ship.map != 0)
    {
        NextSignal = 0.;
        return;
    }
    const auto Offset = Job::Signals[1] - Ship.position();
    const double Distance = FMath::Sqrt(Offset.squared());
    const double Interval = Job::receiverInterval(Distance);
    const double Now = FPlatformTime::Seconds();
    if (!Interval || Now < NextSignal) return;
    NextSignal = Now + Interval;
    Play(Context, ECue::Receiver, float(Offset.dot(DorbitFlight::rotate(Ship, {0,1,0})) / Distance));
}

void FFlightMenu::Play(const UObject* Context, ECue Cue, float Pan, float Gain) const
{
    const bool bEngine = Cue == ECue::Engine;
    const int32 VolumePercent = bEngine ? AmbiencePercent : EffectsPercent;
    if (bMuted || !VolumePercent || Path.IsEmpty() || !FApp::CanEverRenderAudio()) return;

    // Filtered noise, in short overlapping bursts for the drive. The mixer
    // owns no persistent loop when changing pilots or pausing a guest.
    constexpr int32 Rate = 24000;
    const bool bClick = Cue == ECue::Click;
    const bool bDamage = Cue == ECue::Damage;
    const bool bBlast = Cue == ECue::Blast;
    const bool bBreak = Cue == ECue::Break;
    const bool bRocket = Cue == ECue::Rocket;
    const bool bShield = Cue == ECue::Shield;
    const bool bBell = Cue == ECue::Keel || Cue == ECue::Deck || Cue == ECue::Crown || Cue == ECue::Hollow;
    const float Resonance = Cue == ECue::Keel ? 287.f : Cue == ECue::Deck ? 421.f : Cue == ECue::Crown ? 623.f : 184.f;
    const int32 CountSamples = bBell ? (Cue == ECue::Hollow ? 5400 : 22080) :
        bEngine ? 15840 : bClick ? 840 : bBlast ? 14400 :
        bRocket ? 6720 : bDamage || bBreak ? 4800 : 2880;
    const bool bDirectional = bBlast || bBreak || bShield || Cue == ECue::Receiver;
    const int32 Channels = bDirectional ? 2 : 1;
    const float Left = FMath::Sqrt(1.f - FMath::Clamp(Pan, 0.f, 1.f));
    const float Right = FMath::Sqrt(1.f + FMath::Clamp(Pan, -1.f, 0.f));
    TArray<int16> Samples;
    Samples.SetNumUninitialized(CountSamples * Channels);
    FRandomStream Noise(bEngine ? int32(FPlatformTime::Cycles()) : 2917);
    float Low = 0.f, Bass = 0.f;
    for (int32 I = 0; I < CountSamples; ++I)
    {
        const float Tail = 1.f - float(I) / CountSamples;
        const float Cutoff = bEngine ? .04f : bClick ? .65f : bDamage ? .06f : bBlast ? .03f + .13f * Tail :
            bRocket ? .04f + .24f * (1.f - Tail) : bShield || bBreak ? .8f : .07f + .5f * Tail * Tail;
        Low += Cutoff * (Noise.FRandRange(-1.f, 1.f) - Low);
        Bass += .025f * (Low - Bass);
        const float Envelope = bEngine ? FMath::Square(FMath::Sin(PI * Tail)) :
            FMath::Min(1.f, I / (bRocket ? 1000.f : 32.f)) * Tail * Tail;
        float Sound = bEngine ? Bass * 9000.f : bBlast ? (Low + Bass) * 26000.f :
            bBreak ? (Low * Tail + 3.f * Bass) * 10500.f : bShield ? (Low - Bass) * 5100.f :
            Low * (bClick ? 7200.f : bDamage ? 30000.f : 13500.f);
        if (bBell)
        {
            // Inharmonic shell modes decay at different rates after the clapper hits.
            const float Phase = I * (2.f * PI * Resonance / Rate);
            Sound = 4800.f * FMath::Sin(Phase) + Tail * 2600.f * FMath::Sin(2.71f * Phase) +
                Tail * Tail * 1600.f * FMath::Sin(4.13f * Phase) + Low * FMath::Max(0.f, 6400.f - 18.f * I);
        }
        else if (Cue == ECue::Receiver) Sound = FMath::Sin(I * (2.f * PI * 1080.f / Rate)) * 3300.f;
        else if (Cue == ECue::Crossing || Cue == ECue::Miss)
        {
            const float Pitch = Cue == ECue::Miss ? 330.f - .043f * I : 440.f + .14f * I;
            Sound = 3900.f * FMath::Sin(I * (2.f * PI / Rate) * Pitch) + 3600.f * Low;
        }
        else if (Cue == ECue::Latch) Sound = Low * 18000.f + Bass * 14000.f;
        const float Sample = FMath::Clamp(Sound * Envelope, -32767.f, 32767.f);
        Samples[I * Channels] = int16(Sample * Left);
        if (bDirectional) Samples[I * Channels + 1] = int16(Sample * Right);
    }

    auto* Wave = NewObject<USoundWaveProcedural>();
    Wave->NumChannels = Channels;
    Wave->SetSampleRate(Rate);
    Wave->Duration = float(CountSamples) / Rate;
    Wave->bLooping = false;
    Wave->QueueAudio(reinterpret_cast<const uint8*>(Samples.GetData()), Samples.Num() * sizeof(int16));
    // A procedural wave otherwise keeps producing silence after the queue
    // empties. Stop the auto-destroy component after the mixer drains it.
    if (bNight && (bDamage || bBlast || bBreak)) Gain *= .45f;
    if (auto* Player = UGameplayStatics::SpawnSound2D(Context, Wave, VolumePercent * .01f * Gain))
        Player->StopDelayed(Wave->Duration + .05f);
}
