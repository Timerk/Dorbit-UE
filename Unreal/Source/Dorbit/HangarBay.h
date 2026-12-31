#pragma once

#include "CoreMinimal.h"

class AFlightPilot;
class UInstancedStaticMeshComponent;
class USpotLightComponent;

// Components are registered on the local pilot. The capture and this list
// are torn down together before another page can reuse the preview.
struct FHangarBay
{
    static double RestPitch(uint32 Model);
    bool NeedsUpdate(const AFlightPilot& Pilot) const;
    static bool Show(AFlightPilot& Pilot);
    static void Clear(AFlightPilot& Pilot);

private:
    TArray<TWeakObjectPtr<UInstancedStaticMeshComponent>> Parts;
    TWeakObjectPtr<USpotLightComponent> Key;
    TWeakObjectPtr<UInstancedStaticMeshComponent> Hoist;
    TWeakObjectPtr<UInstancedStaticMeshComponent> Screens;
    uint32 Model = 0;
    bool bLow = false;
    bool bFrozen = false;
    void Build(AFlightPilot& Pilot);
};
