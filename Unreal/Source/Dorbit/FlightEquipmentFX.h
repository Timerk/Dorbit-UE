#pragma once

#include "Encounter.h"
#include "FlightJetBatch.h"

class AFlightSector;

// Presentation for the local hull. No simulated collisions, hit rolls or
// damage events belong to these components.
class FFlightEquipmentFX
{
public:
    void Update(AFlightSector& Sector, UStaticMeshComponent& Hull, const DorbitFlight::EncounterView& View,
        FVector Eye, float Seconds, bool bReduceMotion, uint32 OwnerId, uint32 MapId);
    void Clear();
    bool HasWake() const { return !Puffs.IsEmpty(); }
    TOptional<FVector> CaptionPosition;

private:
    TWeakObjectPtr<UInstancedStaticMeshComponent> Metal, Lights, Vapour;
    struct FPuff
    {
        FVector Origin;
        float Age, Spin;
    };
    TArray<FPuff> Puffs;
    TArray<FTransform> Clouds;
    TArray<float> Opacity;
    uint32 LastPilot = 0, LastLife = 0, LastMap = 0;
    struct FTrail
    {
        uint32 Launch, Target, Life, Index;
        FVector Origin;
        float Age;
    };
    TArray<FTrail, TInlineAllocator<20>> Trails;
    void Emit(const FTrail& Tip);
    void DrawWake(AActor& Pilot, FVector Eye);
    TArray<FTransform> Parts;
    TArray<float> Heat;
    FFlightJetBatch Glows;
    float Sweep = 0.f;

    friend class FFlightEquipmentFXTest;
    struct FRocketMotion
    {
        using FRack = decltype(DorbitFlight::EncounterView::projectiles);
        FRack Previous{}, Latest{};
        uint32 Owner = 0, Life = 0, Map = 0, Tick = 0, Steps = 0;
        float Blend = 1.f;

        void Reset() { Owner = Steps = 0; }
        void Advance(const DorbitFlight::EncounterView& View, uint32 OwnerId, uint32 MapId, float Seconds);
        FVector Sample(const DorbitFlight::RocketView& Shot, float& AgeTicks) const;
    } Motion;

    void Part(const FQuat& Facing, FVector Position, FVector Size, float Temperature = 0.f);
    void Repair(const UStaticMeshComponent& Hull, uint32 Tools, float Time);
    void Rocket(FVector Position, FVector End, uint32 Index, uint32 Total, float Age, bool bReduceMotion);
};
