#pragma once

#include "CoreMinimal.h"

class APlayerController;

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
