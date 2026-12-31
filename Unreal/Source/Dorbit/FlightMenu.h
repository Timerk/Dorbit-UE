#pragma once

#include "CoreMinimal.h"
#include "FlightGamepad.h"

class APlayerController;
class UAudioComponent;
namespace DorbitFlight { struct Ship; namespace RollCall { struct View; } }

// Shared letterbox for Canvas drawing and pointer input on both menus.
struct FFlightMenuLayout
{
    float Scale;
    FVector2D Offset;
    FFlightMenuLayout(int32 Width, int32 Height,bool Console=false)
        : Scale(FMath::Min(Width / 960.f, Height / 540.f)),
          Offset((Width - Scale * 960.f) * .5f, (Height - Scale * 540.f) * .5f)
    {
        if (Console)
        {
            const float Unit = Scale*.5f;
            Scale = Unit*1.72f;
            Offset = FVector2D(267,110)*Unit;
        }
    }
};

struct FFlightMenu
{
    enum ERow { Sensitivity, Invert, Volume, Ambience, MasterVolume, EngineVolume, MusicVolume,
        Mute, Night, ReduceMotion, SolidText, Performance, Palette, Symbols, MessageSize, SolidMessages, Shake, ReturnToStation, Resume, Count };
    enum class ECue { Click, Pulse, Damage, Rocket, Shield, Break, Blast, Engine,
        Receiver, Latch, Crossing, Miss, Keel, Deck, Crown, Hollow, Hull, Contact, WindUp, Locked, Confirm, Cargo, Part, Scan, Route,
        Dock, Release, Jump, Space, Music };

    int32 LookPercent = 100;
    int32 MasterPercent = 100;
    int32 EnginePercent = 40;
    int32 MusicPercent = 30;
    int32 EffectsPercent = 70;
    int32 AmbiencePercent = 40;
    bool bNight = false, bSolidText = false;
    bool bInvert = false, bMuted = false, bReducedMotion = false, bPerformance = false;
    int32 Vision = 0, MessagePercent = 100, ShakePercent = 0;
    bool bSymbols = false, bSolidMessages = false;
    int32 Row = Sensitivity;
    static constexpr int32 VisibleRows = 10;
    int32 VisibleIndex() const { return !bCanReturn && Row == Resume ? Rows() - 1 : Row; }
    int32 FirstRow() const { return FMath::Clamp(VisibleIndex() - 6, 0, Rows() - VisibleRows); }
    enum class ERole { Hostile, Pilot, Station, Goal };
    FLinearColor Tint(ERole Role, FLinearColor Standard) const;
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
    void Play(const UObject* Context, ECue Cue, float Pan = 0.f, float Gain = 1.f, uint32 Variant = 0) const;
    void UpdateMix();
    void NavigationSounds(const UObject* Context, const DorbitFlight::Ship& Ship, int32 Waypoint, bool bFlying);
    void EngineNoise(const UObject* Context, bool bBoost, uint32 Model, uint32 Map, bool bThreat);
    void JobSounds(const UObject* Context, const DorbitFlight::Ship& Ship,
        const DorbitFlight::RollCall::View& Before, const DorbitFlight::RollCall::View& Current);
    void SampleFrames(double Now);
    int32 FPS = 0;
    FVector2D Look(double X, double Y) const
    {
        return FVector2D(X, bInvert ? -Y : Y) * FMath::RadiansToDegrees(.003 * LookPercent / 100.);
    }

private:
    struct FPlaying
    {
        TWeakObjectPtr<UAudioComponent> Source;
        ECue Cue;
        float Gain;
        float Level;
    };
    float VolumeFor(ECue Cue) const;
    mutable TArray<FPlaying> Playing;
    // Lazy mono PCM for eight maps (including gate arenas) and eight calm/eight threat pads.
    mutable TArray<int16> SpaceSamples[8];
    mutable TArray<int16> MusicSamples[16];
    int32 LastWaypoint = INDEX_NONE;
    uint32 LastMap = 0, Bar = 0;
    bool bInFlight = false, bDocked = false;
    double NextEngine = 0., NextSpace = 0., NextBar = 0.;
    double NextSignal = 0.;
    double SampleStart = 0.;
    int32 Frames = 0;
};
