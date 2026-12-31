#include "StationPage.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/StrongObjectPtr.h"
#include "TextureResource.h"

// A single orthographic contact sheet for every card and its enlarged view.
// Keep the result with this HUD. Retire the capture rig after streaming settles.
struct FStationSubjects
{
    TStrongObjectPtr<UMaterialInstanceDynamic> Material;
    TWeakObjectPtr<UTextureRenderTarget2D> Image;
    TWeakObjectPtr<USceneCaptureComponent2D> Camera;
    TArray<TWeakObjectPtr<UActorComponent>> Rig;
    uint64 Frame=0;
    int Warmup=0;

    explicit FStationSubjects(AFlightHUD& Owner)
    {
        auto* Sheet=NewObject<UTextureRenderTarget2D>(&Owner);
        Image=Sheet;
        Sheet->RenderTargetFormat=RTF_RGBA16f;
        Sheet->ClearColor=FLinearColor(0,0,0,1);
        Sheet->InitAutoFormat(1792,1792);
        Material.Reset(UMaterialInstanceDynamic::Create(LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/Trial/M_ConsoleShip.M_ConsoleShip")),&Owner));
        if (!Material) return;
        Material->SetTextureParameterValue(TEXT("Capture"),Sheet);
        // HUD actors are hidden in the scene. The visible pawn owns the
        // temporary rig, just as it owns the hangar capture components.
        APawn* Host=Owner.GetOwningPawn();
        if (!Host) return;
        const FVector Centre(0.,0.,700000.);
        const FRotator Facing(-24.,137.,0.);
        auto* View=NewObject<USceneCaptureComponent2D>(Host);
        Camera=View;
        Rig.Add(View);
        View->bCaptureEveryFrame=false;
        View->bCaptureOnMovement=false;
        View->CaptureSource=SCS_SceneColorHDR;
        View->PrimitiveRenderMode=ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
        View->ProjectionType=ECameraProjectionMode::Orthographic;
        View->OrthoWidth=4000;
        View->bAutoCalculateOrthoPlanes=false;
        View->TextureTarget=Sheet;
        View->ShowFlags.SetAtmosphere(false);
        View->ShowFlags.SetFog(false);
        View->ShowFlags.SetMotionBlur(false);
        View->RegisterComponent();
        View->SetWorldLocationAndRotation(Centre-Facing.Vector()*4500.,Facing);
        using namespace DorbitFlight::Hunts;
        for (int I=0;I<=Count;++I)
        {
            const FString Name=I==Count ? TEXT("TransitGate") : UTF8_TO_TCHAR(Offers[I].target().model);
            auto* Mesh=LoadObject<UStaticMesh>(nullptr,*FString::Printf(TEXT("/Game/Trial/%s.%s"),*Name,*Name));
            if (!Mesh) continue;
            auto* Body=NewObject<UStaticMeshComponent>(Host);
            Rig.Add(Body);
            Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Body->SetCastShadow(false);
            Body->SetVisibleInSceneCaptureOnly(true);
            Body->SetCanEverAffectNavigation(false);
            Body->SetLightingChannels(true,false,true);
            Body->SetStaticMesh(Mesh);
            Body->RegisterComponent();
            const auto Pose=I==Count ? FRotator(-14,154,0) : FRotator::ZeroRotator;
            const auto Bounds=Mesh->GetBounds();
            const double Scale=460./Bounds.SphereRadius;
            const FVector Offset=Facing.RotateVector({0.,(I%4-1.5)*1000.,(1.5-I/4)*1000.});
            Body->SetWorldTransform(FTransform(Pose,Centre+Offset-Pose.RotateVector(Bounds.Origin)*Scale,FVector(Scale)));
            View->ShowOnlyComponent(Body);
        }
        for (int I=0;I<2;++I)
        {
            auto* Light=NewObject<UPointLightComponent>(Host);
            Rig.Add(Light);
            Light->SetLightingChannels(false,false,true);
            Light->SetCastShadows(false);
            Light->SetIntensityUnits(ELightUnits::Candelas);
            Light->SetLightColor(I ? FLinearColor(1.f,.72f,.42f) : FLinearColor(.78f,.9f,1.f));
            Light->RegisterComponent();
            Light->SetWorldLocation(Centre+Facing.RotateVector(I ? FVector(2400,2900,3200) : FVector(-4600,-2700,2300)));
            Light->SetSourceRadius(1500.f);
            Light->SetSpecularScale(.45f);
            Light->SetAttenuationRadius(11000.f);
            Light->SetIntensity(I ? 38000.f : 66000.f);
        }
    }

    void update()
    {
        if (Frame==GFrameCounter || !Camera.IsValid()) return;
        Frame=GFrameCounter;
        if (++Warmup==1 || Warmup==4 || Warmup==13) Camera->CaptureSceneDeferred();
        if (Warmup>14)
        {
            for (auto Component : Rig) if (Component.IsValid()) Component->DestroyComponent();
            Rig.Reset();
            Camera.Reset();
        }
    }
};

void AFlightHUD::Subject(FStationKit& K,int Index,double X,double Y,double Size)
{
    if (!Subjects) Subjects=MakeShared<FStationSubjects>(*this);
    Subjects->update();
    if (Subjects->Material)
        DrawMaterial(Subjects->Material.Get(),(X-Size*.5+K.Shift)*K.Scale,(Y-Size*.5)*K.Scale,
            Size*K.Scale,Size*K.Scale,(Index%4)*.25,(Index/4)*.25,.25,.25);
}

#if WITH_EDITOR
bool AFlightHUD::CheckSubjects() const
{
    if (!Subjects || !Subjects->Image.IsValid()) return false;
    auto* Resource=Subjects->Image->GameThread_GetRenderTargetResource();
    TArray<FColor> Sheet;
    if (!Resource || !Resource->ReadPixels(Sheet) || Sheet.Num()!=1792*1792) return false;
    for (int I=0;I<=DorbitFlight::Hunts::Count;++I)
    {
        int Visible=0;
        for (int Y=0;Y<448;Y+=4)
            for (int X=0;X<448;X+=4)
            {
                const auto& C=Sheet[(Y+448*(I/4))*1792+X+448*(I%4)];
                if (C.A<64 && FMath::Max3(C.R,C.G,C.B)>16) ++Visible;
            }
        UE_LOG(LogTemp,Display,TEXT("DORBIT_SUBJECT %d visible=%d"),I,Visible);
        if (Visible<100) return false;
    }
    return true;
}
#endif
