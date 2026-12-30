#include "FlightSector.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "FlightAlienDrive.h"
#include "Misc/AutomationTest.h"
#endif
#include "Encounter.h"
#include "SectorRoutes.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace FlightSites
{
namespace Jobs = DorbitFlight::RollCall;
namespace Attack = DorbitFlight::Assault;

constexpr auto Sphere = TEXT("/Engine/BasicShapes/Sphere.Sphere");
constexpr auto Frame = TEXT("Kit0394659ff");
constexpr auto Steel = TEXT("Kit08495a7ff");
constexpr auto Pearl = TEXT("Kit0c4cbd0ff");
constexpr auto Brass = TEXT("Kit0d99642ff");
constexpr auto Rust = TEXT("Kit0b24628ff");
constexpr auto Ice = TEXT("Kit050ffe680");
constexpr auto Fin = TEXT("HullFin");
constexpr auto Fire = TEXT("Kit0ff682780");
constexpr auto Amber = TEXT("Kit0ffe7a480");
constexpr auto Barrel = TEXT("Kit18495a7ff");
constexpr auto Collar = TEXT("Kit1171f30ff");
constexpr auto Band = TEXT("Kit147eaff80");
constexpr auto Shoulder = TEXT("Kit3c4cbd0ff");
const FLinearColor Crimson(1.f,.036f,.085f);
const FLinearColor Blue(.08f,.75f,1.f);

FVector At(const DorbitFlight::Vector& Point)
{
    return FVector(Point.x, Point.y, Point.z);
}

// The cooked landmark kit is a metre wide. Model offsets and dimensions
// below are in metres, but the site origins come from the flight rules in cm.
struct FKit
{
    TMap<FString, TArray<FTransform>> Batches;
    FVector Origin = FVector::ZeroVector;
    FQuat Orientation = FQuat::Identity;

    void Part(const TCHAR* Mesh, FVector Offset, FVector Dimensions, FQuat Turn = FQuat::Identity)
    {
        Batches.FindOrAdd(Mesh).Emplace(Orientation * Turn, Origin + Orientation.RotateVector(Offset * 100.), Dimensions);
    }

    void Spar(const TCHAR* Mesh, FVector A, FVector B, double Width)
    {
        Part(Mesh, (A + B) * .5, FVector((B-A).Size(), Width, Width), (B-A).ToOrientationQuat());
    }
};

// Hull-local origins in cm, kit sizes in metres. Keep both silhouettes
// inside their shield ellipsoids, clear of the forward guns and aft jets.
void Projectors(FKit& Kit, bool bCommand)
{
    if (bCommand)
    {
        // The crest follows the sloping spine. Each shoulder carries a swept
        // barrier vane with a hot slot recessed into its outboard face.
        Kit.Origin = FVector(-83., 0., 154.);
        Kit.Orientation = FQuat(FVector::RightVector, .28);
        Kit.Part(Frame, {0,0,0}, {3.84,1.30,.72});
        Kit.Part(Rust, {-.93,0,.39}, {1.70,1.14,.12});
        Kit.Part(Rust, {.94,0,.36}, {1.86,1.10,.14});
        Kit.Part(Frame, {-.91,0,.46}, {1.31,.24,.05});
        Kit.Part(Fire, {-.91,0,.49}, {1.08,.07,.025});
        for (double Side : {-1., 1.})
        {
            Kit.Origin = FVector(-110., Side * 222., 70.);
            Kit.Orientation = FQuat(FVector::ForwardVector, -Side * .73) * FQuat(FVector::RightVector, -.73);
            const FQuat Up(FVector::ForwardVector, UE_DOUBLE_HALF_PI);
            Kit.Part(Frame, {0,0,.48}, {2.71,1.27,1.51});
            Kit.Part(Steel, {0,0,.86}, {2.86,1.43,.22});
            Kit.Part(Fin, {-.10,-Side*.16,2.04}, {5.36,3.31,4.0}, Up);
            Kit.Part(Fin, {-.13,0,1.77}, {5.68,2.92,5.10}, Up);
            Kit.Part(Frame, {0,Side*.42,1.99}, {.55,.17,1.58});
            Kit.Part(Fire, {.08,Side*.51,2.02}, {.11,.05,1.30});
        }
        return;
    }

    // Four bowed ribs tie the emitter to the hull. Leave the space between
    // them open so the slim core shows through from both ends of a pass.
    Kit.Origin = FVector(-55., 0., 0.);
    Kit.Part(Collar, {0,0,0}, {.91,.91,1.05});
    Kit.Part(Band, {0,0,0}, {.28,.28,3.10});
    for (double Side : {-1., 1.})
    {
        Kit.Orientation = FQuat::Identity;
        Kit.Part(Barrel, {0,0,Side*.5}, {1.12,1.12,.25});
        Kit.Part(Collar, {0,0,Side*.69}, {.48,.48,.21});
        Kit.Part(Collar, {0,0,Side*1.31}, {.45,.45,.17});
        Kit.Part(Collar, {0,0,Side*1.52}, {.69,.69,.29});
        Kit.Part(Barrel, {0,0,Side*1.69}, {.48,.48,.13});
        for (int32 I = 0; I < 4; ++I)
        {
            Kit.Orientation = FQuat(FVector::UpVector, (I + .5) * UE_DOUBLE_HALF_PI);
            Kit.Spar(Frame, {.28,0,Side*.24}, {.54,0,Side*.63}, .24);
            Kit.Spar(Frame, {.39,0,Side*.48}, {.69,0,Side*.86}, .16);
            Kit.Spar(Frame, {.69,0,Side*.81}, {.66,0,Side*1.23}, .14);
            Kit.Spar(Frame, {.68,0,Side*1.18}, {.24,0,Side*1.53}, .13);
        }
    }
}

void WardenVents(FKit& Kit)
{
    // Match the aft belly facet from (-254.64, -126.11) to
    // (28.52, -174.24) in local X/Z cm. Leave the centre seam exposed.
    Kit.Origin = FVector(-110., 0., -150.70);
    Kit.Orientation = FQuat(FVector::RightVector, .16839);
    const FQuat Louver(FVector::RightVector, -.34);
    for (double Side : {-1., 1.})
    {
        const double Y = Side * .385;
        Kit.Part(TEXT("Kit0171f30ff"), {0,Y,-.02}, {1.86,.62,.08});
        for (int32 I = -2; I <= 2; ++I)
            Kit.Part(Steel, {I*.33,Y,-.09}, {.18,.49,.07}, Louver);
    }
}

void MothershipEmitter(FKit& Kit)
{
    // The light occupies X 219..308, Y +/-115.4 cm on the forward casing.
    // Brace its edges on the radial shell and split the outer rail around
    // the centre crystal. Nothing passes across the emissive face.
    Kit.Origin = FVector(263.33, 0., -120.64);
    Kit.Part(Frame, {-.515,0,-.025}, {.07,2.50,.11});
    for (double Side : {-1., 1.})
    {
        Kit.Part(Frame, {.51,Side*.81,-.025}, {.07,.87,.11});
        Kit.Part(Steel, {0,Side*1.305,-.05}, {1.05,.16,.17});
        Kit.Spar(Steel, {-.55,Side*.91,-.045}, {-.95,Side*.67,.14}, .105);
    }
}

void Emitter(FKit& Kit, bool bWreck, bool bStrained)
{
    const auto Lamp = bWreck ? Fire : bStrained ? Amber : Ice;
    Kit.Part(Collar, FVector::ZeroVector, {7,7,22});
    for (double Z : {-8.,-3.,2.,9.}) Kit.Part(Barrel, {0,0,Z}, {8.4,8.4,1.4});
    Kit.Part(Shoulder, {0,0,13}, {7.4,7.4,4});
    Kit.Part(bWreck ? TEXT("Kit1ff682780") : bStrained ? TEXT("Kit1ffe7a480") : Band, {0,0,5.6}, {7.3,7.3,2.4});
    Kit.Part(Barrel, {0,0,-17}, {1.3,1.3,12});
    for (int32 I = 0; I < 4; ++I)
    {
        Kit.Orientation = FQuat(FVector::UpVector, I * UE_DOUBLE_HALF_PI + .2);
        Kit.Part(Frame, {9,0,0}, {12,1.3,1.3});
        Kit.Spar(Brass, {3,0,-9}, {14,0,0}, .7);
        Kit.Part(Pearl, {4.2,0,-6}, {.8,2.6,7});
        Kit.Part(Frame, {4.65,0,-6}, {.2,2.1,4.6});
        for (int32 J = 0; J < 3; ++J)
            Kit.Part(Lamp, {4.8,0,-7.3 + J*1.3}, {.16,1.6,.5});
    }
    for (int32 I = 0; I < 20; ++I)
    {
        if (bWreck && ((I >= 2 && I <= 5) || I == 11 || I == 12 || I == 17)) continue;
        Kit.Orientation = FQuat(FVector::UpVector, I * UE_DOUBLE_TWO_PI / 20.);
        Kit.Part(I % 5 ? Pearl : Rust, {16,0,0}, {2,4.7,3.6});
        // Dark recess, short lens, service rails and clamp pairs break
        // up the otherwise continuous light band at approach distance.
        Kit.Part(Frame, {17.04,0,0}, {.18,4.35,1.42});
        Kit.Part(Lamp, {17.16,0,0}, {.12,3.26,.48});
        for (double Side : {-1.,1.})
        {
            Kit.Part(Steel, {16,0,Side*1.83}, {1.38,4.3,.14});
            Kit.Part(Frame, {16,Side*1.88,1.96}, {1.48,.26,.18});
            Kit.Part(Brass, {17.14,Side*1.92,.02}, {.22,.18,1.3});
        }
        if (!(I % 5))
        {
            Kit.Part(Frame, {16,0,2.1}, {1.32,2.6,.5});
            Kit.Part(Amber, {16,0,2.4}, {.85,1.88,.18});
        }
    }
}

void Rescue(FKit& Kit, int32 Step)
{
    Kit.Origin = At(Jobs::Signals[Step]);
    if (!Step)
    {
        Kit.Part(Barrel, FVector::ZeroVector, {9,9,16});
        Kit.Part(TEXT("Kit3eba640ff"), {0,0,9}, {14,14,3});
        Kit.Part(Band, {0,0,10.6}, {8,8,.6});
        for (double Side : {-1.,1.})
        {
            Kit.Part(TEXT("Kit0468b9bf2"), {0,Side*13,0}, {8,18,1});
            Kit.Part(Fire, {0,Side*22,0}, {9,1,2});
            for (int32 I = 1; I < 5; ++I)
                Kit.Part(Frame, {0,Side*(4.+I*3.6),0}, {8.1,.26,1.1});
        }
        return;
    }
    const FQuat Tilt(FVector::ForwardVector, .7);
    Kit.Orientation = Tilt;
    Kit.Part(Shoulder, FVector::ZeroVector, {8,8,11});
    Kit.Part(TEXT("Kit150ffe680"), {0,0,6}, {5,5,2});
    Kit.Part(TEXT("Kit1b24628ff"), {0,0,-5}, {9,9,2});
    for (int32 I = 0; I < 6; ++I)
    {
        Kit.Orientation = Tilt * FQuat(FVector::UpVector, I * UE_DOUBLE_TWO_PI / 6.);
        Kit.Part(Fire, {3.8,0,0}, {1,1,7});
    }
}

void Course(FKit& Kit, int32 Step)
{
    for (int32 I = Step; I < Jobs::Length[Jobs::Run]; ++I)
    {
        Kit.Origin = At(Jobs::Rings[I]);
        const FQuat Normal = At(Jobs::ringNormal(I)).ToOrientationQuat();
        for (int32 J = 0; J < 32; ++J)
        {
            Kit.Orientation = Normal * FQuat(FVector::ForwardVector, J * UE_DOUBLE_TWO_PI / 32.);
            const double Edge = Jobs::RingRadius * .01;
            Kit.Part(Steel, {0,0,Edge + 3.}, {5,8.2,4});
            Kit.Part(I == Step ? Ice : Brass, {0,0,Edge + .6}, {6,7.5,1.2});
            if (J % 4) continue;
            Kit.Part(TEXT("Kit3394659ff"), {0,0,44}, {10,6,9});
            Kit.Part(I == Step ? Ice : Amber, {0,0,49}, {7,4,2});
        }
    }
}

void Bells(FKit& Kit, int32 Ending)
{
    const bool bPowered = Ending != 2;
    for (int32 I = 0; I < 3; ++I)
    {
        Kit.Origin = At(Jobs::Towers[I]) - FVector(0,0,3600);
        const double Width = 28. - I * 6.;
        Kit.Part(TEXT("Kit3d99642ff"), FVector::ZeroVector, {Width,Width,22});
        Kit.Part(bPowered ? TEXT("Kit1ffe7a480") : Collar, {0,0,-11}, {Width+4,Width+4,2});
        Kit.Part(Barrel, {0,0,-14}, {6,6,10});
        Kit.Part(Collar, {0,0,-8}, {Width+1,Width+1,1});
        Kit.Part(Barrel, {0,0,8}, {Width*.8,Width*.8,2});
        for (int32 J = 0; J <= I; ++J)
            Kit.Part(bPowered ? Band : Collar, {0,0,12. + J*3}, {Width*.6,Width*.6,1});
        for (double Side : {-1.,1.})
        {
            Kit.Part(Frame, {0,Side*18,-6}, {4,3,52});
            Kit.Part(bPowered ? Ice : Frame, {0,Side*18,19}, {5,4,3});
            Kit.Part(Barrel, {0,Side*16,5}, {7,7,7}, FQuat(FVector::ForwardVector, UE_DOUBLE_HALF_PI));
            Kit.Part(Frame, {0,Side*10,5}, {2,14,2});
            Kit.Spar(Steel, {0,Side*18,-13}, {0,Side*5,-31}, 2);
        }
        Kit.Part(Steel, {0,0,-31}, {6,44,5});
        if (Ending == 1 && I < 2)
        {
            const FVector Span = At(Jobs::Towers[I+1] - Jobs::Towers[I]) * .01;
            for (int32 J = 1; J <= 11; ++J)
            {
                const auto P = Span * (J / 12.);
                Kit.Part(TEXT("Kit3eba640ff"), P, {3,3,10});
                Kit.Part(Band, P, {6,6,1});
            }
        }
    }
}

void Field(UStaticMeshComponent& Shell, FVector Location, double Radius, float Phase)
{
    Shell.SetVisibility(true);
    Shell.SetWorldLocation(Location);
    Shell.SetWorldScale3D(FVector(Radius * .02));
    if (auto* Surface = Cast<UMaterialInstanceDynamic>(Shell.GetMaterial(0)))
        Surface->SetScalarParameterValue(TEXT("Age"), Phase);
}
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDorbitProjectorTest, "Dorbit.Flight.AssaultProjectors",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FDorbitProjectorTest::RunTest(const FString& Parameters)
{
    using namespace DorbitFlight;
    for (const auto Role : {Species::Harbinger, Species::ShieldDrone})
    {
        FlightSites::FKit Kit;
        FlightSites::Projectors(Kit, Role == Species::Harbinger);
        const auto& Shield = AlienDrive::forModel(Role).shield;
        const FVector Radii(Shield.x, Shield.y, Shield.z);
        // The fin lies within this extruded pentagon in local cm. All
        // other parts fit in a one-metre cube, including the round ones.
        const FVector2D Outline[] = {{-24,-50}, {18,-50}, {18,17}, {4,50}, {-24,17}};
        for (const auto& Batch : Kit.Batches)
            for (const auto& Part : Batch.Value)
            {
                const bool bFin = Batch.Key == FlightSites::Fin;
                for (int32 I = 0; I < (bFin ? 10 : 8); ++I)
                {
                    const FVector Corner = bFin ? FVector(Outline[I / 2], I & 1 ? 9.5 : -9.5) :
                        FVector(I & 1 ? 50. : -50., I & 2 ? 50. : -50., I & 4 ? 50. : -50.);
                    const FVector Point = Part.TransformPosition(Corner);
                    TestTrue(TEXT("Projector fits under shield"), (Point / Radii).SizeSquared() < 1.);
                }
            }
    }
    return true;
}
#endif

bool AFlightSector::FMount::Change(int32 Next)
{
    if (Next == ModelId) return false;
    for (auto* Part : Parts) Part->DestroyComponent();
    Parts.Reset();
    ModelId = Next;
    return Next != INDEX_NONE;
}

void AFlightSector::FMount::Pose(const FTransform& Transform)
{
    for (auto* Part : Parts) Part->SetWorldTransform(Transform);
}

void AFlightSector::ClearSites()
{
    for (auto& Core : Emitters) Core->SetVisibility(false);
    for (auto& Mount : Pylons) Mount.Change(INDEX_NONE);
    Mission.Change(INDEX_NONE);
    for (auto& Mount : ContactFittings) Mount.Change(INDEX_NONE);
    if (Barrier) Barrier->SetVisibility(false);
    if (CommandLight) CommandLight->SetVisibility(false);
    if (Objective) Objective->SetVisibility(false);
    if (Transit) Transit->ClearInstances();
    CommandStage = WaveKey = 0;
}

void AFlightSector::UpdateSites(const DorbitFlight::EncounterView& View, const FVector& Position)
{
    namespace S = FlightSites;
    namespace Q = DorbitFlight::RollCall;
    namespace A = DorbitFlight::Assault;
    // Use the entire roster, including absent slots and the empty wave.
    // Mounts follow the same interpolated pose in combat and in the catalog.
    using Kind = DorbitFlight::Species;
    ContactFittings.SetNum(Contacts.Num());
    for (int32 I = 0; I < Contacts.Num(); ++I)
    {
        const auto& Unit = View.contacts[I];
        const bool bFit = Unit.id && !Unit.respawn && Unit.hull > 0 &&
            (Unit.species == Kind::Harbinger || Unit.species == Kind::ShieldDrone ||
             Unit.species == Kind::Warden || Unit.species == Kind::Mothership);
        auto& Fixture = ContactFittings[I];
        if (!Fixture.Change(bFit ? int32(Unit.species) : INDEX_NONE)) continue;
        S::FKit Kit;
        if (Unit.species == Kind::Warden) S::WardenVents(Kit);
        else if (Unit.species == Kind::Mothership) S::MothershipEmitter(Kit);
        else S::Projectors(Kit, Unit.species == Kind::Harbinger);
        PlaceKit(Kit.Batches, &Fixture.Parts);
        for (auto* Part : Fixture.Parts)
        {
            const FString Mesh = Part->GetStaticMesh()->GetName();
            if (Unit.species == Kind::Harbinger && (Mesh == S::Rust || Mesh == S::Fin))
            {
                // Fittings precede the per-contact model swap. Use section 2 of
                // the shared hull even if this slot still holds another ship.
                auto* Hull = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Trial/Overlord.Overlord"));
                auto* Finish = Hull ? Hull->GetMaterial(2) : nullptr;
                bAssetsReady &= Finish != nullptr;
                if (Finish) Part->SetMaterial(0, Finish);
                Part->SetCustomPrimitiveDataFloat(1, 1.f);
                Part->SetCustomPrimitiveDataFloat(2, Mesh == S::Fin ? 2.f : 1.f);
            }
            if (Unit.species == Kind::ShieldDrone && Mesh == S::Band)
                Part->SetCustomPrimitiveDataFloat(2, .82f);
            bAssetsReady &= Part->AttachToComponent(Contacts[I].Get(), FAttachmentTransformRules::SnapToTargetIncludingScale);
        }
    }

    const auto& Jobs = View.jobs.state;
    const int32 Job = Jobs.tracked;
    const bool bActive = Job == int32(VisibleSector) && !Jobs.ready(Job);
    const int32 Step = bActive ? Jobs.steps[Job] : 0;
    const int32 Ending = VisibleSector == Q::Bells ? Jobs.endings[Q::Bells] : 0;
    const int32 Key = Ending ? 100 + Ending : bActive ? Job * 10 + Step : INDEX_NONE;
    if (Mission.Change(Key))
    {
        S::FKit Kit;
        if (Ending || Job == Q::Bells) S::Bells(Kit, Ending);
        else if (Job == Q::Rescue) S::Rescue(Kit, Step);
        else S::Course(Kit, Step);
        PlaceKit(Kit.Batches, &Mission.Parts);
    }
    const auto& Activity = View.jobs.activity;
    const bool bRescue = bActive && Job == Q::Rescue;
    const bool bBell = bActive && Job == Q::Bells && Activity.bell >= 0;
    if ((bRescue && (!Step || FVector::DistSquared(Position, S::At(Q::Signals[Step])) < 8500.*8500.)) || bBell)
    {
        const auto Point = bBell ? Q::Towers[Activity.bell] : Q::Signals[Step];
        if (!Objective) Objective = Glow(S::Sphere, {.18f,4.f,2.5f}, TEXT("M_Shield"));
        const float Progress = float(Activity.hold) / Q::duration(Job, Step);
        S::Field(*Objective, S::At(Point), bBell ? 3600. : 3200., .66f - .4f * Progress);
    }
    else if (Objective) Objective->SetVisibility(false);

    const auto& Event = View.assault;
    CommandStage = !VisibleSector && Event.phase == A::Phase::Fighting ? uint32(Event.stage) : 0;
    const bool bShow = !VisibleSector && Event.visible(View.campaign.state.step);
    const uint32 NewWave = bShow ? (uint32(Event.phase) << 8) | Event.wave : 0;
    if (WaveKey != NewWave)
    {
        WaveKey = NewWave;
        WaveStart = TimeInFlight;
    }
    const double Clock = bReduceMotion ? 0. : TimeInFlight;
    const float Strength = Event.phase == A::Phase::Warning || Event.phase == A::Phase::Interval ? 1.f :
        Event.phase == A::Phase::Fighting ? FMath::Clamp(8.f - (TimeInFlight - WaveStart), 0.f, 1.f) : 0.f;
    if (bShow && Emitters.IsEmpty())
        for (const auto& Lane : A::Emitters)
        {
            auto* Core = Glow(S::Sphere, S::Blue, TEXT("M_Beacon"));
            Core->SetWorldLocation(S::At(Lane.point));
            Emitters.Add(Core);
        }
    for (int32 I = 0; I < Emitters.Num(); ++I)
    {
        auto* Core = Emitters[I].Get();
        Core->SetVisibility(bShow);
        auto& Mount = Pylons[I];
        if (!bShow)
        {
            Mount.Change(INDEX_NONE);
            continue;
        }
        const bool bWreck = Event.jam ? Event.repaired[I] < 100 : !Event.integrity[I];
        const bool bStrained = !Event.jam && Event.integrity[I] <= 40;
        if (Mount.Change(bWreck ? 0 : bStrained ? 1 : 2))
        {
            S::FKit Kit;
            S::Emitter(Kit, bWreck, bStrained);
            PlaceKit(Kit.Batches, &Mount.Parts);
        }
        const auto Centre = Core->GetComponentLocation();
        const auto Hue = bWreck ? S::Crimson : bStrained ? FLinearColor(1.f,.48f,.05f) : S::Blue;
        const double Beat = bReduceMotion ? 1. : .8 + .2 * FMath::Sin(Clock * (bWreck ? 5. : 2.) + I);
        const double Spread = !bReduceMotion && Event.phase == A::Phase::Warning ?
            FMath::Clamp((TimeInFlight - WaveStart) * .6, .02, 1.) : 1.;
        // A 65 m additive shell identifies a distant beacon. Draw it
        // smaller and dimmer nearby so it cannot wash out the equipment.
        const double Far = FMath::SmoothStep(6000., 28000., FVector::Distance(Centre, Position));
        Core->SetWorldScale3D(FVector(FMath::Lerp(20., 65., Far) * Spread));
        if (auto* Surface = Cast<UMaterialInstanceDynamic>(Core->GetMaterial(0)))
            Surface->SetVectorParameterValue(TEXT("Tint"), Hue * float(Beat * FMath::Lerp(.16, .42, Far)));
        const auto Turn = bWreck ? FRotator(20.,11.,29.).Quaternion() : FQuat(FVector::UpVector, Clock * .35);
        Mount.Pose(FTransform(Turn, Centre, FVector(Spread)));
        if (bWreck) continue;
        const auto Station = S::At(DorbitFlight::Outpost01);
        const auto Out = (Centre - Station).GetSafeNormal();
        ContactDrives.Connect(Centre, Station + Out*7000., float(FMath::Lerp(120.,290.,Far)),
            Hue * float(FMath::Lerp(.15,.24,Far)));

        if (!(Event.lanes & (1u << I)) || Strength <= 0.f) continue;
        const auto Inward = -S::At(A::Emitters[I].outward).GetSafeNormal();
        const auto Axis = Inward.ToOrientationQuat();
        for (int32 J = 0; J < 7; ++J)
        {
            const auto P = Centre - Inward * (7000. + J*6200.);
            const double NearFade = FMath::SmoothStep(4500., 12000., FVector::Dist(ContactDrives.Camera, P));
            const double Run = bReduceMotion ? .5 : FMath::Frac(Clock*.9 + J/7.);
            // A lane should recede behind the actual hulls and drone tethers.
            const double Weight = NearFade * Strength * (.16 + .42*Run*Run*Run);
            if (Weight < .015) continue;
            for (const FVector& Side : {Axis.GetAxisY(), -Axis.GetAxisY(), Axis.GetAxisZ(), -Axis.GetAxisZ()})
            {
                const auto Tail = P - Inward*530. + Side*1090.;
                ContactDrives.Connect(Tail, P + Inward*530., 410.*FMath::Sqrt(Weight), S::Crimson * float(.55*Weight));
            }
        }
    }
}

#if WITH_EDITOR || !UE_BUILD_SHIPPING
bool AFlightSector::FittingsMatch(int32 Bosses, int32 Drones) const
{
    using Kind = DorbitFlight::Species;
    if (ContactFittings.Num() != Contacts.Num()) return false;
    for (int32 I = 0; I < Contacts.Num(); ++I)
    {
        const auto& Fixture = ContactFittings[I];
        const auto* Hull = Contacts[I].Get();
        int32 Expected = 0;
        if (Hull->IsVisible())
        {
            switch (Kind(ContactModels[I]))
            {
            case Kind::Harbinger: Expected = 17; --Bosses; break;
            case Kind::ShieldDrone: Expected = 44; --Drones; break;
            case Kind::Warden: Expected = 12; break;
            case Kind::Mothership: Expected = 7; break;
            default: break;
            }
        }
        if (!Expected)
        {
            if (Fixture.ModelId != INDEX_NONE || !Fixture.Parts.IsEmpty()) return false;
            continue;
        }
        if (Fixture.ModelId != int32(ContactModels[I])) return false;
        int32 Count = 0;
        for (auto* Part : Fixture.Parts)
        {
            if (!Part->IsRegistered() || !Part->IsVisible() || Part->GetAttachParent() != Hull ||
                !Part->GetComponentTransform().Equals(Hull->GetComponentTransform(), .001) ||
                Part->GetCollisionEnabled() != ECollisionEnabled::NoCollision) return false;
            if (Kind(ContactModels[I]) == Kind::Harbinger)
            {
                const FString Mesh = Part->GetStaticMesh()->GetName();
                if ((Mesh == FlightSites::Rust || Mesh == FlightSites::Fin) &&
                    Part->GetMaterial(0) != Hull->GetMaterial(2)) return false;
            }
            Count += Part->GetInstanceCount();
        }
        if (Count != Expected) return false;
    }
    return !Bosses && !Drones;
}
#endif

// Run after the last contact is posed. The drones and field stay on this
// frame's interpolated hulls, including during network corrections.
void AFlightSector::DressFleet()
{
    namespace S = FlightSites;
    using Stage = DorbitFlight::Assault::Stage;
    using Kind = DorbitFlight::Species;
    constexpr int32 First = DorbitFlight::WorldContacts;
    const bool bBoss = CommandStage && Contacts.IsValidIndex(First) && Contacts[First]->IsVisible() &&
        ContactModels[First] == uint32(Kind::Harbinger);
    const bool bField = bBoss && CommandStage == uint32(Stage::Barrier);
    const bool bExposed = CommandStage == uint32(Stage::Exposed);
    if (bBoss)
    {
        const auto* Hull = Contacts[First].Get();
        const auto Centre = Hull->GetComponentLocation();
        const auto Hue = bExposed ? FLinearColor(1.f,.38f,.04f) : S::Crimson;
        if (!CommandLight) CommandLight = Lamp(Centre, Hue, 13000.f, 540000.f);
        CommandLight->SetWorldLocation(Centre + Hull->GetUpVector() * 3400.);
        CommandLight->SetLightColor(Hue);
        if (bField)
        {
            // Cover the analytic rim even between the sphere's vertices.
            constexpr float Overscan = 1.025f;
            if (!Barrier)
            {
                Barrier = Glow(S::Sphere, {3.8f,.14f,.34f}, TEXT("M_Shield"));
                CastChecked<UMaterialInstanceDynamic>(Barrier->GetMaterial(0))->SetScalarParameterValue(TEXT("Barrier"), Overscan);
            }
            S::Field(*Barrier, Centre, 5800. * Overscan, bBarrierHit ? PulseAge / .39f : 1.f);
        }
    }
    if (CommandLight) CommandLight->SetVisibility(bBoss);
    if (Barrier && !bField) Barrier->SetVisibility(false);
    for (int32 I = First + 1; bField && I < Contacts.Num(); ++I)
    {
        auto* Hull = Contacts[I].Get();
        if (!Hull->IsVisible() || ContactModels[I] != uint32(Kind::ShieldDrone)) continue;
        const auto Centre = Hull->GetComponentLocation();
        const auto Core = Contacts[First]->GetComponentLocation();
        ContactDrives.Connect(Centre, Core, 193., S::Crimson * .67f);
    }
}

void AFlightSector::TransitStreaks(const FVector& Eye, const FRotator& View, uint32 Cooldown)
{
    // The local relay and intersector gates share WarpTransit's arrival.
    // Time it from the confirmed jump and leave steering and camera alone.
    const double Age = (double(DorbitFlight::SectorRoutes::StabilizingTicks) - Cooldown) * DorbitFlight::TickSeconds;
    if (bReduceMotion || Age < 0. || Age >= 1.1)
    {
        if (Transit->GetInstanceCount()) Transit->ClearInstances();
        return;
    }
    const double Progress = FMath::Sin(Age / 1.1 * UE_DOUBLE_HALF_PI);
    const auto Basis = View.Quaternion();
    const auto Axis = Basis.GetAxisX();
    TArray<FTransform> Lines;
    TArray<float> Brightness;
    constexpr int32 Count = 88;
    Lines.Reserve(Count);
    Brightness.Reserve(Count);
    for (int32 I = 0; I < Count; ++I)
    {
        const double Angle = I * 2.399963;
        const double Depth = FMath::Frac(Progress * 2.5 + I * .381966);
        const auto Radial = Basis.GetAxisY() * FMath::Cos(Angle) + Basis.GetAxisZ() * FMath::Sin(Angle);
        const auto P = Eye + Axis * (360. + Depth * 2600.) + Radial * (450. + (I%7)*54.);
        const auto Direction = FRotationMatrix::MakeFromXZ(-Axis, Eye-P).ToQuat();
        Lines.Emplace(Direction, P, FVector((2. + I%9) * (1. - .94*Progress), .18 + .04*(I%4), 1.));
        Brightness.Add(-float((1. - Progress) * FMath::Sin(Depth * UE_DOUBLE_PI) * .68));
    }
    if (!Transit->GetInstanceCount()) Transit->AddInstances(Lines, false, true, false);
    else Transit->BatchUpdateInstancesTransforms(0, Lines, true, false, true);
    Transit->SetCustomData(0, Count - 1, Brightness, true);
}
