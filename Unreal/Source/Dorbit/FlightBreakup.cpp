#include "FlightBreakup.h"
#include "FlightSector.h"
#include "FlightPilot.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Scalability.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

void FlightBreakup::FBatch::Flush(UInstancedStaticMeshComponent& Mesh)
{
    const int32 Count = Poses.Num();
    if (Count != Mesh.GetInstanceCount())
    {
        Mesh.ClearInstances();
        if (Count) Mesh.AddInstances(Poses, false, true, false);
    }
    else if (Count) Mesh.BatchUpdateInstancesTransforms(0, Poses, true, false, true);
    if (Count) Mesh.SetCustomData(0, Count - 1, Data, true);
    Poses.Reset();
    Data.Reset();
}

void AFlightSector::StartBreakup(uint32 Id)
{
    auto* Hull = Contacts[Id - 1].Get();
    const UStaticMesh* Mesh = Hull->GetStaticMesh();
    if (!Mesh) return;
    const auto Kind = DorbitFlight::Species(ContactModels[Id - 1]);
    const int32 Slot = Blasts.Start(Id, Kind, Hull->GetComponentTransform(), Mesh->GetBounds().BoxExtent, ++BlastIndex);
    const auto& Blast = Blasts.Slots[Slot];
    auto* Wreck = Wrecks[Slot].Get();
    Wreck->SetVisibility(Blast.bBoss);
    if (Blast.bBoss)
    {
        Wreck->SetStaticMesh(Hull->GetStaticMesh());
        Wreck->SetCustomPrimitiveDataFloat(0, .66f);
        Wreck->SetCustomPrimitiveDataFloat(1, Kind == DorbitFlight::Species::Harbinger ? 1.f : 0.f);
        Wreck->SetWorldTransform(Blast.Pose);
    }
}

void AFlightSector::ClearCombatFX()
{
    ClearPulse();
    Blasts.Reset();
    Leaks.Reset();
    PilotVent = 0.f;
    BlastLight->SetIntensity(0.f);
    Clouds->ClearInstances();
    Embers->ClearInstances();
    for (auto& Shards : Shrapnel) Shards->ClearInstances();
    for (auto& Wreck : Wrecks) Wreck->SetVisibility(false);
    for (auto& Flare : Flares) Flare->SetVisibility(false);
}

void AFlightSector::UpdateBreakup(float DeltaSeconds)
{
    using namespace FlightBreakup;
    auto* PC = GetWorld()->GetFirstPlayerController();
    if (!PC || !PC->PlayerCameraManager) return;
    const auto* Pilot = Cast<AFlightPilot>(PC->GetPawn());
    if (!Pilot) return;
    const FVector Eye = PC->PlayerCameraManager->GetCameraLocation();
    const FVector Right = PC->PlayerCameraManager->GetCameraRotation().RotateVector(FVector::RightVector);
    const int32 Quality = Scalability::GetEffectsQualityDirect(true);
    const bool bLow = Quality == 0 || bReduceMotion;
    const auto Puff = [&](FVector Centre, double Width, float T, int32 Seed, float Heat,
                          FVector Offset = FVector::ZeroVector, double Fireball = 0.)
    {
        if (T < 0.f || T >= 1.f) return;
        // A nearby lobe must not turn every layer into a full-screen pass.
        const double Range = FVector::Dist(Eye, Centre);
        if (Range <= 100.) return;
        Width = FMath::Min(Width, Range*1.12);
        const FQuat View = FRotationMatrix::MakeFromZX(Eye - Centre, Right).ToQuat();
        const FQuat Roll(FVector::UpVector, Seed * 2.4 + (bReduceMotion ? 0. : T * .58));
        const FQuat Facing = View * Roll;
        SmokeBatch.Poses.Emplace(Facing, Centre, FVector(Width * .01, Width * .0088, 1.));
        // All lobes cool around the same projected ignition point.
        const double Scale = Fireball > 0. ? 1./Fireball : 0.;
        const FVector Local = Facing.UnrotateVector(Offset) * (2.*Scale);
        SmokeBatch.Data.Append({T, float(Seed % 997), Heat, float(Local.X), float(Local.Y), float(Width*Scale)});
    };
    const auto Spark = [&](FVector Tip, FVector Direction, double Length, double Width, float Heat)
    {
        Heat *= float(FMath::SmoothStep(260., 610., FVector::Dist(Eye, Tip)));
        if (Heat <= 0.f) return;
        SparkBatch.Poses.Emplace(FRotationMatrix::MakeFromXZ(Direction, Eye - Tip).ToQuat(),
            Tip - Direction * (.5 * Length), FVector(Length * .01, Width * .01, 1.));
        SparkBatch.Data.Add(Heat);
    };

    // Each rupture emits from one of two fixed shoulders. Detached puffs
    // retain their world pose as the ship rolls, turns or outruns them.
    const auto& View = Pilot->Combat.View;
    const auto Vent = [&](uint32 Id, uint32 Life, const UStaticMeshComponent& Hull, double Fraction, float& Next)
    {
        const UStaticMesh* Mesh = Hull.GetStaticMesh();
        if (!Mesh || !Hull.IsVisible() || Fraction <= 0. || Fraction >= .35 ||
            FVector::DistSquared(Eye, Hull.GetComponentLocation()) > FMath::Square(70000.)) return;
        if (TimeInFlight < Next) return;
        const int32 Seed = ++LeakIndex;
        FRandomStream Random(Seed);
        Next = TimeInFlight + Random.FRandRange(.085f,.17f) * (bLow ? 1.9f : 1.f);
        const auto Bounds = Mesh->GetBounds();
        const auto& Pose = Hull.GetComponentTransform();
        const double Side = Random.FRand() < .7f ? 1. : -1.;
        const FVector Origin = Pose.TransformPosition(Bounds.Origin + Bounds.BoxExtent * FVector(-.57, Side*.49, .43));
        const float Size = float((Bounds.BoxExtent * Pose.GetScale3D()).GetMax()) * (Id ? 1.f : .75f);
        const FVector Drift = Pose.TransformVectorNoScale(FVector(-1.3, Side*.35, .63)) * Size;
        if (Leaks.Num() == TrailLimit) Leaks.RemoveAt(0, 1, EAllowShrinking::No);
        Leaks.Add({Id, Life, Origin, Drift, TimeInFlight, Size, Seed});
    };
    const auto MaxHull = View.skills.hull(DorbitFlight::ShipCatalog[View.yard.active].hull);
    Vent(0, View.life, *Pilot->HullMesh, View.pilotHull / MaxHull, PilotVent);
    for (int32 I = 0; I < Motion.Num(); ++I)
    {
        auto& Flow = Motion[I];
        if (Flow.bActive) Vent(I+1, Flow.Life, *Contacts[I], Flow.Health, Flow.NextVent);
    }
    for (int32 I = Leaks.Num() - 1; I >= 0; --I)
    {
        const auto& Leak = Leaks[I];
        const float T = (TimeInFlight - Leak.Start) / .86f;
        const bool bLive = Leak.Id ? Motion.IsValidIndex(Leak.Id - 1) && Motion[Leak.Id-1].bActive &&
            Motion[Leak.Id-1].Life == Leak.Life && Motion[Leak.Id-1].Health < .35 :
            View.life == Leak.Life && Pilot->HullMesh->IsVisible() && View.pilotHull > 0 && View.pilotHull < MaxHull*.35;
        if (!bLive || T >= 1.f)
        {
            Leaks.RemoveAtSwap(I, 1, EAllowShrinking::No);
            continue;
        }
        const FVector Centre = Leak.Position + Leak.Velocity * (T * (bReduceMotion ? .42 : 1.));
        Puff(Centre, Leak.Size * (.36 + 1.15*T), T, Leak.Seed, 0.f);
        if (T > .29f || bReduceMotion || Leak.Seed % 3 == 0) continue;
        FRandomStream Random(Leak.Seed);
        for (int32 J = 0; J < (bLow ? 2 : 5); ++J)
        {
            const FVector Velocity = Leak.Velocity * Random.FRandRange(1.7,3.8) + Random.VRand() * Leak.Size * 2.;
            const double Scale = Leak.Id ? 1. : .45;
            Spark(Leak.Position + Velocity*(T*Scale), Velocity.GetSafeNormal(), .2*Leak.Size*Scale,
                .033*Leak.Size*Scale, 1.f-T/.29f);
        }
    }

    Blasts.Advance(DeltaSeconds);
    float Power = 0.f;
    FVector LightPosition = FVector::ZeroVector;
    float Radius = 0.f;
    for (int32 Slot = 0; Slot < Capacity; ++Slot)
    {
        const auto& Blast = Blasts.Slots[Slot];
        auto* Wreck = Wrecks[Slot].Get();
        auto* Flare = Flares[Slot].Get();
        const float Age = Blast.Age;
        const float Since = Age - Blast.Delay();
        Wreck->SetVisibility(Blast.Id && Blast.bBoss && Since < .085f);
        if (!Blast.Id)
        {
            Flare->SetVisibility(false);
            continue;
        }
        const double Span = Blast.Span;
        const auto At = [&](double X, double Y, double Z)
        {
            return Blast.Pose.GetLocation() + Blast.Pose.TransformVectorNoScale(Blast.Extent * FVector(X,Y,Z));
        };
        const FVector Centre = Blast.Pose.GetLocation();
        const FVector Front = (Eye - Centre).GetSafeNormal();
        const int32 Seed = Blast.Seed * 37;
        bool bLit = false;
        const auto FlashAt = [&](FVector Point, float Time, double Diameter, bool bMain = false)
        {
            if (Time < 0.f || Time >= .34f) return;
            const double Range = FVector::Dist(Eye, Point);
            if (Range < 340.) return;
            bLit = true;
            const double Expand = FMath::Sqrt(Time/.34);
            const double Width = FMath::Min(Range*1.25, Diameter * (bMain ? 1.22+.48*Expand : .25+1.4*Expand));
            const FQuat Facing = FRotationMatrix::MakeFromZX(Eye - Point, Right).ToQuat();
            Flare->SetWorldTransform(FTransform(Facing, Point, FVector(Width*.01,Width*(bMain ? .0065 : .01),1.)));
            auto* Surface = CastChecked<UMaterialInstanceDynamic>(Flare->GetMaterial(0));
            Surface->SetScalarParameterValue(TEXT("Age"), Time/.34f);
            Surface->SetScalarParameterValue(TEXT("Peak"), bMain ? (bLow ? .22f : Quality == 1 ? .55f : 1.f) : 0.f);
        };
        if (Blast.bBoss)
        {
            for (int32 I = 0; I < 4; ++I)
            {
                const float T = Age - .155f*I;
                // Lift the card to the visible side of the hull so the
                // middle two ruptures aren't buried by the opaque wreck.
                const FVector Site = At(.72-.46*I, I%2 ? -.24 : .24, I%2 ? -.14 : .45);
                const FVector Breach = Centre + FVector::VectorPlaneProject(Site-Centre, Front) + Front*(Span*.46);
                Puff(Breach, Span*(.2+.49*FMath::Sqrt(FMath::Max(0.f,T))), T/1.26f, Seed+I, .96f);
                if (!bReduceMotion && Since < 0.f) FlashAt(Breach, T, Span*.53);
            }
        }
        if (Since < 0.f)
        {
            Flare->SetVisibility(bLit);
            continue;
        }

        const double Diameter = Blast.VisibleDiameter(FVector::Dist(Eye, Centre));
        if (!bReduceMotion) FlashAt(Centre + Front*(Span*.19), Since, Diameter, true);
        const float Intensity = LightPower(Since, Blast.bBoss, Blast.bHeavy, Quality, bReduceMotion);
        if (Intensity > Power)
        {
            Power = Intensity;
            Radius = float(FMath::Min(46000., FMath::Max(Span*6., Diameter*2.7)));
            LightPosition = Centre + Front*(Span*.32) + FVector::UpVector*(Span*.43);
        }

        // The soot collar silhouettes the short fighter flash in daylight.
        if (!Blast.bHeavy && Since < .8f)
        {
            const FVector Across = FVector::CrossProduct(Front, Right).GetSafeNormal();
            const FVector Along = FVector::CrossProduct(Across, Front);
            const int32 Puffs = bLow ? 6 : 10;
            const double Wave = FMath::Sqrt(FMath::Min(1.f, Since/.42f));
            for (int32 I = 0; I < Puffs; ++I)
            {
                const double Angle = I*(2.*PI/Puffs) + .47*Seed;
                const FVector Rim = Along*FMath::Cos(Angle) + Across*FMath::Sin(Angle);
                const double Swirl = FMath::Sin(2.4*I + Seed);
                const FVector Point = Centre + Rim*Diameter*(.17+(.33+.035*Swirl)*Wave);
                Puff(Point, Diameter*(.31+.33*Wave+.075*Swirl), Since/.8f, Seed+24+I, 0.f);
            }
        }
        // A fast central ignition, lobes of rolling gas, then a late
        // drive rupture. All ages are local to the original kill pose.
        FRandomStream Random(1203 + Seed);
        const int32 Count = bLow ? 4 : Blast.bBoss ? 10 : Blast.bHeavy ? 7 : 5;
        for (int32 I = 0; I < Count; ++I)
        {
            const float T = Since - I * .021f;
            const float Life = Blast.bBoss ? 3.45f : Blast.bHeavy ? 2.98f : 2.2f;
            const float Expand = FMath::Sqrt(FMath::Clamp(T/(Blast.bBoss ? .47f : .23f), 0.f, 1.f));
            const FVector Drift = Random.VRand() * Diameter * (.08 + .16*Expand + .062*T);
            const double Fireball = Diameter * (.24+.78*Expand+.035*T);
            const double Width = Fireball * (I ? Random.FRandRange(.69,.98) : 1.21);
            const FVector Offset = I ? Drift : FVector::ZeroVector;
            Puff(Centre + Offset, Width, T/Life, Seed+5+I, bReduceMotion ? .72f : I ? .87f : 1.f,
                 Offset, Blast.bBoss ? Fireball : 0.);
        }
        if (Blast.bHeavy)
        {
            for (int32 I = 0; I < (Blast.bBoss ? 2 : 1); ++I)
            {
                const float T = Since - (Blast.bBoss ? .78f + .69f*I : .72f);
                const double Drift = Blast.bBoss ? 1. : 1.47;
                const FVector Drive = At(-.84*Drift, (I ? -.8 : .8)*Drift, .26) + Front * (.31*Span);
                Puff(Drive, Span*(.33 + 1.28*FMath::Sqrt(FMath::Max(T,0.f))), T/2.5f, Seed+20+I, 1.f);
                if (!bReduceMotion) FlashAt(Drive, T, Span*.89);
            }
        }
        Flare->SetVisibility(bLit);
        const float Scatter = Since * (bReduceMotion ? .26f : 1.f);
        const float Fade = 1.f-FMath::SmoothStep(Blast.bBoss ? 2.f : 1.1f, Blast.Duration()-Blast.Delay(), Since);
        const int32 Pieces = bLow ? 4 : Blast.bBoss ? 14 : Blast.bHeavy ? 10 : 6;
        for (int32 J = 0; J < 3; ++J)
        {
            auto& Batch = PlateBatch[J];
            const double MeshSpan = 2.*Shrapnel[J]->GetStaticMesh()->GetBounds().BoxExtent.GetMax();
            for (int32 I = 0; I < Pieces; ++I)
            {
                const FVector Direction = Random.VRand();
                const FVector Point = Centre + Direction * Span * (.19 + Scatter*Random.FRandRange(.46,1.32));
                const FQuat Spin(Random.VRand(), Random.FRandRange(0.,6.) + Scatter*Random.FRandRange(-7.,7.));
                const double Width = Span * Random.FRandRange(.031,.135) * Fade * FMath::SmoothStep(300.,760.,FVector::Dist(Eye,Point));
                Batch.Poses.Emplace(Spin, Point, FVector(FMath::Max(.0001, Width/MeshSpan)));
                Batch.Data.Add(1.f-FMath::SmoothStep(.04f,float(Random.FRandRange(.87,1.47)),Since));
            }
        }
        if (bReduceMotion || Since > 2.36f) continue;
        // Damped streaks and coasting cinders share the original 80 slots.
        // Keep their streams independent of debris counts and quality.
        FRandomStream Spray(731 + Seed);
        const double Unit = FMath::Min(Diameter, FVector::Dist(Eye,Centre)*.89);
        const int32 Divisor = bLow ? 4 : Quality == 1 ? 2 : 1;
        const int32 CountHot = Since < .85f ? Streaks/Divisor : 0;
        for (int32 I = 0; I < CountHot; ++I)
        {
            const FVector Dir = Spray.VRand();
            const float T = Since - Spray.FRandRange(0.f,.20f);
            const float AgeRatio = T / Spray.FRandRange(.41f,.65f);
            const double Speed = Spray.FRandRange(.86,2.22);
            const double Tail = Spray.FRandRange(.08,.31);
            const double Width = Spray.FRandRange(.012,.026);
            if (T < 0.f || AgeRatio >= 1.f) continue;
            const double Travel = .04 + T*Speed/(1.+.62*T);
            const double Length = FMath::Min(Travel, Tail*(1.-.78*AgeRatio));
            Spark(Centre+Dir*(Unit*Travel), Dir, Unit*Length, Unit*Width, 1.f-AgeRatio);
        }
        FRandomStream Ash(415 + Seed);
        for (int32 I = 0; I < Cinders/Divisor; ++I)
        {
            const FVector Dir = Ash.VRand();
            const float T = Since - Ash.FRandRange(.04f,.16f);
            const float AgeRatio = T / Ash.FRandRange(1.38f,2.2f);
            const double Speed = Ash.FRandRange(.055,.54);
            const double Width = Unit * Ash.FRandRange(.012,.032) * (1.-.5*AgeRatio);
            if (T < 0.f || AgeRatio >= 1.f) continue;
            const FVector P = Centre + Dir * (Unit*(.065 + Speed*T/(1.+.83*T)));
            const float Heat = (1.f-AgeRatio) * float(FMath::SmoothStep(260.,610.,FVector::Dist(Eye,P)));
            if (Heat <= 0.f) continue;
            SparkBatch.Poses.Emplace(FRotationMatrix::MakeFromZ(Eye-P).ToQuat(), P, FVector(Width*.01));
            SparkBatch.Data.Add(-Heat);
        }
    }
    if (Power > 0.f)
    {
        BlastLight->SetWorldLocation(LightPosition);
        BlastLight->SetAttenuationRadius(Radius);
    }
    BlastLight->SetIntensity(Power);
    SmokeBatch.Flush(*Clouds);
    SparkBatch.Flush(*Embers);
    for (int32 I = 0; I < 3; ++I) PlateBatch[I].Flush(*Shrapnel[I]);
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDorbitBreakupTest, "Dorbit.Flight.Breakup",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FDorbitBreakupTest::RunTest(const FString& Parameters)
{
    using namespace FlightBreakup;
    using S = DorbitFlight::Species;
    TestTrue(TEXT("Peak light decays and respects quality and motion"),
        LightPower(.03f,true,true,3,false) > LightPower(.22f,true,true,3,false) &&
        LightPower(.52f,true,true,3,false) == 0.f && LightPower(0.f,true,true,3,true) == 0.f &&
        LightPower(0.f,true,true,0,false) == 0.f);
    FPool Pool;
    const FVector Offset(900.,720.,10.);
    FTransform Pose(FQuat::Identity, Offset, FVector(5.5));
    const int32 Boss = Pool.Start(8, S::Harbinger, Pose, FVector(640.,390.,200.), 1);
    const auto& Flagship = Pool.Slots[Boss];
    TestTrue(TEXT("Blast covers the scaled long axis"), Flagship.Span == 7040. &&
        Flagship.Diameter() >= 1.5 * Flagship.Span && Flagship.Delay() > .5f);
    Pose = FTransform::Identity;
    Pool.Advance(.22f);
    const int32 Fighter = Pool.Start(2, S::Scout, Pose, FVector(180.,250.,90.), 2);
    const int32 Heavy = Pool.Start(3, S::Heavy, Pose, FVector(630.,300.,250.), 3);
    TestTrue(TEXT("Overlapping kills have independent poses and clocks"),
        Flagship.Pose.GetLocation().Equals(Offset) && Flagship.Age > .2f &&
        Pool.Slots[Fighter].Age == 0.f && Pool.Slots[Fighter].Id == 2 && Pool.Slots[Heavy].Id == 3);
    TestTrue(TEXT("Fighter pops before heavy secondary"), !Pool.Slots[Fighter].bHeavy &&
        Pool.Slots[Heavy].bHeavy && Pool.Slots[Fighter].Diameter() < Pool.Slots[Heavy].Diameter());
    TestTrue(TEXT("Distant fighter remains legible and smaller than heavy"),
        Pool.Slots[Fighter].VisibleDiameter(28000.) > 2800. &&
        Pool.Slots[Fighter].VisibleDiameter(28000.) < Pool.Slots[Heavy].VisibleDiameter(28000.) &&
        Pool.Slots[Fighter].VisibleDiameter(31000.) == Pool.Slots[Fighter].VisibleDiameter(80000.));
    for (int32 I = 0; I < 24; ++I)
    {
        Pool.Advance(.02f);
        const int32 Slot = Pool.Start(4, S::ShieldDrone, Pose, FVector(220.), I);
        TestTrue(TEXT("Bounded slot"), Slot >= 0 && Slot < Capacity);
    }
    TestEqual(TEXT("Drone churn preserves the boss"), Flagship.Id, 8u);
    Pool.Advance(5.f);
    for (const auto& Blast : Pool.Slots) TestEqual(TEXT("Smoke expires"), Blast.Id, 0u);
    Pool.Start(1, S::Heavy, Pose, FVector(520.), 1);
    Pool.Reset();
    for (const auto& Blast : Pool.Slots) TestEqual(TEXT("Sector reset"), Blast.Id, 0u);
    return true;
}
#endif
