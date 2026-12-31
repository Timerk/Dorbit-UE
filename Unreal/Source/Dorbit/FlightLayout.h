#pragma once

// Flight-space coordinates after HUD scaling. Leave room for the sights,
// the full lower-left dial and the target readout at the largest size.
struct FFlightLayout
{
    float W, H, Left;
    bool Enlarged;
    bool StackedHints = false;

    static bool ServiceHint(bool Away, bool Damaged, bool Repairing, bool Rescue)
    {
        return !Rescue && (!Away || Damaged || Repairing);
    }
    static int Percent(float Fraction)
    {
        if (Fraction <= 0.f) return 0;
        if (Fraction >= 1.f) return 100;
        return FMath::Clamp(FMath::FloorToInt(Fraction * 100.f), 1, 99);
    }
    static FString Share(float Fraction)
    {
        if (Fraction > 0.f && Fraction < .01f) return TEXT("<1%");
        return FString::Printf(TEXT("%d%%"),Percent(Fraction));
    }
    // Keep the default navigation column between the objective and radar.
    float NavigationX(float Width) const
    {
        return FMath::Max((W - Width) * .5f, FMath::Min(Left + 498.f, W - Width - 394.f));
    }
    float TargetBase() const { return H - (Enlarged ? 23.f : 88.f); }
    float CommsTop(float Zoom = 1.f) const
    {
        return Enlarged ? 344.f : FMath::Min(404.f, 520.f - 96.f * Zoom);
    }
    float CommsWidth(float Zoom) const
    {
        return FMath::Min(564.f * Zoom, W * .5f - Left - 50.f);
    }
    float RightRow(float Y) const
    {
        if (!Enlarged) return Y;
        return Y < 532.f ? 436.f + (Y - 444.f) * (20.f / 28.f) :
            497.f + (Y - 532.f) * (20.f / 28.f);
    }
    float HuntRow() const { return StackedHints ? H - 248.f : Enlarged ? H - 216.f : 590.f; }
    float LessonScale() const { return Enlarged ? FMath::Min(1.f, (W - 1020.f) / 660.f) : 1.f; }
    // Put hints beside a wrapped bar and below a single row.
    // Leave the dial and target their full widths, even with a vertical bar.
    bool CompactHints(bool bVerticalBar) const { return Enlarged || (bVerticalBar && W < 2000); }
    FVector2D HintSize() const
    {
        if (StackedHints) return {176,144};
        return {FMath::Min(600.f, W - (Left + 440) - 422), 38};
    }
    FVector2D HintOrigin(float Multiple = 1.f) const
    {
        if (StackedHints) return {(W - 422) / Multiple - HintSize().X, H / Multiple - 158};
        return {((W + Left + 440 - 422) / Multiple - HintSize().X) * .5, H / Multiple - 50};
    }
};
