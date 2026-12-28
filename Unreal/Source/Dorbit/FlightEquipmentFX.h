#pragma once

#include "FlightJetBatch.h"

class AFlightSector;
namespace DorbitFlight { struct EncounterView; struct RocketWeapons; }

// Presentation for the local hull. No simulated collisions, hit rolls or
// damage events belong to these components.
class FFlightEquipmentFX
{
public:
    void Update(AFlightSector& Sector, UStaticMeshComponent& Hull, const DorbitFlight::EncounterView& View,
        const DorbitFlight::RocketWeapons* LocalRack, FVector Eye, float Seconds, bool bReduceMotion);
    void Clear();

private:
    TWeakObjectPtr<UInstancedStaticMeshComponent> Metal, Lights;
    TArray<FTransform> Parts;
    TArray<float> Heat;
    FFlightJetBatch Glows;
    float Sweep = 0.f, FlightTime = 0.f;
    uint32 Issued = 0, Count = 0, Target = 0, Encounter = 0, PilotLife = 0;

    void Part(const FQuat& Facing, FVector Position, FVector Size, float Temperature = 0.f);
    void Repair(const UStaticMeshComponent& Hull, uint32 Tools, float Time);
    void Rocket(FVector Position, FVector End, uint32 Index, uint32 Total, float Age, bool bReduceMotion);
};
