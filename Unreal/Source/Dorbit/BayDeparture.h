#pragma once

#include "CoreMinimal.h"

// Local presentation only. The released ship remains at its authoritative
// launch berth. Coordinates are station-relative, transformed from the
// Dorbit bay departure at 8f50b76e to Unreal's centimetres and axes.
struct FBayDeparture
{
    static constexpr double Cut = 2.1, Duration = 4.25;
    double Age = Duration;
    bool bWaitForPadRelease = false;
    FVector Berth = FVector::ZeroVector, Eye = FVector::ZeroVector;
    FRotator Rotation = FRotator::ZeroRotator;
    float Fov = 65.f;

    bool Active() const { return Age < Duration; }
    void Stop() { Age = Duration; }

    struct FPose
    {
        FVector Point;
        FRotator Orientation;
        float Power;
    };

    // Reserve room above the standard hotbar for the low rear pods.
    // Match the final camera to the chase view, including on a skip.
    static double Setback(uint32 Model)
    {
        switch (Model)
        {
        case 5: return 160.; // Farreach
        case 6: return 200.; // Breakline
        case 7: return 160.; // Parallax
        case 9: return 265.; // Havenframe
        default: return 0.;
        }
    }

    FPose Pose(FVector Station, double Lift, uint32 Model)
    {
        const auto Ease = [this](double A, double B) { return FMath::SmoothStep(A, B, Age); };
        const FVector Pad = Station + FVector(-80., -1200., -600. + Lift);
        const FVector Exit = Station + FVector(1600., 900., -300.);
        const FVector Release(1000., 1500., 400.);
        const float Power = float(.12 + .8 * Ease(.12, .85) * (1. - Ease(Cut, Duration)));
        if (Age < Cut)
        {
            const double Up = Ease(.1, 1.2), Bank = Ease(.57, Cut);
            const double Run = FMath::Clamp((Age - .45) / (Cut - .45), 0., 1.);
            const double Pan = FMath::SmoothStep(0., 1., Run);
            FVector Point = FMath::Lerp(Pad, Exit, Run * Run);
            Point.Z = FMath::Lerp(Pad.Z, Exit.Z, Up) + 175. * Ease(.78, 1.25) * (1. - Ease(1.48, Cut));
            Eye = Station + FMath::Lerp(FVector(-860., -880., -418.), FVector(120., 0., -465.), Run * Run);
            Eye.Y -= 880. * Run * Run * (1. - Run);
            Eye.Z += (Lift - 70.) * (1. - Up);
            Eye.X -= FMath::Max(0., Lift - 70.) * 3.2 * (1. - Up);
            Rotation = (Point + FVector(0., 0., 70.) - Eye).Rotation();
            Fov = float(52. + 10. * Pan);
            return {Point, FRotator(Release.Rotation().Pitch * Up, Release.Rotation().Yaw * Bank, 18. * Bank), Power};
        }

        // Match the Bezier tangent and speed to the outer half turn. The
        // bend clears the full multiplayer row, including a neighbouring wing.
        constexpr double Leg = 1.3, Coast = Duration - Cut - Leg, Radius = 950.;
        const FVector Turn = Berth + FVector(0., Radius, 0.);
        // The second berth column takes the turn over the roof of the
        // neighbouring service building. Descend as we turn away from it.
        constexpr double RoofLift = 800.;
        const FVector Entry = Turn + FVector(0., Radius, RoofLift);
        FVector Point, Forward;
        if (Age < Cut + Leg)
        {
            const double U = (Age - Cut) / Leg, V = 1. - U;
            const FVector A = Exit + Release, B = Entry + FVector(2100., 0., 0.);
            Point = Exit*(V*V*V) + A*(3.*V*V*U) + B*(3.*V*U*U) + Entry*(U*U*U);
            Forward = ((A-Exit)*(V*V) + (B-A)*(2.*V*U) + (Entry-B)*(U*U)).GetSafeNormal();
        }
        else
        {
            const double U = (Age - Cut - Leg) / Coast;
            const double Arc = UE_DOUBLE_PI * FMath::SmoothStep(0.,1.,U) +
                (6300. / Leg / Radius) * Coast * U * (1.-U) * (1.-U);
            const double Down = U*U*U*(10. + U*(6.*U-15.));
            Point = Turn + FVector(-Radius*FMath::Sin(Arc), Radius*FMath::Cos(Arc), RoofLift*(1.-Down));
            // Divide both derivatives by (1-U) for the limiting tangent
            // at rest. The vertical speed eases to zero at both ends.
            const double Run = Radius*6.*UE_DOUBLE_PI*U + 6300./Leg*Coast*(1.-3.*U);
            Forward = FVector(-Run*FMath::Cos(Arc), -Run*FMath::Sin(Arc),
                -30.*RoofLift*U*U*(1.-U)).GetSafeNormal();
        }
        const double T = (Age - Cut) / (Duration - Cut);
        const double Pan = FMath::SmoothStep(0., 1., T);
        auto Facing = Forward.Rotation();
        Facing.Roll = FMath::Lerp(18., -23., FMath::SmoothStep(.16,.72,T)) * (1.-FMath::SmoothStep(.75,1.,T));
        const FRotator Chase(FMath::RadiansToDegrees(-.12), 0., 0.);
        Eye = Point + FMath::Lerp(FVector(-1700.,200.,450.),
            FVector(0.,-479.,252.) - Chase.Vector() * (1060. + Setback(Model)), Pan);
        const auto PanTo = (Point + Forward*95. + FVector(0.,0.,65.) - Eye).Rotation();
        Rotation = FQuat::Slerp(PanTo.Quaternion(), Chase.Quaternion(), FMath::SmoothStep(.5,1.,T)).Rotator();
        Fov = float(55. + 10. * Pan);
        return {Point, Facing, Power};
    }
};
