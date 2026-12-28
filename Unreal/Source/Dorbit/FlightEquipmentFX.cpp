#include "FlightEquipmentFX.h"

#include "Encounter.h"
#include "FlightSector.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"

namespace EquipmentFX
{
// The snapshot publishes the newest rocket, not its hit roll or the full
// rack. Resolutions move from inFlight to hits/missed, so a hit concurrent
// with a new salvo must not reduce the number of visible launches.
uint32 NewestCount(uint32 InFlight, uint32 Launched, uint32 PreviousCount, bool bSameShot)
{
    if (!InFlight) return 0;
    if (Launched) return FMath::Min(InFlight, FMath::Min(Launched, 5u));
    return bSameShot ? FMath::Min(InFlight, PreviousCount) : 1u;
}

uint32 Tools(const DorbitFlight::EncounterView& View)
{
    if (!View.repairing || View.rescue) return 0;
    return View.kit.model == 2 ? 4u : View.kit.model == 1 ? 2u : 0u;
}

FVector Spread(const FQuat& Facing, uint32 Index, uint32 Total, float Age, double Remaining)
{
    // Match the opening fan of rocket_effect.gd. Close it early for a
    // short shot so a side round can never sweep past the actual target.
    if (Total <= 1 || Age >= 2.f/3.f) return FVector::ZeroVector;
    const double Angle = 2. * UE_DOUBLE_PI * Index / Total;
    const double Width = FMath::Min(550., .12 * Remaining) * FMath::Sin(1.5 * UE_DOUBLE_PI * Age);
    return Facing.RotateVector(FVector(0, FMath::Cos(Angle), FMath::Sin(Angle))) * Width;
}

UInstancedStaticMeshComponent* Shells(AActor& Owner)
{
    // Both assets are already used by the sector. One opaque batch covers
    // the shell, joints, tool nozzles, rockets and their heated nose caps.
    auto* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    auto* Surface = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Trial/M_Spall.M_Spall"));
    if (!ensure(Sphere && Surface)) return nullptr;
    auto* Batch = NewObject<UInstancedStaticMeshComponent>(&Owner);
    Batch->SetStaticMesh(Sphere);
    Batch->SetMaterial(0, Surface);
    Batch->SetNumCustomDataFloats(1);
    Batch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Batch->SetGenerateOverlapEvents(false);
    Batch->SetCanEverAffectNavigation(false);
    Batch->SetCastShadow(false);
    Batch->RegisterComponent();
    return Batch;
}
}

void FFlightEquipmentFX::Part(const FQuat& Facing, FVector Position, FVector Size, float Temperature)
{
    Parts.Emplace(Facing, Position, Size * .01);
    Heat.Add(Temperature);
}

void FFlightEquipmentFX::Repair(const UStaticMeshComponent& Hull, uint32 Tools, float Time)
{
    // repair_bot_visual.gd at ship scale, +X forward, +Z up. The optic
    // faces the chase camera and the two extra arms sit above the first pair.
    const bool bAdvanced = Tools == 4;
    const double Scale = FMath::Clamp(Hull.GetStaticMesh()->GetBoundingBox().GetSize().GetMax() / 700., .5, 1.);
    const FTransform Ship = Hull.GetComponentTransform();
    const double Pan = FMath::Sin(Time * .55);
    const FVector Origin = Ship.TransformPosition(FVector(-130. * FMath::Cos(Time * .55), 150. * Pan,
        200. + 12. * FMath::Sin(Time * 2.5)) * Scale);
    const auto Facing = Ship.GetRotation() * FQuat(FVector::UpVector, Pan * .35);
    const auto At = [&](FVector P) { return Origin + Facing.RotateVector(P * Scale); };
    const FLinearColor Amber(1.4f, .52f, .07f);
    Part(Facing, Origin, (bAdvanced ? FVector(32,40,48) : FVector(38,42,42)) * Scale);
    const double Front = bAdvanced ? -16. : -19.;
    Part(Facing, At({Front,0,0}), FVector(9,21,21) * Scale, .18f);
    Glows.Append(At({Front-6,0,0}), FVector::ZeroVector, 7. * Scale, 0., FLinearColor(.025f,1.3f,2.4f));
    for (int32 Side : {-1,1})
    {
        Part(Facing, At({1,21.*Side,1}), FVector(15,9,15) * Scale);
        if (bAdvanced)
            Part(Facing, At({12,14.*Side,23}), FVector(11,11,21) * Scale, .62f);
    }
    const auto Strut = [&](FVector A, FVector B, double Thickness)
    {
        Part((B-A).ToOrientationQuat(), (A+B)*.5, FVector((B-A).Size()+2., Thickness*Scale, Thickness*Scale));
    };
    for (uint32 I = 0; I < Tools; ++I)
    {
        const double Side = I % 2 ? 1. : -1.;
        const bool bUpper = I >= 2;
        const double Level = bUpper ? 5. : -13.;
        const auto Joint = At({-8., Side * (bUpper ? 35. : 28.), Level - 9.});
        const auto Tip = At({-27., Side * (bUpper ? 32. : 23.), Level - 29.});
        Strut(At({0., Side * 18., Level}), Joint, 7.);
        Part(Facing, Joint, FVector(8. * Scale), .22f);
        Strut(Joint, Tip, 6.);
        const auto Spot = Ship.TransformPosition(FVector(-80. * FMath::Cos(Time*1.3 + I),
            Side * 65. + 30. * FMath::Sin(Time*1.7), 45.) * Scale);
        const auto Ray = Spot - Tip;
        // Two opposing tapers keep the weld connected at both ends.
        Glows.Append(Tip, Ray.GetSafeNormal(), 3. * Scale, Ray.Size(), Amber);
        Glows.Append(Spot, -Ray.GetSafeNormal(), 2. * Scale, Ray.Size(), Amber);
        Glows.Append(Spot, FVector::ZeroVector, (6. + 2. * FMath::Sin(Time*14. + I)) * Scale, 0., Amber);
    }
}

void FFlightEquipmentFX::Rocket(FVector Position, FVector End, uint32 Index, uint32 Total, float Age, bool bReduceMotion)
{
    const FVector Delta = End - Position;
    if (Delta.IsNearlyZero()) return;
    if (!bReduceMotion) Position += EquipmentFX::Spread(Delta.ToOrientationQuat(), Index, Total, Age, Delta.Size());
    const FQuat Facing = (End - Position).ToOrientationQuat();
    const auto Axis = Facing.GetForwardVector();
    Part(Facing, Position, FVector(161,28,28));
    Part(Facing, Position + 93.*Axis, FVector(74,38,38), .57f);
    const double Length = bReduceMotion ? 440. : 440. + 60.*FMath::Sin(Age * 50.);
    Glows.Append(Position - Axis * 75., -Axis, 25., Length, FLinearColor(2.6f,.63f,.12f));
    Glows.Append(Position - Axis * 90., FVector::ZeroVector, 31., 0., FLinearColor(3.2f,1.3f,.32f));
}

void FFlightEquipmentFX::Update(AFlightSector& Sector, UStaticMeshComponent& Hull, const DorbitFlight::EncounterView& View,
    const DorbitFlight::RocketWeapons* LocalRack, FVector Eye, float Seconds, bool bReduceMotion)
{
    Parts.Reset();
    Heat.Reset();
    Glows.Reset();
    Glows.Camera = Eye;
    const auto Tools = EquipmentFX::Tools(View);
    if (Tools && Hull.GetStaticMesh())
    {
        if (!bReduceMotion) Sweep += Seconds;
        Repair(Hull, Tools, bReduceMotion ? 0.f : Sweep);
    }
    else Sweep = 0.f;

    const auto Live = [&](uint32 Id, uint32 Life)
    {
        if (!Id || Id > std::size(View.contacts)) return false;
        const auto& Unit = View.contacts[Id-1];
        return Unit.id == Id && Unit.available() && Unit.life == Life;
    };
    if (LocalRack)
    {
        // Solo keeps all trajectories, including overlapping Kite and Rook launches.
        for (uint32 I = 0; I < LocalRack->pendingCount; ++I)
        {
            const auto& Shot = LocalRack->pending[I];
            if (Shot.life != View.life || !Live(Shot.target, Shot.encounter)) continue;
            const auto P = Shot.position;
            Rocket({P.x,P.y,P.z}, Sector.TargetPosition(Shot.target), Shot.index, Shot.count, Shot.age / 60.f, bReduceMotion);
        }
    }
    else
    {
        const uint32 Total = View.hits + View.missed + View.inFlight;
        const uint32 NewShots = Count && PilotLife == View.life ? Total - Issued : View.inFlight;
        const bool bSame = Target == View.projectileTarget && Encounter == View.projectileLife;
        Count = EquipmentFX::NewestCount(View.inFlight, NewShots, Count, bSame);
        FlightTime = NewShots || !bSame ? 0.f : FlightTime + Seconds;
        Issued = Total;
        PilotLife = View.life;
        Target = View.projectileTarget;
        Encounter = View.projectileLife;
        if (Count && Live(Target, Encounter))
        {
            const auto P = View.projectile;
            const auto End = Sector.TargetPosition(Target);
            // The last member owns the replicated point. Reconstruct the
            // 1.2 m launcher spacing for its siblings and converge at impact,
            // even when reduced motion disables the arcing fan.
            const FVector Last(P.x,P.y,P.z);
            const auto Right = (End - Last).ToOrientationQuat().GetRightVector();
            const auto Spacing = Right * FMath::Min(120., .008 * FVector::Dist(Last, End));
            for (uint32 I = 0; I < Count; ++I)
                Rocket(Last - Spacing * (Count - 1 - I), End, I, Count, FlightTime, bReduceMotion);
        }
    }

    if (!Parts.IsEmpty() && !Metal.IsValid()) Metal = EquipmentFX::Shells(*Hull.GetOwner());
    if (auto* Batch = Metal.Get())
    {
        const int32 Num = Parts.Num();
        if (Batch->GetInstanceCount() != Num)
        {
            Batch->ClearInstances();
            if (Num) Batch->AddInstances(Parts, false, true, false);
        }
        else if (Num) Batch->BatchUpdateInstancesTransforms(0, Parts, true, false, true);
        if (Num) Batch->SetCustomData(0, Num - 1, Heat, true);
    }
    if (!Glows.IsEmpty() && !Lights.IsValid()) Lights = Sector.NewRemoteJets(*Hull.GetOwner());
    if (auto* Batch = Lights.Get()) Glows.Flush(*Batch);
}

void FFlightEquipmentFX::Clear()
{
    if (Metal.IsValid() && Metal->GetInstanceCount()) Metal->ClearInstances();
    if (Lights.IsValid() && Lights->GetInstanceCount()) Lights->ClearInstances();
    Sweep = FlightTime = 0.f;
    Count = 0;
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightEquipmentFXTest, "Dorbit.Flight.EquipmentFX",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FFlightEquipmentFXTest::RunTest(const FString& Parameters)
{
    using namespace EquipmentFX;
    DorbitFlight::EncounterView View;
    View.kit.model = 1;
    TestEqual(TEXT("Idle robot hidden"), Tools(View), 0u);
    View.repairing = 1;
    TestEqual(TEXT("Mender I has a pair of tools"), Tools(View), 2u);
    View.kit.model = 2;
    TestEqual(TEXT("Mender II has four tools"), Tools(View), 4u);
    View.rescue = 1;
    TestEqual(TEXT("Rescue stops the tools"), Tools(View), 0u);
    TestEqual(TEXT("New salvo while a single resolves"), NewestCount(5,5,1,true), 5u);
    TestEqual(TEXT("Keep partial salvo between packets"), NewestCount(4,0,3,true), 3u);
    TestEqual(TEXT("One round still flying"), NewestCount(1,0,5,true), 1u);
    TestEqual(TEXT("No phantom flight after resolution"), NewestCount(0,0,5,true), 0u);
    TestTrue(TEXT("Kite stays on the supplied path"), Spread(FQuat::Identity,0,1,.25f,14000.).IsZero());
    TestTrue(TEXT("Rook separates"), Spread(FQuat::Identity,0,5,.25f,14000.).Size() > 100.);
    TestTrue(TEXT("Fan converges"), Spread(FQuat::Identity,0,5,.25f,0.).IsZero());
    TestTrue(TEXT("Spread ends after launch"), Spread(FQuat::Identity,0,5,.7f,14000.).IsZero());
    return true;
}
#endif
