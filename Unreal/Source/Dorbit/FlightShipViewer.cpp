#include "FlightPilot.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GameFramework/PlayerController.h"
#include "Misc/App.h"

void AFlightPilot::UpdateShipViewer(APlayerController& PC)
{
    if (!bStation || Panel != EServicePanel::Shipyard || bHideHUD || Menu.bOpen || MainMenu.Visible() ||
        Trade.open || Chart.bOpen || bSaveError || !FApp::CanEverRender())
    {
        if (ViewerCamera) ViewerCamera->DestroyComponent();
        if (ViewerHull) ViewerHull->DestroyComponent();
        ViewerHull = nullptr;
        ViewerCamera = nullptr;
        ViewerImage = nullptr;
        bTurningHull = false;
        return;
    }
    const bool bNew = !ViewerCamera || ViewerModel != ShipIndex;
    if (!ViewerCamera)
    {
        // The real ship keeps its fitting, visibility, camera and collision.
        // This temporary component is visible only to scene captures.
        ViewerHull = NewObject<UStaticMeshComponent>(this);
        ViewerHull->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        ViewerHull->SetCastShadow(false);
        ViewerHull->SetVisibleInSceneCaptureOnly(true);
        ViewerHull->SetCanEverAffectNavigation(false);
        ViewerHull->RegisterComponent();
        ViewerImage = NewObject<UTextureRenderTarget2D>(this);
        ViewerImage->RenderTargetFormat = RTF_RGBA8_SRGB;
        ViewerImage->ClearColor = FLinearColor(.008f,.025f,.045f);
        ViewerImage->InitAutoFormat(1140,600);
        ViewerCamera = NewObject<USceneCaptureComponent2D>(this);
        ViewerCamera->bCaptureEveryFrame = false;
        ViewerCamera->bCaptureOnMovement = false;
        ViewerCamera->CaptureSource = SCS_FinalColorLDR;
        ViewerCamera->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
        ViewerCamera->ShowOnlyComponent(ViewerHull);
        ViewerCamera->TextureTarget = ViewerImage;
        ViewerCamera->FOVAngle = 36.f;
        ViewerCamera->RegisterComponent();
    }
    if (bNew)
    {
        ViewerModel = ShipIndex;
        ViewerHull->SetStaticMesh(LoadHull(ShipIndex));
        ViewerYaw = 36.;
        ViewerPitch = -19.;
        ViewerZoom = 1.;
        bTurningHull = false;
    }

    int32 W = 0, H = 0;
    PC.GetViewportSize(W,H);
    const double Unit = FMath::Min(W / 1920.,H / 1080.);
    FVector2D Mouse;
    if (!Menu.Pad.bActive && Unit > 0. && PC.GetMousePosition(Mouse.X,Mouse.Y))
    {
        Mouse /= Unit;
        const bool bInside = Mouse.X >= 54. && Mouse.X < 624. && Mouse.Y >= 472. && Mouse.Y < 772.;
        if (bInside)
        {
            if (PC.WasInputKeyJustPressed(EKeys::MouseScrollUp)) ViewerZoom += .15;
            if (PC.WasInputKeyJustPressed(EKeys::MouseScrollDown)) ViewerZoom -= .15;
            if (PC.WasInputKeyJustPressed(EKeys::LeftMouseButton))
            {
                bTurningHull = true;
                ViewerPointer = Mouse;
            }
        }
        if (bTurningHull && PC.IsInputKeyDown(EKeys::LeftMouseButton))
        {
            ViewerYaw -= (Mouse.X-ViewerPointer.X)*.55;
            ViewerPitch += (Mouse.Y-ViewerPointer.Y)*.4;
            ViewerPointer = Mouse;
        }
        else bTurningHull = false;
    }
    else bTurningHull = false;
    ViewerYaw = FMath::Fmod(ViewerYaw,360.);
    ViewerPitch = FMath::Clamp(ViewerPitch,-80.,80.);
    ViewerZoom = FMath::Clamp(ViewerZoom,.65,2.1);
    const FVector Pose(ViewerYaw,ViewerPitch,ViewerZoom);
    const UStaticMesh* Mesh = ViewerHull->GetStaticMesh();
    if (!Mesh || (!bNew && Pose.Equals(ViewerPose))) return;
    ViewerPose = Pose;
    const auto Bounds = Mesh->GetBounds();
    const FVector Centre(0.,0.,500000.);
    ViewerHull->SetWorldLocation(Centre - Bounds.Origin);
    const FRotator Facing(ViewerPitch,ViewerYaw,0.);
    const double Range = 6.7 * Bounds.SphereRadius / ViewerZoom;
    ViewerCamera->SetWorldLocationAndRotation(Centre - Facing.Vector()*Range,Facing);
    ViewerCamera->CaptureSceneDeferred();
}
