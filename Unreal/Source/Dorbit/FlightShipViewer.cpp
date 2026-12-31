#include "FlightPilot.h"
#include "HangarBay.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "Misc/App.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"

// Each hull shares one atlas across its surface slots. Request the full paint,
// normal and ORM together on spawn, for flight and the scene capture. Let the
// streamer recycle the previous model after a switch, even when browsing fast.
static void RequestHullPaint(UStaticMesh* Mesh)
{
    if (!Mesh || !FApp::CanEverRender()) return;
    if (auto* Surface=Mesh->GetMaterial(0))
        Surface->SetForceMipLevelsToBeResident(false,false,4.f);
}

UStaticMesh* AFlightPilot::LoadHull(uint32 Model)
{
    if (!ensure(Model < DorbitFlight::ShipCatalog.size())) return nullptr;
    const FString Name = UTF8_TO_TCHAR(DorbitFlight::ShipCatalog[Model].name);
    auto* Mesh=LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Trial/%s.%s"), *Name, *Name));
    RequestHullPaint(Mesh);
    return Mesh;
}

void AFlightPilot::UpdateShipViewer(APlayerController& PC)
{
    const int Page = ConsolePage();
    const auto Area = Station::viewport(Page);
    const bool Yard = Page == int(EServicePanel::Shipyard);
    const bool Overview = Page == Station::Overview;
    const uint32 Model = Yard ? ShipIndex : Combat.View.yard.active;
    if (!Area.w || !FApp::CanEverRender())
    {
        FHangarBay::Clear(*this);
        for (const auto& Light : ViewerLights) Light->DestroyComponent();
        ViewerLights.Reset();
        if (ViewerCamera) ViewerCamera->DestroyComponent();
        if (ViewerHull) ViewerHull->DestroyComponent();
        ViewerHull = nullptr;
        ViewerCamera = nullptr;
        ViewerImage = nullptr;
        ViewerPaint = nullptr;
        bTurningHull = false;
        return;
    }
    const bool bNew = !ViewerCamera || ViewerModel != Model || ViewerPage != Page;
    if (!ViewerCamera)
    {
        // The real ship keeps its fitting, visibility, camera and collision.
        // This temporary component is visible only to scene captures.
        ViewerHull = NewObject<UStaticMeshComponent>(this);
        ViewerHull->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        ViewerHull->SetCastShadow(false);
        ViewerHull->SetVisibleInSceneCaptureOnly(true);
        ViewerHull->SetCanEverAffectNavigation(false);
        ViewerHull->SetLightingChannels(true,false,true);
        ViewerHull->RegisterComponent();
        // Keep the hangar key, fill and warm rim local to the preview hull.
        // Channel 2 excludes the playable ship and the rest of the sector.
        for (int I=0;I<3;++I)
        {
            auto* Light=NewObject<UPointLightComponent>(this);
            Light->SetLightingChannels(false,false,true);
            Light->SetCastShadows(false);
            Light->SetIntensityUnits(ELightUnits::Candelas);
            Light->SetLightColor(I==2 ? FLinearColor(1.f,.78f,.55f) : FLinearColor(.86f,.93f,1.f));
            Light->RegisterComponent();
            ViewerLights.Add(Light);
        }
        ViewerImage = NewObject<UTextureRenderTarget2D>(this);
        ViewerImage->RenderTargetFormat = RTF_RGBA16f;
        ViewerImage->ClearColor = FLinearColor(0,0,0,1);
        ViewerImage->InitAutoFormat(1200,820);
        ViewerCamera = NewObject<USceneCaptureComponent2D>(this);
        ViewerCamera->bCaptureEveryFrame = false;
        ViewerCamera->bCaptureOnMovement = false;
        ViewerCamera->CaptureSource = SCS_SceneColorHDR;
        ViewerCamera->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
        ViewerCamera->ShowOnlyComponent(ViewerHull);
        ViewerCamera->TextureTarget = ViewerImage;
        ViewerCamera->FOVAngle = 36.f;
        ViewerCamera->ShowFlags.SetAtmosphere(false);
        ViewerCamera->ShowFlags.SetFog(false);
        ViewerCamera->ShowFlags.SetMotionBlur(false);
        ViewerCamera->RegisterComponent();
    }
    const double Now = Console.now;
    const auto ResetView = [&]()
    {
        ViewerYaw = Overview ? 86. : Yard ? 143. : 140.;
        ViewerPitch = Overview ? -13. : Yard ? -31. : FHangarBay::RestPitch(Model);
        ViewerZoom = 1.;
        Console.zoom = {1.,1.,Now};
        bTurningHull = false;
    };
    if (bNew)
    {
        ViewerModel = Model;
        ViewerPage = Page;
        ViewerHull->SetStaticMesh(LoadHull(Model));
        ViewerPaint=nullptr;
        if (auto* Surface=ViewerHull->GetMaterial(0))
        {
            TArray<UTexture*> Maps;
            Surface->GetUsedTextures(Maps);
            for (auto* Item : Maps)
                if (Item && Item->GetName().EndsWith(TEXT("-albedo"))) ViewerPaint=Cast<UTexture2D>(Item);
        }
        // A newly streamed proxy can miss the first deferred capture. Warm
        // stationary views too, including reduced motion and fixed-time stills.
        ViewerWarmUntil = Now+.65;
        ViewerRefreshPaint = FApp::GetCurrentTime()+2.;
        ResetView();
        Console.hold = Now;
    }
    // The streamer tracks the game camera, not the isolated capture 5 km
    // above it. Renew only the displayed hull, including stationary previews.
    if (FApp::GetCurrentTime()>=ViewerRefreshPaint)
    {
        RequestHullPaint(ViewerHull->GetStaticMesh());
        ViewerRefreshPaint = FApp::GetCurrentTime()+2.;
    }
    const double Delta = GetWorld()->GetDeltaSeconds();
    if (Yard && (PC.WasInputKeyJustPressed(EKeys::End) || Menu.Pad.Tap(DorbitFlight::Gamepad::Y)))
        ResetView();
    if (ViewerZoom != ViewerPose.Z && !bNew && Now-Console.zoom.since >= .20)
        Console.zoom = {ViewerZoom,ViewerZoom,Now-1.};

    int32 W = 0, H = 0;
    PC.GetViewportSize(W,H);
    const double Unit = FMath::Min(W / 1920.,H / 1080.);
    FVector2D Mouse;
    if (Console.shot < 0 && !Menu.Pad.bActive && Unit > 0. && PC.GetMousePosition(Mouse.X,Mouse.Y))
    {
        Mouse /= Unit;
        if (Area.contains(Mouse.X,Mouse.Y) && Console.hover < 0)
        {
            const int Wheel = int(PC.WasInputKeyJustPressed(EKeys::MouseScrollUp)) -
                int(PC.WasInputKeyJustPressed(EKeys::MouseScrollDown));
            if (Wheel)
            {
                Console.hold = Now+5.;
                Console.zoom.set(FMath::Clamp(Console.zoom.target+.15*Wheel,.65,2.1),Now,.2,Menu.bReducedMotion);
            }
            if (PC.WasInputKeyJustPressed(EKeys::LeftMouseButton))
            {
                Console.hold = Now+5.;
                if (Now-Console.lastClick < .32 && FVector2D::Distance(Mouse,ViewerPointer)<8.) ResetView();
                Console.lastClick = Now;
                bTurningHull = true;
                ViewerPointer = Mouse;
            }
        }
        if (bTurningHull && PC.IsInputKeyDown(EKeys::LeftMouseButton))
        {
            Console.hold = Now+5.;
            ViewerYaw -= (Mouse.X-ViewerPointer.X)*.55;
            ViewerPitch += (Mouse.Y-ViewerPointer.Y)*.4;
            ViewerPointer = Mouse;
        }
        else bTurningHull = false;
    }
    else bTurningHull = false;
    ViewerZoom = Console.zoom.at(Now,.20,Menu.bReducedMotion);
    if (!Menu.bReducedMotion && Console.shot < 0 && Now > Console.hold && !bTurningHull)
        ViewerYaw += FMath::RadiansToDegrees(Overview || Yard ? Delta*.09 :
            .12*(FMath::Sin(Now*.46)-FMath::Sin((Now-Delta)*.46)));
    ViewerYaw = FMath::Fmod(ViewerYaw,360.);
    ViewerPitch = FMath::Clamp(ViewerPitch,-80.,Overview || Yard ? 80. : -6.);
    // The hoist and desk lights continue during the pause after a drag.
    if (Hangar && Hangar->NeedsUpdate(*this)) ViewerWarmUntil = FMath::Max(ViewerWarmUntil,Now);
    ViewerZoom = FMath::Clamp(ViewerZoom,.65,2.1);
    const FVector Pose(ViewerYaw,ViewerPitch,ViewerZoom);
    const UStaticMesh* Mesh = ViewerHull->GetStaticMesh();
    // A reduced-motion view may have stopped capturing before the atlas
    // finished streaming. Refresh on a mip change without waiting for I/O.
    const int32 Mips=ViewerPaint ? ViewerPaint->GetNumResidentMips() : 0;
    if (!Mesh || (Now>ViewerWarmUntil && !bNew && Pose.Equals(ViewerPose) && Mips==ViewerPaintMips)) return;
    ViewerPaintMips=Mips;
    ViewerPose = Pose;
    if (FHangarBay::Show(*this)) return;
    const auto Bounds = Mesh->GetBounds();
    const FVector Centre(0.,0.,500000.);
    ViewerHull->SetWorldLocation(Centre - Bounds.Origin);
    const FRotator Facing(ViewerPitch,ViewerYaw,0.);
    const FVector Axes[]={{-2.,-1.6,2.4},{1.,2.,.4},{.6,1.5,2.}};
    const double Lux[]={15.,6.,8.};
    for (int I=0;I<ViewerLights.Num();++I)
    {
        const FVector Offset=FRotator(0,ViewerYaw,0).RotateVector(Axes[I])*Bounds.SphereRadius;
        auto& Light=ViewerLights[I];
        Light->SetWorldLocation(Centre+Offset);
        Light->SetSourceRadius(.62*Bounds.SphereRadius);
        Light->SetSpecularScale(.36f);
        Light->SetAttenuationRadius(6.*Bounds.SphereRadius);
        Light->SetIntensity((Yard ? .68 : 1.)*Lux[I]*Offset.SizeSquared()/10000.);
    }
    const double Range = (Overview ? 5.38 : Yard ? 3.89 : 3.80) * Bounds.SphereRadius / ViewerZoom;
    ViewerCamera->SetWorldLocationAndRotation(Centre - Facing.Vector()*Range,Facing);
    ViewerCamera->CaptureSceneDeferred();
}
