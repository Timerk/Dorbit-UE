#include "FlightMenu.h"
#include "RollCallGuide.h"

#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Sound/SoundWaveProcedural.h"

float FFlightMenu::VolumeFor(ECue Cue) const
{
    const int32 Bus = Cue == ECue::Engine ? EnginePercent : Cue == ECue::Space ? AmbiencePercent :
        Cue == ECue::Music ? MusicPercent : EffectsPercent;
    return bMuted ? 0.f : MasterPercent * Bus * .0001f;
}

void FFlightMenu::UpdateMix()
{
    for (int32 I = Playing.Num() - 1; I >= 0; --I)
    {
        auto& Entry = Playing[I];
        auto* Source = Entry.Source.Get();
        if (!Source || !Source->IsPlaying()) Playing.RemoveAtSwap(I);
        else if (VolumeFor(Entry.Cue) == 0.f)
        {
            Source->Stop();
            Playing.RemoveAtSwap(I);
        }
        else if (Entry.Level != VolumeFor(Entry.Cue))
        {
            Entry.Level = VolumeFor(Entry.Cue);
            Source->SetVolumeMultiplier(Entry.Gain * Entry.Level);
        }
    }
}

void FFlightMenu::NavigationSounds(const UObject* Context, const DorbitFlight::Ship& Ship,
    int32 Waypoint, bool bFlying)
{
    if (bFlying && bInFlight)
    {
        if (LastMap != Ship.map) Play(Context, ECue::Jump);
        else if (bDocked != bool(Ship.docked)) Play(Context, Ship.docked ? ECue::Dock : ECue::Release);
        else if (Waypoint != INDEX_NONE && Waypoint != LastWaypoint) Play(Context, ECue::Route);
    }
    LastMap = Ship.map;
    bDocked = Ship.docked != 0;
    bInFlight = bFlying;
    LastWaypoint = Waypoint;
}

void FFlightMenu::EngineNoise(const UObject* Context, bool bBoost, uint32 Model, uint32 Map, bool bThreat)
{
    const double Now = FPlatformTime::Seconds();
    // Slow independent swells. Bounded voices fade out even if a link drops.
    if (Now >= NextSpace)
    {
        NextSpace = Now + 1.5;
        Play(Context, ECue::Space, 0.f, 1.f, Map);
    }
    if (Now >= NextBar)
    {
        NextBar = Now + 2.;
        Play(Context, ECue::Music, 0.f, 1.f, (Bar++ % 8) + (bThreat ? 8 : 0));
    }
    if (Now < NextEngine) return;
    NextEngine = Now + .33;
    Play(Context, ECue::Engine, 0.f, bBoost ? 1.f : .45f, Model + (bBoost ? 12 : 0));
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

namespace
{
constexpr int32 FeedbackRate = 24000;

void SynthesizeFlightCue(FFlightMenu::ECue Cue, float Pan, uint32 Variant, int32 Channels, TArray<int16>& Samples)
{
    using ECue = FFlightMenu::ECue;
    const bool bEngine = Cue == ECue::Engine;
    const bool bSpace = Cue == ECue::Space, bMusic = Cue == ECue::Music;
    const bool bBed = bEngine || bSpace || bMusic;

    // Filtered noise, in short overlapping bursts for the drive. The mixer
    // owns no persistent loop when changing pilots or pausing a guest.
    constexpr int32 Rate = FeedbackRate;
    const bool bClick = Cue == ECue::Click;
    const bool bDamage = Cue == ECue::Damage;
    const bool bBlast = Cue == ECue::Blast;
    const bool bBreak = Cue == ECue::Break;
    const bool bRocket = Cue == ECue::Rocket;
    const bool bShield = Cue == ECue::Shield;
    const bool bBell = Cue == ECue::Keel || Cue == ECue::Deck || Cue == ECue::Crown || Cue == ECue::Hollow;
    const float Resonance = Cue == ECue::Keel ? 287.f : Cue == ECue::Deck ? 421.f : Cue == ECue::Crown ? 623.f : 184.f;
    const int32 CountSamples = bSpace ? Rate * 3 : bMusic ? Rate * 4 : bBell ? (Cue == ECue::Hollow ? 5400 : 22080) :
        bEngine ? 15840 : bClick ? 840 : bBlast ? 14400 :
        bRocket ? 6720 : bDamage || bBreak ? 4800 : 2880;
    const float Left = FMath::Sqrt(1.f - FMath::Clamp(Pan, 0.f, 1.f));
    const float Right = FMath::Sqrt(1.f + FMath::Clamp(Pan, -1.f, 0.f));
    Samples.SetNumUninitialized(CountSamples * Channels);
    FRandomStream Noise(bEngine ? int32(FPlatformTime::Cycles()) : 2917);
    // Each hull has its own rotor fundamental and overtone ratio.
    const float Rotor = (47.f + 3.75f * (Variant % 12)) * (Variant >= 12 ? 1.33f : 1.f);
    constexpr float Chord[] = {110.f, 164.81f, 246.94f, 146.83f, 98.f, 130.81f, 196.f, 123.47f};
    const float Note = Chord[Variant % 8];
    float Low = 0.f, Bass = 0.f;
    for (int32 I = 0; I < CountSamples; ++I)
    {
        const float Tail = 1.f - float(I) / CountSamples;
        const float Cutoff = bEngine ? .04f : bClick ? .65f : bDamage ? .06f : bBlast ? .03f + .13f * Tail :
            bRocket ? .04f + .24f * (1.f - Tail) : bShield || bBreak ? .8f : .07f + .5f * Tail * Tail;
        Low += Cutoff * (Noise.FRandRange(-1.f, 1.f) - Low);
        Bass += .025f * (Low - Bass);
        const float Envelope = bBed ? FMath::Square(FMath::Sin(PI * Tail)) :
            FMath::Min(1.f, I / (bRocket ? 1000.f : 32.f)) * Tail * Tail;
        float Sound = bEngine ? Bass * 9000.f : bBlast ? (Low + Bass) * 26000.f :
            bBreak ? (Low * Tail + 3.f * Bass) * 10500.f : bShield ? (Low - Bass) * 5100.f :
            Low * (bClick ? 7200.f : bDamage ? 30000.f : 13500.f);
        const float Time = float(I) / Rate, PhaseTime = 2.f * PI * Time;
        if (bEngine)
        {
            const float Phase = PhaseTime * Rotor;
            Sound += 1450.f * FMath::Sin(Phase) + 580.f * FMath::Sin(Phase * (1.96f + .01f * (Variant % 12)));
        }
        else if (bSpace)
        {
            const float Phase = PhaseTime * (33.f + 5.25f * Variant);
            Sound = Bass * 4800.f + 630.f * FMath::Sin(Phase + .4f * FMath::Sin(Time * 5.f));
        }
        else if (bMusic)
        {
            // Original overlapping two-note pads. During combat the fifth
            // gives way to a pulsing octave on the next two-second attack.
            const float Phase = PhaseTime * Note;
            const float Pulse = .5f - .5f * FMath::Cos(PhaseTime * 2.f);
            Sound = 1650.f * FMath::Sin(Phase) + (Variant < 8 ? 850.f * FMath::Sin(Phase * 1.501f) :
                Pulse * (1600.f * FMath::Sin(Phase * 2.f) + 920.f * FMath::Sin(Phase * .5f)));
        }
        else if (Cue == ECue::WindUp)
            Sound = 5200.f * FMath::Sin(PhaseTime * (290.f + 2350.f * Time));
        else if (Cue == ECue::Locked)
            Sound = 5900.f * FMath::Sin(PhaseTime * 1360.f) + 2300.f * FMath::Sin(PhaseTime * 1860.f);
        else if (bRocket)
            Sound += 3000.f * FMath::Sin(PhaseTime * (110.f + 24.f * Variant + 270.f * Time));
        else if (Cue == ECue::Pulse)
            Sound += 3200.f * FMath::Sin(PhaseTime * (260.f + Variant * 114.f + 340.f * Tail));
        else if (Cue == ECue::Hull)
            Sound = 25000.f * Bass + 7800.f * Low + 3400.f * FMath::Sin(PhaseTime * 165.f);
        else if (Cue == ECue::Contact)
            Sound = 3000.f * FMath::Sin(PhaseTime * (130.f + 320.f * Tail)) + 6000.f * Low;
        else if (Cue >= ECue::Confirm && Cue <= ECue::Jump)
        {
            constexpr float Pitch[] = {660.f, 392.f, 880.f, 740.f, 494.f, 247.f, 330.f, 554.f};
            const float Base = Pitch[int32(Cue) - int32(ECue::Confirm)];
            Sound = 5100.f * FMath::Sin(PhaseTime * Base * (1.f + (Cue == ECue::Dock ? -2.f : 2.f) * Time));
            if (Cue == ECue::Part || Cue == ECue::Scan) Sound += 2450.f * FMath::Sin(PhaseTime * Base * 1.5f);
        }
        else if (bBell)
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
        if (Channels == 2) Samples[I * Channels + 1] = int16(Sample * Right);
    }
}
}

void FFlightMenu::Play(const UObject* Context, ECue Cue, float Pan, float Gain, uint32 Variant) const
{
    if (!VolumeFor(Cue) || Path.IsEmpty() || !FApp::CanEverRenderAudio()) return;

    const bool bBlast = Cue == ECue::Blast, bBreak = Cue == ECue::Break, bShield = Cue == ECue::Shield;
    const bool bDirectional = bBlast || bBreak || bShield || Cue == ECue::Receiver || Cue == ECue::Hull ||
        Cue == ECue::Contact || Cue == ECue::WindUp || Cue == ECue::Locked || Cue == ECue::Pulse || Cue == ECue::Rocket;
    const int32 Channels = bDirectional ? 2 : 1;

    // Cache only deterministic, centered beds. QueueAudio copies the PCM into
    // a fresh wave so overlapping voices never share a playback cursor.
    TArray<int16> Scratch;
    auto& Samples = Cue == ECue::Space && Pan == 0.f && Variant < UE_ARRAY_COUNT(SpaceSamples) ? SpaceSamples[Variant] :
        Cue == ECue::Music && Pan == 0.f && Variant < UE_ARRAY_COUNT(MusicSamples) ? MusicSamples[Variant] : Scratch;
    if (Samples.IsEmpty()) SynthesizeFlightCue(Cue, Pan, Variant, Channels, Samples);

    auto* Wave = NewObject<USoundWaveProcedural>();
    Wave->NumChannels = Channels;
    Wave->SetSampleRate(FeedbackRate);
    Wave->Duration = float(Samples.Num()) / (Channels * FeedbackRate);
    Wave->bLooping = false;
    Wave->QueueAudio(reinterpret_cast<const uint8*>(Samples.GetData()), Samples.Num() * sizeof(int16));
    // A procedural wave otherwise keeps producing silence after the queue
    // empties. Stop the auto-destroy component after the mixer drains it.
    if (bNight && (Cue == ECue::Damage || bBlast || bBreak)) Gain *= .45f;
    if (auto* Player = UGameplayStatics::SpawnSound2D(Context, Wave, VolumeFor(Cue) * Gain))
    {
        Playing.Add(FPlaying{Player, Cue, Gain, VolumeFor(Cue)});
        Player->StopDelayed(Wave->Duration + .05f);
    }
}
