#pragma once

#include "CoreMinimal.h"
#include "Engine/GameViewportClient.h"
#include "FlightViewportClient.generated.h"

UCLASS()
class DORBIT_API UFlightViewportClient : public UGameViewportClient
{
    GENERATED_BODY()

public:
    virtual void Draw(FViewport* InViewport, FCanvas* SceneCanvas) override;
#if WITH_EDITOR
    bool SkippedLastView() const { return bCovered; }
#endif

private:
    bool bCovered = false;
};
