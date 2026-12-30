#pragma once

#include "CoreMinimal.h"
#include "Components/InstancedStaticMeshComponent.h"

// Camera-facing engine planes. Keep the staging arrays between frames and
// submit one transform/colour update for all the nozzles in a group.
struct FFlightJetBatch
{
    FVector Camera = FVector::ZeroVector;

    void Reset()
    {
        Poses.Reset();
        Colours.Reset();
    }

    bool IsEmpty() const { return Poses.IsEmpty(); }

    // Keep the hostile ribbon on the flight line and its hot head facing
    // the camera. Negative red selects the bolt profiles in M_AlienDrive.
    void Bolt(FVector Source, FVector Tip, float Fade)
    {
        const FVector View = Camera - Tip;
        const double Width = FMath::Clamp(.033 * View.Size(), 85., 255.);
        const FVector Delta = (Tip - Source).GetClampedToMaxSize(11000.);
        if (Delta.SizeSquared() > 1.)
        {
            Poses.Emplace(FRotationMatrix::MakeFromXZ(Delta, View).ToQuat(),
                Tip - Delta*.5, FVector(Delta.Size()*.01, Width*.01, 1.));
            Colours.Append({-1.f, Fade, 0.f});
        }
        Poses.Emplace(FRotationMatrix::MakeFromZ(View).ToQuat(), Tip, FVector(Width*.012));
        Colours.Append({-1.f, Fade, 1.f});
    }

    void Append(const FVector& Origin, const FVector& Axis, double Radius, double Length, const FLinearColor& Light)
    {
        const FVector Eye = (Camera - Origin).GetSafeNormal();
        if (Eye.IsNearlyZero()) return;
        const FVector Projected = FVector::VectorPlaneProject(Axis, Eye);
        const FVector Along = Projected.IsNearlyZero() ? (FMath::Abs(Eye.Z) < .94 ?
            FVector::UpVector : FVector::RightVector) : Projected;
        // Keep an end-on hot nozzle round and prevent distant jets from
        // flickering below the temporal reconstruction footprint.
        const double Width = FMath::Max(3.2 * Radius, .0034 * FVector::Dist(Camera, Origin));
        const double Span = Width + Projected.Size() * Length;
        Poses.Emplace(FRotationMatrix::MakeFromZX(Eye, Along).ToQuat(),
            Origin + Axis * (.5 * Length), FVector(Span * .01, Width * .01, 1.));
        Colours.Append({Light.R, Light.G, Light.B});
    }

    // Two opposed plumes make a continuous link. Keep their long axis
    // in world space so the endpoints stay pinned at oblique view angles.
    void Connect(FVector A, FVector B, double Width, FLinearColor Light)
    {
        const FVector Centre = (A + B) * .5;
        const FVector Delta = B - A;
        const FVector Size(Delta.Size() * .01, Width * .01, 1.);
        if (Size.X < .01) return;
        for (double Sign : {-1., 1.})
        {
            Poses.Emplace(FRotationMatrix::MakeFromXZ(Delta * Sign, Camera - Centre).ToQuat(), Centre, Size);
            Colours.Append({Light.R, Light.G, Light.B});
        }
    }

    void Flush(UInstancedStaticMeshComponent& Batch) const
    {
        const int32 Count = Poses.Num();
        if (Count != Batch.GetInstanceCount())
        {
            Batch.ClearInstances();
            if (Count) Batch.AddInstances(Poses, false, true, false);
        }
        else if (Count) Batch.BatchUpdateInstancesTransforms(0, Poses, true, false, true);
        if (Count) Batch.SetCustomData(0, Count - 1, Colours, true);
    }

private:
    TArray<FTransform> Poses;
    TArray<float> Colours;
};
