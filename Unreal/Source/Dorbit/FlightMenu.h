#pragma once

#include "CoreMinimal.h"
#include "FlightGamepad.h"

class APlayerController;
namespace DorbitFlight { struct Ship; namespace RollCall { struct View; } }

// Shared letterbox for Canvas drawing and pointer input on both menus.
struct FFlightMenuLayout
{
    float Scale;
    FVector2D Offset;
    FFlightMenuLayout(int32 Width, int32 Height)
        : Scale(FMath::Min(Width / 960.f, Height / 540.f)),
          Offset((Width - Scale * 960.f) * .5f, (Height - Scale * 540.f) * .5f) {}
};

struct FFlightMenu
{
    enum ERow { Sensitivity, Invert, Volume, Ambience, Mute, Night, ReduceMotion, SolidText, Performance, ReturnToStation, Resume, Count };
    enum class ECue { Click, Pulse, Damage, Rocket, Shield, Break, Blast, Engine,
        Receiver, Latch, Crossing, Miss, Keel, Deck, Crown, Hollow };

    int32 LookPercent = 100;
    int32 EffectsPercent = 70;
    int32 AmbiencePercent = 40;
    bool bNight = false, bSolidText = false;
    bool bInvert = false, bMuted = false, bReducedMotion = false, bPerformance = false;
    int32 Row = Sensitivity;
    bool bOpen = false, bReleasing = false, bSaveFailed = false;
    bool bCanReturn = false, bRequestReturn = false;
    double ReturnUntil = 0.;
    int32 Rows() const { return bCanReturn ? Count : Count - 1; }
    int32 Item(int32 Index) const { return !bCanReturn && Index == ReturnToStation ? Resume : Index; }
    float Pitch() const { return bCanReturn ? 28.f : 31.f; }
    FString Path;
    FFlightGamepad Pad;

    static FString SettingsPath();
    void Load(const FString& SettingsPath);
    void Adjust(int32 Direction);
    void Move(int32 Direction);
    bool Poll(APlayerController& PC, bool bEscapeOpens);
    bool RequestsMainMenu(APlayerController& PC) const;
    static bool ControlsHeld(APlayerController& PC);
    void Play(const UObject* Context, ECue Cue, float Pan = 0.f, float Gain = 1.f) const;
    void EngineNoise(const UObject* Context, bool bBoost);
    void JobSounds(const UObject* Context, const DorbitFlight::Ship& Ship,
        const DorbitFlight::RollCall::View& Before, const DorbitFlight::RollCall::View& Current);
    void SampleFrames(double Now);
    int32 FPS = 0;
    FVector2D Look(double X, double Y) const
    {
        return FVector2D(X, bInvert ? -Y : Y) * FMath::RadiansToDegrees(.003 * LookPercent / 100.);
    }

private:
    double NextEngine = 0.;
    double NextSignal = 0.;
    double SampleStart = 0.;
    int32 Frames = 0;
};
