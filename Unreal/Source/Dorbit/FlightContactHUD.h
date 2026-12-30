#pragma once

#include "CoreMinimal.h"
#include "MapOneContacts.h"

namespace FlightContactHUD
{
using FBounds = TArray<FBox2D, TInlineAllocator<64>>;

inline bool Clear(FVector2D At, FVector2D Half, const FBounds& Reserved)
{
    const FBox2D Bounds(At - Half, At + Half);
    return !Reserved.ContainsByPredicate([&](const FBox2D& Used) { return Used.Intersect(Bounds); });
}

// Keep the arrow on its true bearing when a panel covers the screen edge.
inline bool FindBearing(FVector2D Centre, FVector2D Direction, double Length, const FBounds& Reserved, FVector2D& Tip)
{
    const auto Fits = [&](double Reach)
    {
        Tip = Centre + Direction * Reach;
        return Clear(Tip - Direction * 7., FVector2D(14.), Reserved);
    };
    for (double Reach = Length; Reach > 96.; Reach -= 24.)
        if (Fits(Reach)) return true;

    // Only on a crowded ray, use the outer margin and gaps between the
    // normal steps. Keep the whole arrow on screen and the reticle clear.
    // If even this ray is covered, never slide sideways onto a false bearing.
    const double Edge = FMath::Max(FMath::Abs(Direction.X) / (Centre.X - 16.),
        FMath::Abs(Direction.Y) / (Centre.Y - 16.));
    if (Edge <= 0.) return false;
    for (double Reach = 1. / Edge; Reach > 96.; Reach -= 6.)
        if (Fits(Reach)) return true;
    return false;
}

enum class ESymbol { Laser, Lance, Charge, Fan, Burst, Returning, Pilot };

inline ESymbol Symbol(DorbitFlight::AttackKind Attack)
{
    using K = DorbitFlight::AttackKind;
    switch (Attack)
    {
    case K::Lance: return ESymbol::Lance;
    case K::Charge: return ESymbol::Charge;
    case K::Fan: return ESymbol::Fan;
    case K::Burst: return ESymbol::Burst;
    default: return ESymbol::Laser;
    }
}

inline const TCHAR* Role(ESymbol Icon)
{
    switch (Icon)
    {
    case ESymbol::Laser: return TEXT("LASER");
    case ESymbol::Lance: return TEXT("LANCE");
    case ESymbol::Charge: return TEXT("CHARGE");
    case ESymbol::Fan: return TEXT("FAN");
    case ESymbol::Burst: return TEXT("BURST");
    case ESymbol::Returning: return TEXT("RETURNING");
    default: return TEXT("PILOT");
    }
}

// Vector symbols stay legible on a bright planet and do not depend on font coverage.
template<class TStroke>
void Glyph(ESymbol Icon, FVector2D At, FLinearColor Color, const TStroke& Stroke)
{
    const auto Line = [&](double X, double Y, double U, double V)
    {
        Stroke(At + FVector2D(X, Y), At + FVector2D(U, V), Color, 2.4f);
    };
    switch (Icon)
    {
    case ESymbol::Laser:
        Line(3,-9,-5,1); Line(-5,1,5,-1); Line(5,-1,-3,9);
        break;
    case ESymbol::Lance:
        Line(0,9,0,-9); Line(-5,-2,0,-9); Line(5,-2,0,-9);
        break;
    case ESymbol::Charge:
        for (int32 Y : {-8, 0}) { Line(-7,Y+7,0,Y); Line(0,Y,7,Y+7); }
        break;
    case ESymbol::Fan:
        for (int32 X : {-8, 0, 8}) Line(0,7,X,-7);
        break;
    case ESymbol::Burst:
        for (int32 X : {-6, 0, 6}) Line(X-2,6,X+2,-6);
        break;
    case ESymbol::Returning:
        Line(-7,-3,6,-3); Line(6,-3,6,6); Line(-7,-3,-2,-8); Line(-7,-3,-2,2);
        break;
    case ESymbol::Pilot:
        Line(-9,-4,0,4); Line(0,4,9,-4); Line(0,-7,0,0);
        break;
    }
}

struct FTag
{
    FVector2D Centre;
    double Radius;
    FString Name, Range;
    ESymbol Icon;
    FLinearColor Tint;
    int32 Priority;
    bool bFocus;
};

inline double LockProgress(double Age, bool bReducedMotion)
{
    if (bReducedMotion || Age >= .4) return 1.;
    return 1.-FMath::Pow(1.-FMath::Max(0.,Age)/.4,1./.35);
}

// A caption must clear the full reticle. Bracket corners can occupy its
// empty interior, including when a Scout is centred on the crosshair.
inline bool ClearCorner(FVector2D At, FVector2D Half, const FBounds& Reserved, int32 Sight, double AimScale)
{
    const FBox2D Rect(At-Half,At+Half);
    for (int32 I=0; I<Reserved.Num(); ++I)
    {
        if (!Reserved[I].Intersect(Rect)) continue;
        if (I != Sight) return false;
        const auto Delta = (At-Reserved[I].GetCenter()).GetAbs();
        if (Delta.Size()+Half.GetMax() > 61.*AimScale || (Delta-Half).GetMax()<14.*AimScale) return false;
    }
    return true;
}

// The Harbinger's raised spine and outer rails extend beyond its aiming
// brackets. Give captions room for that silhouette without changing locks.
inline double CaptionRadius(DorbitFlight::Species Species, double Bracket)
{
    return Species == DorbitFlight::Species::Harbinger ? Bracket * 1.75 : Bracket;
}

// Work in shared HUD units. The leader attaches to the near end of the
// title rule. Prefer a horizontal run, then step above and below the lock.
inline bool Readout(FVector2D Centre, double Radius, FVector2D Size, FVector2D Screen,
    const FBounds& Reserved, FVector2D& Corner, FVector2D& Start, FVector2D& End, int32 PreferredSide = 0,
    double Bracket = 0.)
{
    const FVector2D Half = Size * .5;
    const double Inset = 14.;
    if (Size.X + 2*Inset > Screen.X || Size.Y + 2*Inset > Screen.Y) return false;
    const double First = PreferredSide < 0 ? -1. : 1.;
    for (double Rise : {0., -1., 1., -2., 2.})
        for (double Side : {First, -First})
        {
            const double X = Centre.X + Side * (Radius + 36. + Half.X);
            const double Y = Centre.Y + Rise * (Half.Y + 14.);
            const FVector2D At(FMath::Clamp(X, Inset + Half.X, Screen.X - Inset - Half.X),
                FMath::Clamp(Y, Inset + Half.Y, Screen.Y - Inset - Half.Y));
            if ((At.X - Centre.X) * Side < Half.X + Radius + 18. ||
                !Clear(At, Half + FVector2D(5.), Reserved)) continue;
            Corner = At - Half;
            End = Corner + FVector2D(Side > 0. ? 0. : Size.X, Size.Y * .25);
            // Join the side tick even when the hull needs a wider caption margin.
            Start = Centre + FVector2D(Side * ((Bracket > 0. ? Bracket : Radius) + 9.), 0.);
            return true;
        }
    return false;
}

// Compute every bracket first. A caption cannot cover another contact that
// happens to be later in the roster. Try a short form before dropping a tag.
inline bool Place(FVector2D C, double Radius, FVector2D Half, FVector2D Screen, const FBounds& Reserved, FVector2D& At)
{
    const auto Step = Half + FVector2D(Radius + 10.);
    const auto Fits = [&](FVector2D Candidate)
    {
        const FBox2D Box(Candidate - Half, Candidate + Half);
        return Box.Min.X >= 10. && Box.Min.Y >= 10. && Box.Max.X <= Screen.X - 10. &&
            Box.Max.Y <= Screen.Y - 10. && Clear(Candidate, Half, Reserved);
    };
    // Offset toward a clear column when two ships share a similar screen bearing.
    for (double Shift : {0., -.33, .33, -.65, .65})
        for (double Sign : {-1., 1.})
        {
            At = C + FVector2D(Shift * Half.X, Sign * Step.Y);
            if (Fits(At)) return true;
            At = C + FVector2D(Sign * Step.X, Shift * Half.Y);
            if (Fits(At)) return true;
        }
    // A ship crossing the speed strip can lose its entire bracket. Try one
    // extra row on the same centreline, keeping the caption near the ship.
    for (double Sign : {-1., 1.})
    {
        At = C + FVector2D(0., Sign * (Step.Y + 24.));
        if (Fits(At)) return true;
    }
    return false;
}

// Trim only the extra padding. Drawing a later background must never paint
// over a glyph already placed beside it, even with tight HUD line spacing.
inline bool Backing(FBox2D Run, const FBounds& TextRuns, FBox2D& Box)
{
    Box = FBox2D(Run.Min - FVector2D(2.), Run.Max + FVector2D(2.));
    for (const auto& Earlier : TextRuns)
    {
        if (!Box.Intersect(Earlier)) continue;
        if (Earlier.Max.X <= Run.Min.X) Box.Min.X = FMath::Max(Box.Min.X, Earlier.Max.X);
        else if (Earlier.Min.X >= Run.Max.X) Box.Max.X = FMath::Min(Box.Max.X, Earlier.Min.X);
        else if (Earlier.Max.Y <= Run.Min.Y) Box.Min.Y = FMath::Max(Box.Min.Y, Earlier.Max.Y);
        else if (Earlier.Min.Y >= Run.Max.Y) Box.Max.Y = FMath::Min(Box.Max.Y, Earlier.Min.Y);
        else return false;
    }
    return true;
}
}
