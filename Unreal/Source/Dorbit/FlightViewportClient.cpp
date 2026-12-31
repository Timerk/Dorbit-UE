#include "FlightViewportClient.h"

#include "FlightPilot.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SceneCaptureComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "SceneInterface.h"
#include "UnrealClient.h"

bool AFlightHUD::ShowsConsole(const AFlightPilot& P) const
{
    return !P.DepartureShot.Active() && (P.Menu.bOpen || P.MainMenu.Visible() || P.Trade.open ||
        (P.bStation && !P.bHideHUD) || P.FirstFlight.InConsole());
}

bool AFlightHUD::CoversFlight(const AFlightPilot& P) const
{
    // Match AHUD::PostRender and DrawHUD. DrawConsole starts with a full-canvas
    // opaque field, including the margins outside the 16:9 layout.
    return bShowHUD && !bShowDebugInfo && LabelFont && !P.bHideHUD && ShowsConsole(P) &&
        GetWorld()->GetTimeSeconds()-P.Console.launch>=.95;
}

void UFlightViewportClient::Draw(FViewport* InViewport, FCanvas* SceneCanvas)
{
    UWorld* SceneWorld=GetWorld();
    UGameInstance* Game=GetGameInstance();
    auto* PC=SceneWorld && Game ? Game->GetFirstLocalPlayerController(SceneWorld) : nullptr;
    auto* Pilot=PC ? Cast<AFlightPilot>(PC->GetPawn()) : nullptr;
    auto* HUD=PC ? Cast<AFlightHUD>(PC->GetHUD()) : nullptr;
    const bool Covered=Pilot && HUD && SceneWorld->Scene && !SceneWorld->bIsTearingDown &&
        !bDisableWorldRendering && Game->GetNumLocalPlayers()==1 && !GEngine->IsStereoscopic3D(InViewport) &&
        InViewport->GetSizeXY().GetMin()>0 && HUD->CoversFlight(*Pilot);

    if (bCovered && !Covered && PC && PC->PlayerCameraManager)
        PC->PlayerCameraManager->SetGameCameraCutThisFrame();
    bCovered=Covered;
    if (!Covered)
    {
        Super::Draw(InViewport,SceneCanvas);
        return;
    }

    // Skipping BeginRenderingViewFamily also skips its deferred captures.
    // Submit the queued previews once, after the last component updates.
    SceneWorld->SendAllEndOfFrameUpdates();
    SceneWorld->Scene->IncrementFrameNumber();
    USceneCaptureComponent::UpdateDeferredCaptures(SceneWorld->Scene);

    // Keep view creation, the audio listener, streaming origins and the HUD.
    // This bit is scoped to one draw, so travel or disconnect cannot inherit it.
    bDisableWorldRendering=true;
    Super::Draw(InViewport,SceneCanvas);
    bDisableWorldRendering=false;
}
