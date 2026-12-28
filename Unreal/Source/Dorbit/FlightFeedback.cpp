#include "FlightMenu.h"

#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Sound/SoundWaveProcedural.h"

void FFlightMenu::Play(const UObject* Context, ECue Cue) const
{
    if (bMuted || !EffectsPercent || Path.IsEmpty() || !FApp::CanEverRenderAudio()) return;

    // Short, non-tonal transients. Sweep the cutoff down for the laser and
    // use a slower, heavier burst for damage. No persistent audio stream.
    constexpr int32 Rate = 24000;
    const bool bClick = Cue == ECue::Click;
    const bool bDamage = Cue == ECue::Damage;
    const int32 CountSamples = bClick ? 840 : bDamage ? 4800 : 2880;
    TArray<int16> Samples;
    Samples.SetNumUninitialized(CountSamples);
    FRandomStream Noise(2917);
    float Low = 0.f;
    for (int32 I = 0; I < CountSamples; ++I)
    {
        const float Tail = 1.f - float(I) / CountSamples;
        const float Cutoff = bClick ? .65f : bDamage ? .06f : .07f + .5f * Tail * Tail;
        Low += Cutoff * (Noise.FRandRange(-1.f, 1.f) - Low);
        const float Envelope = FMath::Min(1.f, I / 32.f) * Tail * Tail;
        Samples[I] = int16(Low * Envelope * (bClick ? 7200.f : bDamage ? 30000.f : 13500.f));
    }

    auto* Wave = NewObject<USoundWaveProcedural>();
    Wave->NumChannels = 1;
    Wave->SetSampleRate(Rate);
    Wave->Duration = float(CountSamples) / Rate;
    Wave->bLooping = false;
    Wave->QueueAudio(reinterpret_cast<const uint8*>(Samples.GetData()), CountSamples * sizeof(int16));
    // A procedural wave otherwise keeps producing silence after the queue
    // empties. Stop the auto-destroy component after the mixer drains it.
    if (auto* Player = UGameplayStatics::SpawnSound2D(Context, Wave, EffectsPercent * .01f))
        Player->StopDelayed(Wave->Duration + .05f);
}
