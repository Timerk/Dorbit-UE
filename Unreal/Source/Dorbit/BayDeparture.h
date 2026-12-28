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

    FPose Pose(FVector Station, double Lift)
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
        const FVector Entry = Turn + FVector(0., Radius, 0.);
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
            Point = Turn + Radius * FVector(-FMath::Sin(Arc), FMath::Cos(Arc), 0.);
            Forward = FVector(-FMath::Cos(Arc), -FMath::Sin(Arc), 0.);
        }
        const double T = (Age - Cut) / (Duration - Cut);
        const double Pan = FMath::SmoothStep(0., 1., T);
        auto Facing = Forward.Rotation();
        Facing.Roll = FMath::Lerp(18., -23., FMath::SmoothStep(.16,.72,T)) * (1.-FMath::SmoothStep(.75,1.,T));
        const FRotator Chase(FMath::RadiansToDegrees(-.12), 0., 0.);
        Eye = Point + FMath::Lerp(FVector(-1700.,200.,450.), FVector(0.,-479.,252.) - Chase.Vector() * 1060., Pan);
        const auto PanTo = (Point + Forward*95. + FVector(0.,0.,65.) - Eye).Rotation();
        Rotation = FQuat::Slerp(PanTo.Quaternion(), Chase.Quaternion(), FMath::SmoothStep(.5,1.,T)).Rotator();
        Fov = float(55. + 10. * Pan);
        return {Point, Facing, Power};
    }
};
