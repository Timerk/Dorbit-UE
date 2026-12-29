#pragma once

// Flight-space coordinates after HUD scaling. Leave room for the sights,
// the full lower-left dial and the target readout at the largest size.
struct FFlightLayout
{
    float W, H, Left;
    bool Enlarged;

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
    float HuntRow() const { return Enlarged ? H - 216.f : 590.f; }
    float LessonScale() const { return Enlarged ? FMath::Min(1.f, (W - 1020.f) / 660.f) : 1.f; }
    // At large sizes use two rows of four controls below the lowest slot.
    // Leave the dial and target their full widths, even with a vertical bar.
    bool CompactHints(bool bVerticalBar) const { return Enlarged || (bVerticalBar && W < 2000); }
    FVector2D HintSize() const
    {
        return {FMath::Min(600.f, W - (Left + 440) - 422), 38};
    }
    FVector2D HintOrigin(float Multiple = 1.f) const
    {
        return {((W + Left + 440 - 422) / Multiple - HintSize().X) * .5, H / Multiple - 50};
    }
};
