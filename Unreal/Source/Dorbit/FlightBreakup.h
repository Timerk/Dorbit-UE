#pragma once

#include "CoreMinimal.h"
#include "MapOneContacts.h"

class UInstancedStaticMeshComponent;

namespace FlightBreakup
{
constexpr int32 Capacity = 4;
constexpr int32 TrailLimit = 48;
constexpr int32 Streaks = 40;
constexpr int32 Cinders = 40;
static_assert(Streaks + Cinders <= 80);

inline float LightPower(float Time, bool bBoss, bool bHeavy, int32 Quality, bool bReduced)
{
    if (Time < 0.f || Time >= .52f || bReduced || Quality == 0) return 0.f;
    const float Peak = bBoss ? 44.f : bHeavy ? 30.f : 19.f;
    return Peak * (Quality == 1 ? .45f : 1.f) * FMath::Exp(-8.f*Time) * (1.f-FMath::SmoothStep(.32f,.52f,Time));
}

struct FBlast
{
    uint32 Id = 0;
    int32 Seed = 0;
    float Age = 0.f;
    FTransform Pose = FTransform::Identity;
    FVector Extent = FVector::ZeroVector;
    double Span = 0.;
    bool bHeavy = false, bBoss = false;

    float Delay() const { return bBoss ? .64f : 0.f; }
    float Duration() const { return bBoss ? 4.65f : bHeavy ? 3.45f : 2.4f; }
    double Diameter() const { return Span * (bBoss ? 1.94 : bHeavy ? 1.78 : 1.64); }
    double VisibleDiameter(double Range) const
    {
        // A bounded angular floor preserves small kills over bright planets.
        const double Floor = bHeavy ? .15 : .108;
        return FMath::Max(Diameter(), FMath::Min(Range, 31000.) * Floor);
    }
};

// The slot index also owns its temporary wreck. Prefer an expired slot,
// then the oldest non-boss so a wave of drone kills can't erase the flagship.
struct FPool
{
    FBlast Slots[Capacity];

    int32 Start(uint32 Id, DorbitFlight::Species Kind, const FTransform& Pose, FVector HalfSize, int32 Seed)
    {
        int32 Index = 0;
        for (int32 I = 0; I < Capacity; ++I)
        {
            const auto& A = Slots[I];
            const auto& B = Slots[Index];
            if (!A.Id) { Index = I; break; }
            if (A.bBoss != B.bBoss ? !A.bBoss : A.Age > B.Age) Index = I;
        }
        auto& Blast = Slots[Index];
        Blast = {};
        Blast.Id = Id;
        Blast.Seed = Seed;
        Blast.Pose = Pose;
        Blast.Extent = HalfSize * Pose.GetScale3D().GetAbs();
        Blast.Span = 2. * Blast.Extent.GetMax();
        using S = DorbitFlight::Species;
        Blast.bBoss = Kind == S::Harbinger || Kind == S::Overlord || Kind == S::Custodian ||
            Kind == S::Mothership || Kind == S::Siegebreaker || Kind == S::Ascendant;
        Blast.bHeavy = Blast.bBoss || Kind == S::Heavy || Blast.Span > 1100.;
        return Index;
    }

    void Advance(float Delta)
    {
        for (auto& Blast : Slots)
            if (Blast.Id && (Blast.Age += Delta) >= Blast.Duration()) Blast = {};
    }

    void Reset() { for (auto& Blast : Slots) Blast = {}; }
};

struct FLeak
{
    uint32 Id, Life;
    FVector Position, Velocity;
    float Start, Size;
    int32 Seed;
};

struct FBatch
{
    TArray<FTransform> Poses;
    TArray<float> Data;
    void Flush(UInstancedStaticMeshComponent& Mesh);
};
}
