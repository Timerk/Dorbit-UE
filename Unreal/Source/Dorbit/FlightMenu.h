#pragma once

#include "CoreMinimal.h"

class APlayerController;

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
    enum ERow { Sensitivity, Invert, Volume, Mute, ReduceMotion, Performance, Resume, Count };
    enum class ECue { Click, Pulse, Damage };

    int32 LookPercent = 100;
    int32 EffectsPercent = 70;
    bool bInvert = false, bMuted = false, bReducedMotion = false, bPerformance = false;
    int32 Row = Sensitivity;
    bool bOpen = false, bReleasing = false, bSaveFailed = false;
    FString Path;

    static FString SettingsPath();
    void Load(const FString& SettingsPath);
    void Adjust(int32 Direction);
    void Move(int32 Direction);
    bool Poll(APlayerController& PC, bool bEscapeOpens);
    bool RequestsMainMenu(APlayerController& PC) const;
    static bool ControlsHeld(APlayerController& PC);
    void Play(const UObject* Context, ECue Cue) const;
    void SampleFrames(double Now);
    int32 FPS = 0;
    FVector2D Look(double X, double Y) const
    {
        return FVector2D(X, bInvert ? -Y : Y) * FMath::RadiansToDegrees(.003 * LookPercent / 100.);
    }

private:
    double SampleStart = 0.;
    int32 Frames = 0;
};
