#include "HangarBay.h"

#include "FlightPilot.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SpotLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Scalability.h"
#if WITH_EDITOR
#include "Materials/Material.h"
#endif
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#if WITH_EDITOR
#include "MeshDescription.h"
#endif
#endif

namespace Hangar
{
const FVector Deck(0.,0.,500000.);
constexpr double Lift=.49;
constexpr double Bearing=140.;
struct FFoot { double Forward, Side, Height; };
struct FSeat
{
    const char* Id;
    FFoot Fore, Aft;
    double HalfWidth, Right, Up;
    double Pitch=-20.;
};

// Dorbit 5b57e1d ship_service_berth.gd SADDLES, in metres with Unreal +X forward.
// Refit height to the minimum of the imported underside clipped against
// each .55 x .38 rubber sole. The keel itself can miss the pad centre.
// Last three columns frame the projected profile over the idle sweep.
constexpr FSeat Seats[]={
    {"phoenix",   {.45,.24,.0244},  {-.54,.32,.0224},  2.62,.13,-.22},
    {"liberator", {.64,.73,.0457},  {-.89,1.05,.0264}, 4.21,.09,-.55},
    {"piranha",   {.70,.37,.0446},  {-1.50,1.48,.0023},3.75,-.12,-.31},
    {"nostromo",  {1.56,.40,.0245}, {-1.54,.94,.0665}, 3.85,.34,-.26},
    {"bigboy",    {.79,.36,.0029},  {-.57,.38,.0289},  3.78,.36,-.18},
    {"leonov",    {.54,1.05,.1081}, {-1.64,.55,0},     3.92,-.23,-.52},
    {"vengeance", {1.55,.40,.2377}, {-1.38,1.63,0},    4.12,.40,-.25},
    {"spearhead", {1.61,.29,.0225}, {-1.19,1.72,.0896},4.18,.30,-.35},
    {"goliath",   {1.52,1.61,0},    {-1.04,.54,.1556}, 3.72,-.32,-.55},
    {"aegis",     {1.70,.40,.2582}, {-1.15,.40,0},     5.85,-.25,-.59},
    {"defcom",    {1.80,2.29,0},    {-1.,.61,.0510},   3.96,-.31,-.77},
    {"yamato",    {1.48,.35,.3756}, {-.22,1.03,0},     4.30,.15,-.12,-27.},
};
static_assert(UE_ARRAY_COUNT(Seats)==DorbitFlight::ShipCatalog.size());

struct FSurface { float R,G,B,Rough,Metal,Glow=0; };
// Cooler exposed steel above the louvres catches the ceiling bounce.
constexpr FSurface Wall{.065f,.075f,.094f,.52f,.31f};
constexpr FSurface Rib{.106f,.121f,.142f,.47f,.44f};
constexpr FSurface Iron{.035f,.041f,.052f,.49f,.31f};
constexpr FSurface Plate{.066f,.074f,.085f,.47f,.44f};
constexpr FSurface Edge{.128f,.135f,.14f,.38f,.62f};
constexpr FSurface Rod{.49f,.52f,.56f,.24f,.83f};
constexpr FSurface Gold{.46f,.174f,.016f,.43f,.25f};
constexpr FSurface Rubber{.009f,.011f,.014f,.83f,.01f};
constexpr FSurface Glass{.008f,.034f,.064f,.21f,.38f};
constexpr FSurface Lamp{1.f,.29f,.055f,.42f,0,2.8f};
constexpr FSurface Monitor{.16f,.48f,.72f,.4f,0,.92f};
constexpr FSurface Floor{.041f,.043f,.049f,.43f,.35f,-1.f};

struct FBatch
{
    TArray<FTransform> Transforms;
    TArray<float> Data;
};

struct FRoom
{
    FBatch Blocks, Cylinders, Sectors, Displays, Hook, Supports;
    FQuat Basis=FQuat::Identity;

    void Part(FBatch& Batch, FSurface S, FVector At, FVector Size, FQuat Q=FQuat::Identity)
    {
        Batch.Transforms.Emplace(Basis*Q,Basis.RotateVector(At*100.),Size);
        Batch.Data.Append({S.R,S.G,S.B,S.Rough,S.Metal,S.Glow});
    }
    void Box(FSurface S, FVector P, FVector Size, FQuat Q=FQuat::Identity)
    {
        Part(Blocks,S,P,Size,Q);
    }
    void Tube(FSurface S,FVector A,FVector B,double Diameter)
    {
        Part(Cylinders,S,(A+B)*.5,{Diameter,Diameter,(B-A).Size()},FRotationMatrix::MakeFromZ(B-A).ToQuat());
    }
    void Bar(FSurface S,FVector A,FVector B,double Width,double Depth)
    {
        Box(S,(A+B)*.5,{(B-A).Size(),Width,Depth},(B-A).ToOrientationQuat());
    }
    void Turn(double Angle) { Basis=FRotator(0,Bearing+Angle,0).Quaternion(); }

    void Saddles(const FSeat& Seat)
    {
        Basis=FQuat::Identity;
        for (auto Foot : {Seat.Fore,Seat.Aft})
            for (double Sign : {-1.,1.})
            {
                const FVector P(Foot.Forward,Foot.Side*Sign,0);
                const double H=Lift+Foot.Height;
                auto Layer=[&](FSurface S,double Z,double X,double Y,double D)
                {
                    Box(S,P+FVector(0,0,Z),{X,Y,D});
                };
                Layer(Iron,.042,.72,.46,.084);
                Layer(Edge,.09,.66,.42,.026);
                Layer(Plate,.123,.57,.36,.045);
                Layer(Iron,(H+.005)*.5,.42,.29,H-.255);
                Layer(Edge,(H+.01)*.5,.30,.31,H-.28);
                Layer(Gold,.175,.34,.32,.054);
                Layer(Edge,H-.164,.44,.30,.031);
                for (double Side : {-1.,1.})
                {
                    Box(Edge,P+FVector(.218,Side*.113,H*.5),{.028,.051,H-.31});
                    Box(Plate,P+FVector(.316,Side*.178,.109),{.055,.046,.039});
                    Tube(Rod,P+FVector(.167,Side*.162,.18),P+FVector(.181,Side*.162,.18),.037);
                }
                Layer(Rubber,H-.145,.52,.33,.032);
                Layer(Gold,H-.097,.61,.41,.091);
                Layer(Edge,H-.05,.57,.39,.015);
                Layer(Rubber,H-.022,.55,.38,.044);
                Tube(Iron,P+FVector(.18,-.22,H-.098),P+FVector(.18,.22,H-.098),.083);
                Tube(Rod,P+FVector(.18,-.227,H-.098),P+FVector(.18,.227,H-.098),.051);
            }
    }

    void IndexRing(bool Low)
    {
        for (int I=0;I<12;++I)
        {
            Turn(30.*I);
            Part(Sectors,Floor,{0,0,0},{1,1,1});
            Turn(30.*I+15.);
            Box(Iron,{2.82,0,.003},{.35,.27,.008});
            Box(Plate,{2.82,0,.009},{.32,.24,.008});
            Box(Rubber,{2.73,0,.015},{.036,.11,.008});
        }
        Box(Iron,{0,0,-.52},{18,18,.14});
        for (int I=0;I<120;++I)
        {
            Turn(3.*I+1.5);
            Box(Edge,{3.61,0,-.034},{.043,.191,.078});
            Box(Plate,{3.971,0,-.031},{.06,.21,.069});
            Box(Iron,{3.795,0,-.062},{.38,.05,.06});
            if (!Low)
            {
                Box(Plate,{3.795,.093,-.064},{.38,.038,.058});
                Tube(Edge,{3.83,-.102,-.16},{3.83,.102,-.16},.075);
                Tube(Rubber,{3.72,-.102,-.17},{3.72,.102,-.17},.105);
            }
        }
        for (double A : {143.,263.,383.})
        {
            Turn(A);
            Box(Iron,{4.02,0,.027},{1.07,.6,.06});
            Box(Plate,{4.35,0,.102},{.48,.55,.12});
            Box(Iron,{4.22,0,.15},{.21,.61,.21});
            Box(Gold,{3.57,0,.121},{.19,.67,.23});
            for (double S : {-1.,1.})
            {
                Tube(Edge,{3.63,S*.151,.144},{3.79,S*.151,.144},.153);
                Tube(Rod,{3.73,S*.151,.144},{4.24,S*.151,.144},.093);
                Tube(Plate,{4.07,S*.151,.144},{4.18,S*.151,.144},.155);
                Box(Gold,{3.57,S*.41,.105},{.184,.244,.114},FRotator(0,0,S*39).Quaternion());
            }
            Turn(A+60.);
            Box(Plate,{3.81,0,.026},{.85,.70,.052});
            for (double S : {-1.,1.})
                Box(Gold,{3.81,S*.311,.061},{.84,.069,.021});
            if (!Low)
                for (int J=-3;J<=3;++J)
                    Box(Iron,{3.81+J*.10,0,.055},{.05,.55,.014},FRotator(0,16,0).Quaternion());
        }
    }

    void Booth()
    {
        Turn(-30);
        Box(Glass,{8.19,0,2.1},{.12,4.59,1.81});
        for (double Z : {1.24,2.97})
            Box(Edge,{8.,0,Z},{.87,4.64,.15});
        for (int I=-2;I<=2;++I)
            Box(Plate,{7.73,1.13*I,2.11},{.21,.095,1.76},FRotator(-9,0,0).Quaternion());
        for (double Y : {-1.69,-.56,.56,1.69})
        {
            Box(Iron,{8.,Y,1.51},{.59,1.1,.089});
            Box(Edge,{8.,Y,1.63},{.08,.07,.24});
            Box(Rubber,{7.97,Y,1.78},{.09,.47,.29});
            Part(Displays,Monitor,{7.91,Y,1.79},{.025,.385,.207});
            Box(Plate,{7.89,Y,1.81},{.024,.38,.021});
            Box(Plate,{7.89,Y+.073,1.78},{.024,.024,.20});
            Box(Plate,{7.89,Y-.071,1.745},{.024,.15,.022});
            Box(Edge,{7.79,Y,1.58},{.15,.42,.025},FRotator(-19,0,0).Quaternion());
            Box(Edge,{8.,Y+.37,1.73},{.034,.028,.4});
            Box(Lamp,{7.96,Y+.37,1.94},{.125,.11,.028});
            Box(Monitor,{8.,Y,2.72},{.075,.56,.026});
        }
    }

    void Barrels()
    {
        Turn(22.5);
        Box(Iron,{8.31,0,1.09},{.29,1.98,2.17});
        for (double Y : {-.93,.93})
            Box(Plate,{8.,Y,1.33},{.41,.14,1.58});
        for (double Z : {.84,1.32,1.8})
        {
            Tube(Rod,{7.91,-.89,Z},{7.91,.89,Z},.20);
            for (double Y : {-.80,-.48,.57,.80})
            {
                Tube(Iron,{7.91,Y-.065,Z},{7.91,Y+.065,Z},.26);
                Tube(Edge,{7.91,Y-.033,Z},{7.91,Y+.033,Z},.272);
            }
            Tube(Gold,{7.91,-.74,Z},{7.91,-.698,Z},.211);
        }
        for (double Y : {-.48,.48})
        {
            Box(Plate,{8.,Y,.285},{.55,.91,.53});
            for (double Z : {.17,.39})
                Box(Iron,{7.715,Y,Z},{.08,.75,.138});
        }
    }

    void Arm()
    {
        Turn(37.5);
        Box(Edge,{7.91,.5,.083},{.63,.65,.16});
        const FVector A(7.86,.51,.29), B(7.74,-.61,1.95), C(7.70,.57,1.73);
        Bar(Plate,A,B,.28,.28);
        Bar(Plate,B,C,.31,.31);
        Bar(Gold,A-FVector(.15,0,0),B-FVector(.15,0,0),.084,.146);
        Bar(Gold,B-FVector(.17,0,0),C-FVector(.17,0,0),.079,.126);
        for (auto P : {A,B,C})
        {
            Tube(Iron,P-FVector(.24,0,0),P+FVector(.23,0,0),.415);
            Tube(Edge,P-FVector(.26,0,0),P-FVector(.22,0,0),.292);
            Tube(Plate,P-FVector(.28,0,0),P-FVector(.25,0,0),.18);
        }
        for (double Y : {.58,.72})
            for (int I=0;I<16;++I)
            {
                auto Cable=[&](double T)
                {
                    return FVector(7.57,Y+.32*FMath::Cos(T),1.04+.61*FMath::Sin(T));
                };
                Tube(Rubber,Cable(I*UE_DOUBLE_PI/8),Cable((I+1)*UE_DOUBLE_PI/8),.085);
            }
    }

    void Cart(double Angle)
    {
        Turn(Angle);
        Box(Plate,{7.73,0,.49},{.69,1.22,.65});
        Box(Edge,{7.73,0,.84},{.72,1.24,.072});
        for (double Y : {-.52,.52})
        {
            Tube(Rubber,{7.38,Y,.122},{8.08,Y,.122},.241);
            Box(Gold,{7.36,Y,.50},{.09,.059,.67});
        }
        for (double Z : {.31,.52,.73})
        {
            Box(Iron,{7.37,0,Z},{.078,.91,.18});
            Box(Edge,{7.322,0,Z+.04},{.025,.49,.032});
        }
    }

    void Walls(bool Low)
    {
        for (int I=-12;I<12;++I)
        {
            Turn(I*15.+7.5);
            Box(Wall,{8.96,0,4.5},{.22,2.41,9.3});
            for (double Z : {1.22,2.47,3.72,4.97})
                Box(Rib,{8.81,0,Z},{.12,2.34,.066});
            Box(Plate,{8.59,0,1.13},{.56,2.34,.165});
            for (int J=0;J<6;++J)
                Box(J%2 ? Iron : Plate,{8.49,0,.26+.14*J},{.27,2.09,.083},FRotator(24,0,0).Quaternion());
            Box(Iron,{8.31,0,.132},{.22,2.19,.24});
            Box(Lamp,{8.19,0,.138},{.045,.46,.042});
            Turn(I*15.);
            Box(Rib,{8.52,0,3.18},{.54,.28,4.24});
            Bar(Rib,{8.52,0,5.24},{7.34,0,6.52},.28,.32);
            Box(Plate,{8.19,0,.61},{.39,.31,1.34},FRotator(-25,0,0).Quaternion());
            Box(Edge,{7.99,0,.62},{.047,.18,.99},FRotator(-25,0,0).Quaternion());
            Box(Plate,{7.94,0,.118},{.51,.39,.24});
            Box(Edge,{8.22,0,1.84},{.16,.245,.89});
            Box(Rubber,{8.14,0,1.84},{.062,.193,.80});
            for (double Z : {1.64,2.05})
                for (double Y : {-.043,.043})
                    Box(Lamp,{8.088,Y,Z},{.046,.048,.282});
        }
        Box(Wall,{0,0,9.15},{18.4,18.4,.22});
        Turn(-120);
        for (double Y : {-2.15,2.15})
            Box(Edge,{7.69,Y,1.67},{.28,.165,3.34});
        Box(Plate,{8.,0,1.82},{.28,4.62,3.64});
        for (int J=0;J<6;++J)
            for (double Side : {-1.,1.})
                Box(Iron,{7.8,Side*1.12,.34+J*.58},{.145,2.19,.535});
        Box(Gold,{7.72,0,.12},{.078,4.41,.18});
        Booth();
        if (Low) return;
        Barrels();
        Arm();
        Cart(-90);
        Cart(165);
        Turn(142.5);
        for (double Y : {-.83,.83})
            Box(Plate,{8.04,Y,1.25},{.48,.22,2.50});
        for (double Z : {.52,1.16,1.80})
        {
            Tube(Edge,{7.99,-.8,Z},{7.99,.8,Z},.38);
            for (double Y : {-.66,.66})
                Tube(Gold,{7.99,Y-.05,Z},{7.99,Y+.05,Z},.44);
        }
        Turn(90);
        for (double Y : {-.66,0.,.66})
        {
            Box(Plate,{7.86,Y,.79},{.79,.596,1.53});
            Box(Iron,{7.43,Y,.81},{.13,.49,1.31});
            Box(Edge,{7.33,Y,.82},{.10,.28,1.16});
            Box(Gold,{7.25,Y,1.16},{.09,.33,.13});
        }
        // Rail stays beyond the entire camera sphere, including the trolley.
        Turn(0);
        Box(Iron,{7.22,0,2.75},{.24,10.05,.34});
        for (double Z : {2.57,2.93}) Box(Plate,{7.22,0,Z},{.41,10.12,.066});
        Box(Edge,{7.06,0,2.77},{.05,9.96,.044});
        for (int I=-5;I<=5;++I)
            Box(Plate,{7.08,I*.87,2.74},{.091,.056,.29},FRotator(0,0,28).Quaternion());
        Box(Iron,{7.12,-1.34,2.64},{.56,.99,.52});
        Box(Gold,{6.82,-1.34,2.68},{.08,.69,.31});
        Part(Displays,Lamp,{6.762,-1.34,2.68},{.045,.153,.079});
        for (double Y : {-1.43,-1.25})
            Part(Hook,Rubber,{7.11,Y,2.31},{.041,.039,.41});
        Part(Hook,Plate,{7.11,-1.34,2.08},{.21,.32,.21});
        Part(Hook,Gold,{6.985,-1.34,2.08},{.045,.25,.12});
        for (int J=0;J<6;++J)
        {
            const double Roll=45.*J;
            const auto Q=FRotator(0,0,Roll).Quaternion();
            Part(Hook,Edge,FVector(7.11,-1.34,1.89)+Q.RotateVector({0,0,.104}),{.051,.095,.044},Q);
        }
    }
};
}

double FHangarBay::RestPitch(uint32 Model)
{
    // Look over Driftward's high crossbar to show its forward markings.
    return Model<UE_ARRAY_COUNT(Hangar::Seats) ? Hangar::Seats[Model].Pitch : -20.;
}

void FHangarBay::Build(AFlightPilot& P)
{
    using namespace Hangar;
    const auto& Seat=Seats[Model];
    auto* Surface=UMaterialInstanceDynamic::Create(LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/Trial/M_Hangar.M_Hangar")),&P);
    if (!Surface) return;
#if WITH_EDITOR
    // A cold editor may still be compiling the instanced permutation.
    Surface->GetBaseMaterial()->EnsureIsComplete();
#endif
    // The streamer follows the flight camera five kilometres away. Finish only
    // this hull's pending atlas requests before its first fitting capture.
    if (auto* Paint=P.ViewerHull->GetMaterial(0))
    {
        TArray<UTexture*> Maps;
        Paint->GetUsedTextures(Maps);
        for (auto* Map : Maps)
        {
            if (!Map || Map->IsFullyStreamedIn()) continue;
            const auto Name=Map->GetName();
            if (Name.EndsWith(TEXT("-albedo")) || Name.EndsWith(TEXT("-normal")) || Name.EndsWith(TEXT("-orm")))
                Map->WaitForStreaming();
        }
    }
    Surface->SetVectorParameterValue(TEXT("Feet"),FLinearColor(Seat.Fore.Forward,Seat.Fore.Side,Seat.Aft.Forward,Seat.Aft.Side));
    FRoom Room;
    Room.Saddles(Seat);
    Swap(Room.Blocks,Room.Supports);
    Room.IndexRing(bLow);
    Room.Walls(bLow);
    Surface->SetForceMipLevelsToBeResident(false,false,4.f);
    auto Place=[&](const FBatch& Batch,const TCHAR* Asset,bool Casts=false) -> UInstancedStaticMeshComponent*
    {
        if (Batch.Transforms.IsEmpty()) return nullptr;
        const FString Path=FString::Printf(TEXT("/Game/Trial/%s.%s"),Asset,Asset);
        auto* Mesh=LoadObject<UStaticMesh>(nullptr,*Path);
        if (!Mesh) return nullptr;
        auto* Part=NewObject<UInstancedStaticMeshComponent>(&P);
        Part->SetStaticMesh(Mesh);
        Part->SetMaterial(0,Surface);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetGenerateOverlapEvents(false);
        Part->SetCanEverAffectNavigation(false);
        Part->SetVisibleInSceneCaptureOnly(true);
        Part->SetLightingChannels(false,false,true);
        Part->SetCastShadow(Casts);
        Part->SetWorldLocation(Deck);
        Part->SetNumCustomDataFloats(6);
        Part->AddInstances(Batch.Transforms,false,false,false);
        Part->SetCustomData(0,Batch.Transforms.Num()-1,Batch.Data,true);
        Part->RegisterComponent();
        P.ViewerCamera->ShowOnlyComponent(Part);
        Parts.Add(Part);
        return Part;
    };
    constexpr auto Block=TEXT("Kit0394659ff");
    Place(Room.Sectors,TEXT("LiftSector"));
    Place(Room.Blocks,Block);
    Place(Room.Supports,Block,true);
    Place(Room.Cylinders,TEXT("Kit18495a7ff"));
    Hoist=Place(Room.Hook,Block);
    Screens=Place(Room.Displays,Block);
    P.ViewerImage->ResizeTarget(924,560);
    const auto Bounds=P.ViewerHull->GetStaticMesh()->GetBounds();
    P.ViewerHull->SetWorldLocation(Deck+FVector(0,0,Lift*100.+Bounds.BoxExtent.Z)-Bounds.Origin);
    P.ViewerHull->SetCastShadow(true);
    P.ViewerHull->SetLightingChannels(false,false,true);

    const FRotator Yaw(0,Bearing,0);
    auto* Spot=NewObject<USpotLightComponent>(&P);
    const FVector Offset=Yaw.RotateVector(FVector(-182,243,710));
    Spot->SetWorldLocationAndRotation(Deck+Offset,(FVector(0,0,65)-Offset).Rotation());
    Spot->SetLightingChannels(false,false,true);
    Spot->SetIntensityUnits(ELightUnits::Candelas);
    Spot->SetLightColor(FLinearColor(1.f,.92f,.81f));
    Spot->SetInnerConeAngle(28.f);
    Spot->SetOuterConeAngle(58.f);
    // The capture has no temporal filter. Keep the shadow source small so
    // occluders such as Driftward's high wing don't leave a grainy penumbra.
    Spot->SetSourceRadius(4.f);
    Spot->SetSpecularScale(.095f);
    Spot->SetIntensity(460.f);
    Spot->SetAttenuationRadius(1220.f);
    Spot->SetCastShadows(true);
    Spot->RegisterComponent();
    Key=Spot;
    // Reuse the two viewer practicals, keeping the flight channel untouched.
    P.ViewerLights[0]->SetVisibility(false);
    for (int I=1;I<=2;++I)
    {
        auto& Light=P.ViewerLights[I];
        Light->SetVisibility(!bLow);
        Light->SetWorldLocation(Deck+Yaw.RotateVector(I==1 ? FVector(-444,-158,207) : FVector(269,-306,262)));
        Light->SetLightColor(I==1 ? FLinearColor(.88f,.93f,1.f) : FLinearColor(1.f,.49f,.16f));
        Light->SetIntensity(I==1 ? 153.f : 64.f);
        Light->SetAttenuationRadius(I==1 ? 745.f : 630.f);
        Light->SetSourceRadius(114.f);
        Light->SetSpecularScale(I==1 ? .19f : .11f);
    }
}

void FHangarBay::Clear(AFlightPilot& P)
{
    if (!P.Hangar) return;
    for (auto& Part : P.Hangar->Parts)
        if (Part.IsValid())
        {
            P.ViewerCamera->RemoveShowOnlyComponent(Part.Get());
            Part->DestroyComponent();
        }
    if (P.Hangar->Key.IsValid()) P.Hangar->Key->DestroyComponent();
    P.Hangar.Reset();
    P.ViewerHull->SetCastShadow(false);
    P.ViewerHull->SetLightingChannels(true,false,true);
    if (P.ViewerPage==Station::Overview || P.ViewerPage==int(EServicePanel::Shipyard)
#if WITH_EDITOR
        || P.bGalleryBareHull
#endif
        ) P.ViewerImage->ResizeTarget(1200,820);
    P.ViewerCamera->FOVAngle=36.f;
    for (int I=0;I<P.ViewerLights.Num();++I)
    {
        P.ViewerLights[I]->SetVisibility(true);
        P.ViewerLights[I]->SetLightColor(I==2 ? FLinearColor(1.f,.78f,.55f) : FLinearColor(.86f,.93f,1.f));
    }
}

bool FHangarBay::NeedsUpdate(const AFlightPilot& P) const
{
    return !bFrozen || !P.Menu.bReducedMotion ||
        bLow!=(P.Deck.Quality==0 || Scalability::GetEffectsQualityDirect(true)==0);
}

bool FHangarBay::Show(AFlightPilot& P)
{
    using namespace Hangar;
    const bool Fitting=P.ViewerPage==int(EServicePanel::Lasers) || P.ViewerPage==int(EServicePanel::Generators) ||
        P.ViewerPage==int(EServicePanel::Extras);
    if (!Fitting
#if WITH_EDITOR
        || P.bGalleryBareHull
#endif
        )
    {
        Clear(P);
        return false;
    }
    const UStaticMesh* Mesh=P.ViewerHull->GetStaticMesh();
    if (!Mesh) return true;
    const bool Low=P.Deck.Quality==0 || Scalability::GetEffectsQualityDirect(true)==0;
    if (!P.Hangar || P.Hangar->Model!=P.ViewerModel || P.Hangar->bLow!=Low)
    {
        Clear(P);
        P.Hangar=MakeShared<FHangarBay>();
        P.Hangar->Model=P.ViewerModel;
        P.Hangar->bLow=Low;
        P.Hangar->Build(P);
    }
    auto& Room=*P.Hangar;
    Room.bFrozen=P.Menu.bReducedMotion;
    const double T=Room.bFrozen ? 0. : P.Console.now;
    if (Room.Hoist.IsValid())
    {
        const auto Axis=FRotator(0,Bearing,0).Quaternion();
        const FVector Pivot=Axis.RotateVector({711,-134,251});
        const FQuat Swing(Axis.GetForwardVector(),.036*FMath::Sin(.82*T));
        Room.Hoist->SetWorldLocationAndRotation(Deck+Pivot-Swing.RotateVector(Pivot),Swing);
    }
    if (Room.Screens.IsValid())
    {
        const int Count=Room.Screens->GetInstanceCount();
        for (int I=0;I<Count;++I)
        {
            const double Power=I==4 ? 1.2+1.1*FMath::Cos(T*1.72) : .81+.22*FMath::Sin(.69*T+I*2.);
            Room.Screens->SetCustomDataValue(I,5,Power,I+1==Count);
        }
    }

    // Optical zoom keeps the eye inside the arm and gantry at all headings.
    // Open up the framing as a dragged view leaves the composed idle arc.
    const auto& Seat=Seats[P.ViewerModel];
    const FRotator Facing(P.ViewerPitch,P.ViewerYaw,0.);
    const double Turn=FMath::Abs(FMath::FindDeltaAngleDegrees(Bearing,P.ViewerYaw));
    const double Manual=FMath::SmoothStep(0.,33.,FMath::Max(0.,Turn-7.)+FMath::Abs(P.ViewerPitch-Seat.Pitch));
    const double Range=P.ViewerModel==0 ? 4.7 : 6.55;
    const double Half=FMath::Lerp(Seat.HalfWidth,FMath::Max(Seat.HalfWidth,Mesh->GetBounds().SphereRadius*.021),Manual);
    const FVector Centre=Deck+FVector(0,0,Lift*100.+Mesh->GetBounds().BoxExtent.Z);
    const FVector Offset=FVector(0,Seat.Right,Seat.Up)*(1.-Manual);
    P.ViewerCamera->FOVAngle=FMath::RadiansToDegrees(2.*FMath::Atan(Half/(Range*P.ViewerZoom)));
    P.ViewerCamera->SetWorldLocationAndRotation(Centre+Facing.RotateVector((Offset-FVector(Range,0,0))*100.),Facing);
    P.ViewerCamera->CaptureSceneDeferred();
    return true;
}

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR
// Clip triangles, not just vertices or a ray through the centre. Parallax
// rests on the edges of the pads and has open air above their centres.
static double ShoeContact(const FMeshDescription& Hull,FVector Origin)
{
    using FPolygonPoints=TArray<FVector,TInlineAllocator<8>>;
    double Lowest=TNumericLimits<double>::Max();
    for (FTriangleID Id : Hull.Triangles().GetElementIDs())
    {
        FPolygonPoints Points;
        for (auto Vertex : Hull.GetTriangleVertices(Id))
            Points.Add(FVector(Hull.GetVertexPosition(Vertex))-Origin);
        for (int Axis=0;Axis<2 && Points.Num();++Axis)
            for (double Sign : {-1.,1.})
            {
                if (!Points.Num()) break;
                const double Edge=Axis==0 ? 27.5 : 19.;
                FPolygonPoints Inside;
                auto A=Points.Last();
                for (auto B : Points)
                {
                    const double U=A[Axis]*Sign-Edge, V=B[Axis]*Sign-Edge;
                    if ((U>0.)!=(V>0.)) Inside.Add(A+(B-A)*(U/(U-V)));
                    if (V<=0.) Inside.Add(B);
                    A=B;
                }
                Points=MoveTemp(Inside);
            }
        for (auto Point : Points) Lowest=FMath::Min(Lowest,Point.Z);
    }
    return Lowest;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHangarBayTest,"Dorbit.Flight.HangarBay",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FHangarBayTest::RunTest(const FString& Parameters)
{
    using namespace Hangar;
    for (uint32 I=0;I<UE_ARRAY_COUNT(Seats);++I)
    {
        const auto& Seat=Seats[I];
        const FString Name=UTF8_TO_TCHAR(Seat.Id);
        TestTrue(Name,DorbitFlight::shipModel(Seat.Id)==I);
        auto* Mesh=AFlightPilot::LoadHull(I);
        if (!TestNotNull(Name,Mesh)) return false;
        const FVector Half=Mesh->GetBounds().BoxExtent*.01;
        TestTrue(Name,Seat.Fore.Forward>.36 && Seat.Aft.Forward<0 && Seat.Fore.Forward-Seat.Aft.Forward>.72);
        for (auto Foot : {Seat.Fore,Seat.Aft})
            TestTrue(Name,Foot.Side>=.23 && Foot.Side<Half.Y && FMath::Abs(Foot.Forward)<Half.X &&
                Foot.Height>=0 && Foot.Height<2.*Half.Z && FVector2D(Foot.Forward,Foot.Side).Size()<3.15);
#if WITH_EDITOR
        const auto* Hull=Mesh->GetMeshDescription(0);
        if (!TestNotNull(Name,Hull)) return false;
        const auto Bounds=Mesh->GetBounds();
        for (auto Foot : {Seat.Fore,Seat.Aft})
            for (double Side : {-1.,1.})
            {
                const FVector Shoe=Bounds.Origin+FVector(Foot.Forward*100.,Side*Foot.Side*100.,
                    Foot.Height*100.-Bounds.BoxExtent.Z);
                const double GapCM=ShoeContact(*Hull,Shoe);
                TestTrue(FString::Printf(TEXT("%s shoe at %.2f,%.2f gap %.4f cm"),*Name,Shoe.X,Shoe.Y,GapCM),
                    FMath::Abs(GapCM)<.02);
            }
#endif
    }
    return true;
}
#endif
