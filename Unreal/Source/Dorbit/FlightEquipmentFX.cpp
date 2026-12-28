#include "FlightEquipmentFX.h"

#include "FlightSector.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"

namespace EquipmentFX
{
uint32 Tools(const DorbitFlight::EncounterView& View)
{
    if (!View.repairing || View.rescue) return 0;
    return View.kit.model == 2 ? 4u : View.kit.model == 1 ? 2u : 0u;
}

FVector Spread(const FQuat& Facing, uint32 Index, uint32 Total, float Age, double Remaining)
{
    // Double the reference's 18 m visual fan at range. Viewed end-on,
    // the original lanes merged into a single plume against bright wrecks.
    // Reconstruct the transverse motion from age and the latest range so
    // a dropped snapshot or a compacted rack needs no per-slot integrator.
    if (Total <= 1 || Age <= 0.f || Remaining <= 0.) return FVector::ZeroVector;
    constexpr double Speed = DorbitFlight::RocketCatalog[DorbitFlight::FirstLauncherRound].speed;
    const double Opening = FMath::Min(double(Age), 2./3.);
    const double Range = Remaining + Speed * Age;
    constexpr int32 Steps = 8;
    const double Dt = Opening / Steps;
    double Width = 0.;
    for (int32 I = 0; I < Steps; ++I)
    {
        const double Aim = 3600. * (1. - 1.5 * (I + .5) * Dt);
        Width += (Aim - Width) * (Speed * Dt / (Range - Speed * I * Dt));
    }
    // After that opening, home straight in. Limit steep angles on short shots.
    Width = FMath::Min(.12 * Remaining, Width * Remaining / (Range - Speed * Opening));
    const double Angle = 2. * UE_DOUBLE_PI * Index / Total;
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

void FFlightEquipmentFX::Rocket(FVector Position, FVector End, uint32 Index, uint32 Total, float Age,
    bool bReduceMotion)
{
    const FVector Delta = End - Position;
    if (Delta.IsNearlyZero()) return;
    if (!bReduceMotion) Position += EquipmentFX::Spread(Delta.ToOrientationQuat(), Index, Total, Age, Delta.Size());
    CaptionPosition = Position;
    const FQuat Facing = (End - Position).ToOrientationQuat();
    const auto Axis = Facing.GetForwardVector();
    Part(Facing, Position, FVector(161,28,28));
    Part(Facing, Position + 93.*Axis, FVector(74,38,38), .57f);
    const double Length = bReduceMotion ? 440. : 440. + 60.*FMath::Sin(Age * 50.);
    Glows.Append(Position - Axis * 75., -Axis, 25., Length, FLinearColor(2.6f,.63f,.12f));
    const double Core = FMath::Clamp(FVector::Dist(Glows.Camera, Position) * .0028, 31., 74.);
    Glows.Append(Position - Axis * 90., FVector::ZeroVector, Core, 0., FLinearColor(4.5f,1.35f,.17f));
}

void FFlightEquipmentFX::Emit(const FTrail& Tip)
{
    // Sample by projectile age so a 30 Hz frame can emit two puffs and a
    // repeated network snapshot emits none. Never bridge a missing segment.
    constexpr float Interval = 1.4f / 48.f;
    const FTrail* Last = Trails.FindByPredicate([&](const FTrail& Old)
    {
        return Old.Launch == Tip.Launch && Old.Target == Tip.Target && Old.Life == Tip.Life && Old.Index == Tip.Index;
    });
    const int32 Latest = FMath::FloorToInt(Tip.Age / Interval);
    const bool bContinue = Last && Tip.Age >= Last->Age && Tip.Age - Last->Age <= .1f;
    const int32 First = bContinue ? FMath::FloorToInt(Last->Age / Interval) + 1 : Latest;
    for (int32 I = First; I <= Latest && Puffs.Num() < 48 * 20; ++I)
    {
        const float Lag = FMath::Max(0.f, Tip.Age - I * Interval);
        const FVector Origin = bContinue ? FMath::Lerp(Tip.Origin, Last->Origin, Lag / (Tip.Age - Last->Age)) : Tip.Origin;
        Puffs.Add(FPuff{Origin, Lag, I * Interval * 71.f + Tip.Index * 2.4f});
    }
}

void FFlightEquipmentFX::DrawWake(AActor& Pilot, FVector Eye)
{
    if (!Vapour.IsValid() && !Puffs.IsEmpty())
    {
        auto* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
        auto* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Trial/M_RocketWake.M_RocketWake"));
        if (!ensure(Plane && Material)) return;
        auto* Batch = NewObject<UInstancedStaticMeshComponent>(&Pilot);
        Batch->SetStaticMesh(Plane);
        Batch->SetMaterial(0, Material);
        Batch->SetNumCustomDataFloats(1);
        Batch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Batch->SetGenerateOverlapEvents(false);
        Batch->SetCanEverAffectNavigation(false);
        Batch->SetCastShadow(false);
        Batch->RegisterComponent();
        Vapour = Batch;
    }
    auto* Batch = Vapour.Get();
    if (!Batch) return;
    Clouds.Reset();
    Opacity.Reset();
    for (const auto& Puff : Puffs)
    {
        const float T = Puff.Age / 1.4f;
        const FVector Normal = (Eye - Puff.Origin).GetSafeNormal();
        if (Normal.IsNearlyZero()) continue;
        const FQuat Facing = FQuat(Normal, Puff.Spin + T) * FRotationMatrix::MakeFromZ(Normal).ToQuat();
        // Keep the three hot cores visible through the wake at chase distance.
        // A tight fresh trail expands only as it loses opacity.
        const double Width = .65 + 2.2*T;
        Clouds.Emplace(Facing, Puff.Origin, FVector(Width, Width, 1.));
        Opacity.Add(.28f * (1.f - T) * (1.f - T));
    }
    const int32 Count = Clouds.Num();
    if (Batch->GetInstanceCount() != Count)
    {
        Batch->ClearInstances();
        if (Count) Batch->AddInstances(Clouds, false, true, false);
    }
    else if (Count) Batch->BatchUpdateInstancesTransforms(0, Clouds, true, false, true);
    if (Count) Batch->SetCustomData(0, Count - 1, Opacity, true);
}

void FFlightEquipmentFX::FRocketMotion::Advance(const DorbitFlight::EncounterView& View, uint32 OwnerId,
    uint32 MapId, float Seconds)
{
    if (!OwnerId || !View.inFlight || View.inFlight > View.projectiles.size())
    {
        Reset();
        return;
    }
    const bool bSamePilot = Owner == OwnerId && Life == View.life && Map == MapId;
    if (!bSamePilot || Tick != View.campaign.tick)
    {
        // The authority ticks at 60 Hz and normally publishes every three ticks.
        // Snap on a long gap, a clock reset, or a change of pilot, life or map.
        const uint32 Delta = View.campaign.tick - Tick;
        Steps = bSamePilot && Delta <= 6 ? Delta : 0;
        if (Steps) Previous = Latest;
        Latest = View.projectiles;
        for (uint32 I = 0; I < View.inFlight; ++I)
            if (!Latest[I].tracks(View.contacts)) Latest[I] = {};
        Owner = OwnerId;
        Life = View.life;
        Map = MapId;
        Tick = View.campaign.tick;
        Blend = 0.f;
    }
    // Never predict beyond a received point, even when packets stall.
    Blend = FMath::Clamp(Blend + Seconds * 20.f, 0.f, 1.f);
}

FVector FFlightEquipmentFX::FRocketMotion::Sample(const DorbitFlight::RocketView& Shot, float& AgeTicks) const
{
    AgeTicks = Shot.age;
    const FVector End(Shot.position.x, Shot.position.y, Shot.position.z);
    if (!Steps || Blend >= 1.f) return End;
    // Resolution compacts the rack. Match the launch tick and original fan
    // slot, even when two salvos have the same target and encounter.
    for (const auto& Old : Previous)
    {
        if (Old.age + Steps != Shot.age || Old.target != Shot.target || Old.encounter != Shot.encounter ||
            Old.index != Shot.index || Old.count != Shot.count) continue;
        AgeTicks = FMath::Lerp(float(Old.age), AgeTicks, Blend);
        return FMath::Lerp(FVector(Old.position.x, Old.position.y, Old.position.z), End, Blend);
    }
    return End;
}

void FFlightEquipmentFX::Update(AFlightSector& Sector, UStaticMeshComponent& Hull, const DorbitFlight::EncounterView& View,
    FVector Eye, float Seconds, bool bReduceMotion, uint32 OwnerId, uint32 MapId)
{
    Parts.Reset();
    Heat.Reset();
    Glows.Reset();
    Glows.Camera = Eye;
    CaptionPosition.Reset();
    if (bReduceMotion || LastPilot != OwnerId || LastLife != View.life || LastMap != MapId)
    {
        LastPilot = OwnerId;
        LastLife = View.life;
        LastMap = MapId;
        Puffs.Reset();
        Trails.Reset();
    }
    for (auto& Puff : Puffs) Puff.Age += Seconds;
    Puffs.RemoveAllSwap([](const FPuff& Puff) { return Puff.Age >= 1.4f; });
    decltype(Trails) Next;
    const auto Tools = EquipmentFX::Tools(View);
    if (Tools && Hull.GetStaticMesh())
    {
        if (!bReduceMotion) Sweep += Seconds;
        Repair(Hull, Tools, bReduceMotion ? 0.f : Sweep);
    }
    else Sweep = 0.f;

    // Only the current live roster can draw. Retired rounds disappear on receipt.
    Motion.Advance(View, OwnerId, MapId, Seconds);
    if (View.inFlight <= View.projectiles.size())
    {
        for (uint32 I = 0; I < View.inFlight; ++I)
        {
            const auto& Shot = View.projectiles[I];
            CaptionPosition.Reset();
            if (!Shot.tracks(View.contacts)) continue;
            float AgeTicks;
            const auto Position = Motion.Sample(Shot, AgeTicks);
            const FVector Target = Sector.TargetPosition(Shot.target);
            Rocket(Position, Target, Shot.index, Shot.count, AgeTicks / 60.f, bReduceMotion);
            if (!bReduceMotion && CaptionPosition.IsSet())
            {
                const FVector Tip = CaptionPosition.GetValue();
                Next.Add(FTrail{View.campaign.tick - Shot.age, Shot.target, Shot.encounter, Shot.index,
                    Tip - (Target - Tip).GetSafeNormal() * 100., AgeTicks / 60.f});
                Emit(Next.Last());
            }
        }
    }

    Trails = MoveTemp(Next);
    DrawWake(*Hull.GetOwner(), Eye);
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
    if (Vapour.IsValid() && Vapour->GetInstanceCount()) Vapour->ClearInstances();
    Puffs.Reset();
    CaptionPosition.Reset();
    Trails.Reset();
    Sweep = 0.f;
    Motion.Reset();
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
    const DorbitFlight::RocketView Shot{{}, 2, 4, 17, 1, 3};
    auto& Unit = View.contacts[1];
    Unit.id = 2;
    Unit.life = 4;
    TestTrue(TEXT("Render the original target"), Shot.tracks(View.contacts));
    Unit.returning = 1;
    TestFalse(TEXT("Skip a retreating target"), Shot.tracks(View.contacts));
    Unit.returning = 0;
    ++Unit.life;
    TestFalse(TEXT("Never chase a replacement life"), Shot.tracks(View.contacts));
    FFlightEquipmentFX::FRocketMotion Motion;
    View.rescue = 0;
    Unit.life = 4;
    View.campaign.tick = 320;
    View.inFlight = 2;
    View.projectiles[0] = View.projectiles[1] = Shot;
    View.projectiles[0].age += 180;
    View.projectiles[0].position.x = 9000.f;
    Motion.Advance(View, 8, 0, .025f);
    View.inFlight = 1;
    auto& Round = View.projectiles[0];
    Round = View.projectiles[1];
    View.projectiles[1] = {};
    View.campaign.tick += 3;
    Round.age += 3;
    Round.position.x = 750.f;
    Motion.Advance(View, 8, 0, .025f);
    float Age;
    TestTrue(TEXT("A compacted fan round blends from its own previous position and age"),
        Motion.Sample(Round, Age).X == 375. && Age == 18.5f);
    auto Other = Round;
    ++Other.index;
    TestTrue(TEXT("A sibling never borrows the path"), Motion.Sample(Other, Age).X == 750. && Age == 20.f);
    Other = Round;
    ++Other.encounter;
    TestTrue(TEXT("A replacement life never borrows the path"), Motion.Sample(Other, Age).X == 750.);
    Motion.Advance(View, 8, 0, .1f);
    TestTrue(TEXT("A stalled stream holds at the newest point"), Motion.Sample(Round, Age).X == 750. && Age == 20.f);
    View.campaign.tick += 3;
    Round.age += 3;
    Round.position.x = 1500.f;
    ++View.life;
    Motion.Advance(View, 8, 0, .025f);
    TestTrue(TEXT("A new pilot life snaps immediately"), Motion.Sample(Round, Age).X == 1500.);
    View.campaign.tick += 3;
    Round.age += 3;
    Round.position.x = 2250.f;
    Motion.Advance(View, 0, 0, .025f);
    TestTrue(TEXT("Solo uses the current simulation tick"), Motion.Sample(Round, Age).X == 2250. && Age == 26.f);
    Motion.Advance(View, 8, 0, .025f);
    View.inFlight = 0;
    Motion.Advance(View, 8, 0, .025f);
    TestTrue(TEXT("Resolution drops the interpolation history"), !Motion.Owner && !Motion.Steps);
    TestTrue(TEXT("Kite stays on the supplied path"), Spread(FQuat::Identity,0,1,.25f,14000.).IsZero());
    TestTrue(TEXT("Rook separates"), Spread(FQuat::Identity,0,5,.25f,14000.).Size() > 100.);
    TestTrue(TEXT("Fan converges"), Spread(FQuat::Identity,0,5,.25f,0.).IsZero());
    const auto Mid = Spread(FQuat::Identity,0,3,.8f,14400.);
    const auto OtherLane = Spread(FQuat::Identity,1,3,.8f,14400.);
    TestTrue(TEXT("A 280 m launch still has distinct lanes after the initial bend"),
        FVector::Dist(Mid, OtherLane) > 800. && Mid.X == 0.);
    TestTrue(TEXT("Closing range narrows the fan"), Spread(FQuat::Identity,0,3,1.5f,2500.).Size() < Mid.Size());
    TestTrue(TEXT("Short shot stays inside approach cone"), Spread(FQuat::Identity,0,3,.1f,100.).Size() <= 12.01);
    FFlightEquipmentFX FX;
    FX.Rocket({}, {14400.,0.,0.}, 0, 3, .8f, false);
    TestTrue(TEXT("Caption follows the rendered lane"), FX.CaptionPosition.GetValue().Equals(Mid));
    FX.Trails.Add({12, 2, 1, 0, FVector::ZeroVector, 0.f});
    FX.Emit({12, 2, 1, 0, FVector(1000.,0.,0.), .08f});
    TestTrue(TEXT("Low frame rate fills the segment"), FX.Puffs.Num() == 2 &&
        FX.Puffs[0].Origin.X < FX.Puffs[1].Origin.X && FX.Puffs[1].Origin.X < 1000.);
    FX.Emit(FX.Trails[0]);
    TestEqual(TEXT("Repeated samples add no smoke"), FX.Puffs.Num(), 2);
    FX.Clear();
    TestTrue(TEXT("Reset retires smoke and caption"), !FX.HasWake() && !FX.CaptionPosition.IsSet());
    FX.Rocket({}, {14400.,0.,0.}, 0, 3, .8f, true);
    TestTrue(TEXT("Reduced motion has no bend or smoke"), FX.CaptionPosition.GetValue().IsZero() && !FX.HasWake());
    return true;
}
#endif
