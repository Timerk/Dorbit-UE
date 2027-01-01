#include "FlightSector.h"
#include "Expedition.h"
#include "SectorGeometry.h"
#include "GateNavigation.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
constexpr double SkyScale = 4000. / 1200.;

struct FSectorSky
{
    FVector Planet;
    double Radius;
    FVector SunAxis;
    FLinearColor DustTint;
};

// SectorBackdrop's planet positions and sizes, in local space. SunAxis points
// at the sun in world space, set to light the main structures from the side
// and to throw their shadows across the approach.
FSectorSky SectorSky(uint32 Id)
{
    auto Axis = [](double Pitch, double Yaw) { return FRotator(-Pitch, 180. - Yaw, 0).Vector(); };
    switch (Id)
    {
    case 1: return {{2000,1020,-3550}, 1350, FVector(-.50,-.68,.54).GetSafeNormal(), {.11f,.062f,.018f}};
    case 2: return {{-1830,570,-4290}, 865, FVector(-.15,.82,.50).GetSafeNormal(), {.12f,.032f,.012f}};
    case 3: return {{-4450,935,-920}, 1350, Axis(-13,144), {.058f,.059f,.073f}};
    case 4: return {{-1250,830,-3600}, 840, FVector(.22,-.80,.56).GetSafeNormal(), {.094f,.018f,.16f}};
    case 5: return {{1750,640,-3900}, 1550, FVector(-.66,-.45,.60).GetSafeNormal(), {.16f,.046f,.008f}};
    case 6: return {{-950,640,-3950}, 740, FVector(.22,-.78,.58).GetSafeNormal(), {.015f,.13f,.12f}};
    case 7: return {{-2327.5,855,-3610}, 1615, Axis(-29,103), {.012f,.092f,.065f}};
    default: return {{-1900,1050,-3400}, 1300, FVector(-.42,.55,.72).GetSafeNormal(), {}};
    }
}

FVector ToScene(DorbitFlight::Vector V)
{
    return FVector(V.x, V.y, V.z);
}

FLinearColor AsColor(FVector V)
{
    return FLinearColor(V.X, V.Y, V.Z);
}

// Existing Map One kit. Blocks and cylinders are a metre across before scaling.
constexpr const TCHAR* Frame = TEXT("Kit0394659ff");
constexpr const TCHAR* Steel = TEXT("Kit08495a7ff");
constexpr const TCHAR* Pearl = TEXT("Kit0c4cbd0ff");
constexpr const TCHAR* Copper = TEXT("Kit0ad663dff");
constexpr const TCHAR* Guide = TEXT("Kit050ffe680");
constexpr const TCHAR* Amber = TEXT("Kit0ffe7a480");
constexpr const TCHAR* Enamel = TEXT("Kit0468b9bf2");
constexpr const TCHAR* Collar = TEXT("Kit1394659ff");
constexpr const TCHAR* Rim = TEXT("Kit1d99642ff");
constexpr const TCHAR* Ice = TEXT("Kit147eaff80");
constexpr const TCHAR* Cone = TEXT("Kit38495a7ff");
constexpr const TCHAR* Basalt[] = {TEXT("BasaltFragmentA"), TEXT("BasaltWedge"), TEXT("BasaltFragmentC")};

struct FSectorAssembly
{
    TMap<FString, TArray<FTransform>> Batches;

    void Add(const TCHAR* Mesh, FVector P, FVector Size, FQuat Q = FQuat::Identity)
    {
        Batches.FindOrAdd(Mesh).Emplace(Q, P, Size);
    }

    // Positions are UE centimetres. Dimensions are metres in UE axis order.
    void Mill(FVector P, FVector S)
    {
        // Kepler's drums sit in pairs on the ore, with a smaller one below.
        // Fit all radial parts to the narrower dimension of each box.
        const double D = FMath::Min(S.X, S.Y);
        const double H = S.Z;
        const FVector Drum(D, D, H);
        const FVector Z = FVector::UpVector;
        Add(Cone, P - Z * (H * 2.), FVector(D * .94, D * .94, H * .96));
        Add(Collar, P, FVector(D * .89, D * .89, H * .64));
        Add(Ice, P, FVector(D * .91, D * .91, 2));
        for (double Side : {-1., 1.})
            Add(Rim, P + Z * (Side * H * 32.), FVector(D, D, 7));

        // Only the tall top drum has an exposed loading hatch.
        if (H > D)
        {
            Add(Collar, P + Z * (H * 46.), FVector(D * .73, D * .73, H * .04));
            Add(Rim, P + Z * (H * 48.), FVector(D * .56, D * .56, H * .022));
            Add(Collar, P + Z * (H * 49.), FVector(D * .50, D * .50, H * .02));
        }

        // Eight load-bearing clamps bridge the two copper races. Between
        // clamps, lit control rooms overlook the exposed drive band.
        for (int32 I = 0; I < 16; ++I)
        {
            const FQuat Q(Z, I * UE_DOUBLE_TWO_PI / 16.);
            auto Panel = [&](const TCHAR* Mesh, FVector Offset, FVector Size)
            {
                Add(Mesh, P + Q.RotateVector(Offset * Drum * 100.), Size * Drum, Q);
            };
            if (I % 2 == 0)
            {
                Panel(Pearl, {.445,0,0}, {.092,.15,.76});
                Panel(Frame, {.483,0,0}, {.024,.093,.52});
                Panel(Copper, {.494,0,0}, {.008,.041,.40});
            }
            else
            {
                Panel(Steel, {.445,0,.16}, {.054,.205,.18});
                Panel(Frame, {.470,0,.17}, {.018,.18,.092});
                for (double Side : {-1., 1.})
                    Panel(Amber, {.480,Side * .04,.17}, {.008,.063,.017});
            }
        }
    }

    void Trestle(FVector P, FVector S)
    {
        // Inset the transfer tunnel to leave room for both truss faces.
        Add(Frame, P, S - FVector(14, 0, 10));
        constexpr int32 Bays = 10;
        const double Pitch = S.Y / Bays;
        const double Rise = S.Z - 10.;
        const double Angle = FMath::Atan2(Rise, Pitch - 6.);
        const double Length = FVector2D(Pitch - 6., Rise).Size();
        for (double Side : {-1., 1.})
        {
            Add(Steel, P + FVector(0, 0, Side * Rise * 50.), FVector(S.X - 2., S.Y, 10));
            const FVector Face = P + FVector(Side * (S.X - 7.) * 50., 0, 0);
            for (int32 I = 0; I < Bays; ++I)
            {
                const FVector Bay = Face + FVector(0, (I + .5 - Bays * .5) * Pitch * 100., 0);
                Add(Pearl, Bay, FVector(6, Length, 5), FQuat(FVector::ForwardVector, I % 2 ? Angle : -Angle));
                Add(Amber, Bay + FVector(0, 0, Rise * 50.), FVector(6, Pitch * .48, 2));
                if (I % 2 == 0)
                    Add(Copper, Bay + FVector(0, Pitch * 50., 0), FVector(7, 7, S.Z - 1));
            }
        }
    }

    void Dress(const DorbitFlight::SectorGeometry::Piece& Piece, FVector P, int32 Index)
    {
        using DorbitFlight::SectorGeometry::Part;
        const FVector S(Piece.size.z, Piece.size.x, Piece.size.y);
        const FVector X = FVector::ForwardVector, Z = FVector::UpVector;
        switch (Piece.part)
        {
        case Part::Rock:
            Add(Basalt[Index % 3], P, FVector(2. * Piece.radius), FRotator(Index * 41., Index * 65., Index * 21.).Quaternion());
            break;
        case Part::Ore:
            Add(Basalt[Index % 3], P, S);
            break;
        case Part::Mill:
            Mill(P, S);
            break;
        case Part::Trestle:
            Trestle(P, S);
            break;
        case Part::Engine:
        {
            const FQuat Along = FRotationMatrix::MakeFromZ(X).ToQuat();
            Add(Collar, P, FVector(S.Y * .9, S.Z * .9, S.X), Along);
            for (double End : {-1., 1.})
            {
                Add(Rim, P + X * (End * 11000.), FVector(102, 102, 19), Along);
                Add(Cone, P + X * (End * 13200.), FVector(96, 96, 24), Along);
            }
            break;
        }
        case Part::Dock:
        case Part::Survey:
        case Part::Keel:
        case Part::Gantry:
        {
            const bool bArk = Piece.part == Part::Keel || Piece.part == Part::Gantry;
            Add(bArk ? Pearl : Steel, P, S);
            // Reinforcing ribs and navigation strips on both working faces.
            const int32 Bays = FMath::Max(1, FMath::RoundToInt32(S.Y / 46.));
            for (int32 I = 0; I < Bays; ++I)
            {
                const FVector Beam = P + FVector(0, ((I + .5) / Bays - .5) * S.Y * 100., 0);
                Add(bArk ? Copper : Frame, Beam, FVector(S.X + 1, FMath::Min(6., S.Y * .2), S.Z + 1));
            }
            for (double Side : {-1., 1.})
                Add(bArk ? Guide : Amber, P + FVector(Side * S.X * 50., 0, S.Z * 33.), FVector(1.5, S.Y * .85, 1));
            break;
        }
        case Part::Spindle:
            Add(Enamel, P, S * FVector(.65,.65,1.));
            for (double Side : {-1., 1.})
            {
                const FQuat Tip = Side > 0 ? FQuat::Identity : FQuat(X, UE_DOUBLE_PI);
                Add(Cone, P + Z * (Side * S.Z * 25.), S * FVector(1.,1.,.5), Tip);
                Add(Ice, P + Z * (Side * S.Z * 4.), FVector(S.X, S.Y, S.Z * .012));
            }
            Add(Collar, P, FVector(S.X, S.Y, S.Z * .06));
            break;
        case Part::Boat:
        {
            Add(TEXT("Kit1c4cbd0ff"), P, S);
            for (double Side : {-1., 1.})
                Add(Rim, P + Z * (Side * 5400.), FVector(60, 60, 9));
            Add(Ice, P + Z * 3200., FVector(59, 59, 4));
            // Slender suspension cables between each lifeboat and its gantry.
            const double Gap = (Piece.center.z > -1750 ? 147. : 243.) - 28. - Piece.center.y - S.Z * .5;
            for (double Side : {-1., 1.})
                Add(Copper, P + FVector(Side * 1500., 0, (S.Z + Gap) * 50.), FVector(2, 2, Gap));
            break;
        }
        case Part::Ring:
        {
            // Radial plates with a continuous guide on the inside of each bore.
            const FVector Radial = FVector(0, P.Y, P.Z).GetSafeNormal();
            const FQuat Q = FRotationMatrix::MakeFromZX(Radial, X).ToQuat();
            const double Width = FVector(0, P.Y, P.Z).Size() * .004;
            Add(Frame, P, FVector(S.X, Width, 50), Q);
            Add(Pearl, P, FVector(S.X + 2, Width * .82, 61), Q);
            Add(Guide, P - Radial * 3120., FVector(12, Width, 3), Q);
            break;
        }
        }
    }
};
}

void AFlightSector::SetBackdrop(uint32 MapId)
{
    const FSectorSky Theme = SectorSky(MapId);
    const FVector Moon = MapId == 7 ? FVector(3020,1570,-4320) : FVector(-Theme.Planet.X * .45,1250,-4600);
    // M_Orbit solves a fixed 1300 m sphere. Scale the whole eye-to-centre
    // vector to keep the limb aligned with the actual opaque mesh in flight.
    PlanetScale = 1300. / Theme.Radius;
    PlanetOffset = FVector(-Theme.Planet.Z, Theme.Planet.X, Theme.Planet.Y);
    MoonOffset = FVector(-Moon.Z, Moon.X, Moon.Y);
    Colony->SetWorldLocation(MapPoint(Theme.Planet * SkyScale));
    Colony->SetWorldScale3D(FVector(2. * Theme.Radius * SkyScale));
    SkySurface->SetVectorParameterValue(TEXT("SunDirection"), AsColor(Theme.SunAxis));
    LightSector(MapId, Theme.SunAxis, PlanetOffset, Theme.Radius);
}

void AFlightSector::GateEffects(const FTransform& Gate)
{
    const FVector P = Gate.GetLocation();
    const FVector Axis = Gate.GetUnitAxis(EAxis::X);
    auto* Aperture = Model(TEXT("/Engine/BasicShapes/Plane.Plane"), P, 25.2);
    Aperture->SetWorldRotation(FRotationMatrix::MakeFromZ(Axis).Rotator());
    Aperture->SetCastShadow(false);
    auto* Energy = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Trial/M_Aperture.M_Aperture"));
    Aperture->SetMaterial(0, Energy);
    bAssetsReady &= Energy != nullptr;
    for (int32 Side : {-1, 1})
        Lamp(P + Axis * (Side * 515.), FLinearColor(.025f,.72f,1.f), 3100, 90000);
}

// Register the M1 portal independently of the cached station components.
// Only the authority can open it. Arena exits belong to their own scenery.
void AFlightSector::ShowRift(uint32 MapId)
{
    if (VisibleRift == MapId) return;
    if (VisibleRift)
        for (auto* Component : Rifts.FindChecked(VisibleRift)) Component->UnregisterComponent();
    VisibleRift = MapId;
    if (!MapId) return;
    if (auto* Cached = Rifts.Find(MapId))
    {
        for (auto* Component : *Cached) Component->RegisterComponent();
        return;
    }
    const auto Before = GetComponents();
    const auto P = ToScene(DorbitFlight::GalaxyGates::find(MapId)->portal);
    auto* Portal = Model(TEXT("TransitGate"), P, 1.);
    Portal->SetWorldRotation(FRotationMatrix::MakeFromXZ(MapPoint(FVector::ZeroVector) - P, FVector::UpVector).Rotator());
    GateEffects(Portal->GetComponentTransform());
    auto& Added = Rifts.Add(MapId);
    for (auto* Component : GetComponents())
        if (!Before.Contains(Component) && Component->IsRegistered()) Added.Add(Component);
}

void AFlightSector::BuildDestination(uint32 MapId)
{
    const auto& Data = *DorbitFlight::SectorGeometry::layout(MapId);
    FSectorAssembly Kit;
    for (int32 I = 0; I < int32(Data.pieces.size()); ++I)
    {
        const auto& Piece = Data.pieces[I];
        const auto& Hull = Data.shapes[I];
        const FVector P = MapPoint(ToScene(Piece.center));
        UShapeComponent* Shape;
        if (Hull.radius > 0.)
        {
            auto* Ball = NewObject<USphereComponent>(this);
            Ball->InitSphereRadius(Hull.radius);
            Shape = Ball;
        }
        else
        {
            auto* Box = NewObject<UBoxComponent>(this);
            Box->InitBoxExtent(ToScene(Hull.extent));
            Shape = Box;
        }
        Shape->SetWorldLocation(P);
        Shape->SetCollisionProfileName(TEXT("BlockAll"));
        Shape->SetGenerateOverlapEvents(false);
        Shape->RegisterComponent();
        Kit.Dress(Piece, P, I);
    }

    const FVector Origin = MapPoint(FVector::ZeroVector);
    for (const auto& Gate : DorbitFlight::SectorRoutes::Gates)
    {
        if (Gate.source != MapId) continue;
        const FVector P = ToScene(Gate.position);
        auto* Portal = Model(TEXT("TransitGate"), P, 1.);
        Portal->SetWorldRotation(FRotationMatrix::MakeFromXZ(Origin - P, FVector::UpVector).Rotator());
        GateEffects(Portal->GetComponentTransform());
    }

    const auto* ExitGate = DorbitFlight::GalaxyGates::portal(MapId, 0);
    if (ExitGate)
    {
        const auto P = ToScene(ExitGate->position);
        auto* Portal = Model(TEXT("TransitGate"), P, 1.);
        Portal->SetWorldRotation(FRotationMatrix::MakeFromXZ(Origin - P, FVector::UpVector).Rotator());
        GateEffects(Portal->GetComponentTransform());
    }

    const FSectorSky Theme = SectorSky(MapId);
    // Keep scenery beyond the flight boundary. The closer dust banks are
    // translucent and share the Map One volumetric material.
    auto Distant = [this](const TCHAR* Name, FVector At, double Scale, FRotator Rotation)
    {
        auto* Mesh = Model(Name, MapPoint(At * SkyScale), Scale * SkyScale);
        Mesh->SetWorldRotation(Rotation);
        Mesh->SetCastShadow(false);
    };
    if (MapId == 1)
    {
        Distant(TEXT("OrbitalDebris"), Theme.Planet, Theme.Radius / 1300., FRotator(15,7,-12));
        Distant(TEXT("Derelict"), {-1800,-520,-1320}, 2.8, FRotator(17,40,29));
        Distant(TEXT("Derelict"), {1350,180,1500}, 1.5, FRotator(6,-34,14));
    }
    else if (MapId == 2)
    {
        Distant(TEXT("Derelict"), {-1950,-340,-980}, 4.5, FRotator(-19,36,-13));
        Distant(TEXT("Debris0"), {-1800,-300,-980}, 1., FRotator(0,40,0));
        Distant(TEXT("Gantry"), {1590,325,-1520}, 2., FRotator(12,65,41));
    }
    else if (MapId == 3)
    {
        Distant(TEXT("OrbitalDebris"), Theme.Planet, 1.1, FRotator(63,90,25));
        Distant(TEXT("Gantry"), {-1500,-160,-2150}, 1., FRotator(0,90,0));
    }
    else
    {
        Distant(TEXT("Debris0"), {-1800,-300,-2100}, 1., FRotator::ZeroRotator);
        Distant(TEXT("Debris1"), {1800,-300,-2100}, 1., FRotator::ZeroRotator);
    }

    FRandomStream Stream(4671 + MapId * 41);
    for (int32 I = 0; I < 480; ++I)
    {
        const double Angle = Stream.FRand() * UE_DOUBLE_TWO_PI;
        const double Range = Stream.FRandRange(1950.f, 2600.f);
        const double Height = Stream.FRandRange(-640.f, -220.f) + FMath::Sin(2. * Angle) * 140.;
        const FVector Location(Range * FMath::Cos(Angle), Height, Range * FMath::Sin(Angle));
        const double Radius = I % 23 ? 5.5 + 59.5 * FMath::Square(Stream.FRand()) : Stream.FRandRange(90.f, 138.f);
        Kit.Add(Basalt[I % 3], MapPoint(Location * SkyScale), FVector(2. * Radius * SkyScale), Stream.VRand().Rotation().Quaternion());
    }
    PlaceKit(Kit.Batches);

    auto* CloudMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Trial/M_Dust.M_Dust"));
    bAssetsReady &= CloudMaterial != nullptr;
    Stream.Initialize(9203 + MapId * 67);
    for (int32 I = 0; CloudMaterial && I < 16; ++I)
    {
        const FVector Axis = Stream.VRand() * FVector(1.,.35,1.);
        const FVector Centre = MapPoint(Axis.GetSafeNormal() * Stream.FRandRange(350.f,1500.f) * SkyScale);
        const FVector Radii = FVector(1.,.85,.54) * Stream.FRandRange(260.f,560.f) * SkyScale * 100.;
        auto* Shell = Model(TEXT("/Engine/BasicShapes/Sphere.Sphere"), Centre, 1.);
        Shell->SetWorldScale3D(Radii / 50.);
        Shell->SetCastShadow(false);
        auto* Cloud = Shell->CreateDynamicMaterialInstance(0, CloudMaterial);
        Cloud->SetVectorParameterValue(TEXT("Centre"), AsColor(Centre));
        Cloud->SetVectorParameterValue(TEXT("Radii"), AsColor(Radii));
        Cloud->SetVectorParameterValue(TEXT("Tint"), Theme.DustTint);
    }
}

void AFlightSector::PlaceKit(TMap<FString, TArray<FTransform>>& Batches, TArray<UInstancedStaticMeshComponent*>* Parts)
{
    for (auto& Entry : Batches)
    {
        const FString& Name = Entry.Key;
        const FString Asset = FString::Printf(TEXT("/Game/Trial/%s.%s"), *Name, *Name);
        auto* Mesh = LoadObject<UStaticMesh>(nullptr, *Asset);
        if (!Mesh)
        {
            UE_LOG(LogTemp, Error, TEXT("Missing sector mesh %s"), *Name);
            bAssetsReady = false;
            continue;
        }
        auto* Batch = NewObject<UInstancedStaticMeshComponent>(this);
        if (Parts)
        {
            Batch->SetMobility(EComponentMobility::Movable);
            Batch->SetCastShadow(false);
            Parts->Add(Batch);
        }
        Batch->SetStaticMesh(Mesh);
        Batch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Batch->SetGenerateOverlapEvents(false);
        Batch->SetCanEverAffectNavigation(false);
        if (Name.StartsWith(TEXT("Basalt")))
        {
            const FString Solid = FString::Printf(TEXT("/Game/Trial/M_Solid_%s.M_Solid_%s"), *Name, *Name);
            auto* Surface = LoadObject<UMaterialInterface>(nullptr, *Solid);
            bAssetsReady &= Surface != nullptr;
            Batch->SetMaterial(0, Surface);
            // The rock pivots and dimensions vary. Fit each irregular mesh to
            // its own collision bounds before applying its orientation.
            const FBoxSphereBounds Bounds = Mesh->GetBounds();
            for (FTransform& Pose : Entry.Value)
            {
                Pose.SetScale3D(Pose.GetScale3D() * 50. / Bounds.BoxExtent);
                Pose.AddToTranslation(-Pose.TransformVector(Bounds.Origin));
            }
        }
        Batch->AddInstances(Entry.Value, false, true, false);
        Batch->RegisterComponent();
    }
}

void AFlightSector::UpdateConstruction(const DorbitFlight::Expedition::View& Log, bool bLit)
{
    namespace Field = DorbitFlight::Expedition;
    uint32 Key = (VisibleSector << 1) | uint32(bLit);
    for (const auto Stage : Log.stages) Key = (Key << 2) | Stage;
    if (Key == ConstructionKey) return;
    ConstructionKey = Key;
    Sweep = nullptr;
    for (auto* Part : Fixtures) Part->DestroyComponent();
    Fixtures.Reset();
    if (Field::index(VisibleSector) < 0) return;
    const auto Before = GetComponents();
    FSectorAssembly Kit;
    const auto Stage = Log.stages[VisibleSector];
    const FLinearColor Colors[] = {{1.f,.095f,.013f}, {1.f,.54f,.08f}, {.04f,.78f,1.f}, {1.f,.02f,.04f}};
    const FLinearColor Hue = Colors[Stage];
    const auto Strip = [](int32 Level) { return Level == 2 ? Guide : Level == 3 ? Copper : Amber; };
    const FVector Centre = ToScene(Field::location(VisibleSector, Field::Hub));
    if (VisibleSector == 0)
    {
        for (auto* Circuit : ApproachLamps)
        {
            Circuit->SetVisibility(bLit);
            if (bLit) continue;
            for (int32 I = 0; I < Circuit->GetInstanceCount(); ++I)
            {
                FTransform Pose;
                Circuit->GetInstanceTransform(I, Pose, true);
                Kit.Batches.FindOrAdd(Amber).Add(Pose);
            }
        }
        if (bLit)
        {
            const FLinearColor Green(.05f,1.f,.64f);
            Lamp(MapPoint(FVector(-217.17,21.47,435.96)), Green, 1000, 5200);
            if (!DishRim.IsEmpty())
            {
                Sweep = Glow(TEXT("/Engine/BasicShapes/Sphere.Sphere"), Green, TEXT("M_Beacon"));
                Sweep->SetWorldScale3D(FVector(3.));
                Sweep->SetWorldLocation(DishRim[0]);
            }
        }
        // Sensor banks, cargo racks, engineering panels and the decoder on
        // the aft wall of Outpost 01 mirror the first four facilities.
        const FVector Outpost = ToScene(DorbitFlight::Outpost01);
        auto Panel = [&](int32 Map, FVector Offset, double Width)
        {
            const int32 Level = Log.stages[Map];
            if (!Level) return;
            const FVector P = Outpost + Offset * 100.;
            Kit.Add(Frame, P, FVector(2, Width, 4));
            Kit.Add(Level == 1 ? Copper : Pearl, P - FVector(110,0,0), FVector(.4, Width * .85, 3));
            Kit.Add(Strip(Level), P - FVector(140,0,0), FVector(.3, Width * .72, .6));
        };
        for (double Side : {-1., 1.})
        {
            for (double X : {27.,37.8}) Panel(0, FVector(-56.53,Side*X,-18.4), 8.);
            for (int32 I = 0; I < 3; ++I) Panel(1, FVector(-56.74,Side*(21.+9.4*I),-36), 7.);
            for (int32 I = 0; I < 4; ++I) Panel(2, FVector(-55.65,Side*(5.4+10.8*I),-8.78), 9.);
        }
        Panel(3, FVector(-65.57,-7.6,-39.3), 5.);
        // Complete the missing supports and face plates on the torn ring.
        for (int32 I : {2,5,16,20})
        {
            if (!Stage) break;
            const FQuat Q(FVector::ForwardVector, I * UE_DOUBLE_TWO_PI / 32.);
            auto Plate = [&](const TCHAR* Mesh, FVector Offset, FVector Size)
            {
                Kit.Add(Mesh, Centre + Q.RotateVector(Offset * 100.), Size, Q);
            };
            for (double Side : {-1.,1.})
            {
                Plate(Steel, FVector(Side*17,0,304), FVector(32,47,18));
                if (Stage == 1) Plate(Copper, FVector(Side*32,0,320), FVector(4,52,5));
                else Plate(Pearl, FVector(Side*35,0,278), FVector(9,38,29));
                Plate(Strip(Stage), FVector(Side*41,0,278), FVector(3,28,5));
            }
        }
    }
    for (double Side : {-1., 1.})
        for (double Face : {-1., 1.})
        {
            FVector At;
            switch (VisibleSector)
            {
            case 0: At = FVector(1800,350,-1718) + (Face > 0 ? FVector(290*Side,0,0) : FVector(0,290*Side,0)); break;
            case 1: At = FVector(-2100 + Side * 223, -496, -1480 + Face * 109); break;
            case 2: At = FVector(Side > 0 ? 1708 : 1646, -580, 1910 + Face * 81); break;
            case 3: At = FVector(-1750 + Side * 157, 638, 1850 + Face * 82); break;
            default: At = FVector(Side * 170, 0, -1750 + Face * 405); break;
            }
            Lamp(MapPoint(At), Hue, 10800, Stage == 3 ? 121600 : 380000);
            Beacon(MapPoint(At), Hue, VisibleSector ? 65 : 100);
            if (Stage) Kit.Add(Strip(Stage), MapPoint(At), FVector(4,4,Stage == 1 ? 12 : 26));
        }
    if (Stage >= 2)
    {
        // SurveyArt's 57 m arch. No collider in the central arrival lane.
        const FVector At = ToScene(Field::location(VisibleSector, Field::Beacon));
        for (int32 I = -10; I <= 10; ++I)
        {
            const FQuat Q(FVector::ForwardVector, I * UE_DOUBLE_TWO_PI / 32.);
            const FVector Radial = Q.GetAxisZ();
            auto Rail = [&](const TCHAR* Mesh, FVector Offset, FVector Dimensions)
            {
                Kit.Add(Mesh, At + Q.RotateVector(Offset * 100.), Dimensions, Q);
            };
            const bool bNode = I % 4 == 0 || FMath::Abs(I) >= 9;
            Rail(Frame, {0,0,57}, {13,11.25,8});
            Rail(TEXT("Kit0171f30ff"), {0,0,52}, {16,10.3,3});
            Rail(Strip(Stage), {0,0,50.4}, {9,9.4,.7});
            for (double Side : {-1.,1.})
            {
                Rail(Strip(Stage), {Side*7,0,52}, {3.5,9.8,1.4});
                Rail(Frame, {Side*7,0,57}, {4,10.5,6});
                Rail(Steel, {Side*7,0,60}, {5,10.2,1});
                Rail(Copper, {Side*7,0,62}, {1.8,11.2,1.8});
                if (bNode)
                {
                    Rail(Pearl, {Side*7,0,60}, {9,9.8,15});
                    Rail(Strip(Stage), {Side*11.6,0,57}, {.6,7,3});
                    Rail(Copper, {Side*11,0,64}, {2,9.8,2});
                }
                else if (I % 2)
                {
                    Rail(Pearl, {Side*10,0,57}, {3,7,7});
                    Rail(Frame, {Side*11.6,0,57}, {.5,5,1.4});
                }
                else Rail(Amber, {Side*9.5,0,60}, {1.3,5,.8});
                if (FMath::Abs(I) == 10)
                {
                    Rail(Frame, {Side*10,I*.6,63}, {4,6,16});
                    Rail(Amber, {Side*12,I*.6,60}, {1,1.5,9});
                }
            }
            if (!bNode) continue;
            Rail(Cone, {0,0,67}, {15,10,16});
            Rail(Copper, {0,0,73}, {11,7,5});
            Rail(Frame, {0,0,76}, {9,6,2});
            Rail(Strip(Stage), {0,0,77}, {6,3,1});
            Beacon(At + Radial * 7770., Hue, 20);
        }
    }
    PlaceKit(Kit.Batches);
    for (auto* Component : GetComponents())
        if (!Before.Contains(Component) && Component->IsRegistered()) Fixtures.Add(Component);
}

void AFlightSector::CacheScenery(uint32 MapId)
{
    const auto Before = GetComponents();
    if (MapId == 0)
    {
        BuildStation();
        BuildField();
    }
    else
    {
        BuildDestination(MapId);
        LightWorks(MapId);
    }

    auto& Added = Scenery.Add(MapId);
    for (auto* Component : GetComponents())
        if (!Before.Contains(Component) && Component->IsRegistered()) Added.Add(Component);
}

void AFlightSector::ShowSector(uint32 MapId)
{
    if (VisibleSector == MapId || (MapId != 0 && !DorbitFlight::SectorGeometry::layout(MapId))) return;

    // Unregister removes lights, render proxies and physics together. The
    // actor retains ownership, so revisiting a map reuses the same components.
    for (auto* Component : Scenery.FindChecked(VisibleSector)) Component->UnregisterComponent();
    if (auto* Cached = Scenery.Find(MapId))
    {
        for (auto* Component : *Cached) Component->RegisterComponent();
    }
    else CacheScenery(MapId);
    VisibleSector = MapId;
    RefreshContactModels();
    SetBackdrop(MapId);
    bHasEye = false;
    DriftSpeed = FVector::ZeroVector;
    ClearCombatFX();
}
