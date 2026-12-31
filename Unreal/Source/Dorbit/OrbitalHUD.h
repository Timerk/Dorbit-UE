#pragma once

#include "CoreMinimal.h"

struct FFlightFeedback;
class AHUD;
class UCanvas;
class UFont;
class UTexture2D;

// Coordinates are design pixels. The cockpit can change scale between instruments.
struct FOrbitalHUD
{
    AHUD& HUD;
    UCanvas& Canvas;
    const float& Scale;
    UTexture2D* Atlas;
    UFont* Regular;
    UFont* Bold;
    bool bSolid;

    static UTexture2D* CreateMask();
    static UFont* Font(UObject* Outer, bool bBold, int32 Points);
    static FVector2D Ray(double Radians);
    static const FLinearColor Ink, Muted, Amber, Line, Cyan, Mint, Danger, Shadow;

    void Mask(int32 Cell, FVector2D Centre, FVector2D Half, FLinearColor Tint) const;
    void Shade(FVector2D At, FVector2D Size, float Opacity = .65f) const;
    void Glass(FVector2D At, FVector2D Size, float Opacity = .50f) const;
    void Notice(FVector2D At, FVector2D Size, FLinearColor Accent, float Glow = .5f) const;
    void Stroke(FVector2D A, FVector2D B, FLinearColor Tint, double Width = 1.) const;
    void Arc(FVector2D C, double R, double Start, double Span, FLinearColor Tint, double Width = 1.) const;
    void Plate(FVector2D At, FVector2D Size, double Cut, FLinearColor Fill, FLinearColor Rim, double Width = 1.) const;
    void Type(const FString& Text, FVector2D At, FLinearColor Tint, double Pixels = 16., double Align = 0.,
        double Tracking = 0., double Limit = 0., bool bBold = true, UFont* Face = nullptr) const;
    void Glyph(FVector2D C, double R, bool bShield, FLinearColor Tint) const;
    void Dial(FVector2D C, const FFlightFeedback& State, double Energy, FLinearColor ShieldTint, FLinearColor HullTint) const;
    void Sight(FVector2D C, const FFlightFeedback& State, FLinearColor ShieldTint, FLinearColor HullTint, bool bBattle) const;
    void Bracket(FVector2D C, double R, FLinearColor Tint, bool bLock, double Phase, double Progress, double Aspect, float Hit,
        TFunctionRef<bool(FVector2D,FVector2D)> Clear) const;
    void Critical(FVector2D Size, FLinearColor Tint, float Strength) const;
    void Mission(FVector2D At, const FString& Title, const FString& Progress, double Width) const;
};
