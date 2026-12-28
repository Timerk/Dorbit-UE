#include "FlightSector.h"
#include "Encounter.h"
#include "SectorRoutes.h"
#include "Components/PointLightComponent.h"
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
        Kit.Part(Lamp, {17.1,0,0}, {.4,3.8,.9});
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

void CommandShip(FKit& Kit, bool bExposed)
{
    // Crimson radiators, dorsal armoured spine and swept outer mandibles.
    // These are decorations on the real hull, not extra hit surfaces.
    Kit.Part(Frame, {-5,0,13}, {42,8,7});
    Kit.Part(Rust, {-5,0,17}, {34,6,2});
    const auto Strip = bExposed ? Amber : Fire;
    for (int32 I = 0; I < 7; ++I)
        Kit.Part(Strip, {-18. + I*4.5,0,18.3}, {2,5,.9});
    for (double Side : {-1.,1.})
    {
        Kit.Spar(Frame, {-23,Side*14,2}, {-30,Side*26,13}, 5.);
        Kit.Spar(Rust, {-30,Side*26,13}, {14,Side*23,6}, 4.);
        Kit.Spar(Strip, {-30,Side*26,15}, {14,Side*23,8}, 1.4);
        Kit.Spar(Frame, {14,Side*23,6}, {36,Side*13,1}, 3.5);
        Kit.Spar(Strip, {14,Side*23,8}, {36,Side*13,3}, 1.1);
        Kit.Spar(Steel, {-12,Side*8,9}, {3,Side*23,8}, 3.);
        Kit.Spar(Rust, {-24,Side*9,13}, {-34,Side*13,22}, 4.);
        Kit.Part(Strip, {-34,Side*13,23}, {4.5,4.5,1.4});
    }
}

void Drone(FKit& Kit)
{
    // The collector halo surrounds the Skirmisher's drive. The three
    // outriggers make its silhouette readable even with the HUD hidden.
    for (int32 I = 0; I < 12; ++I)
    {
        Kit.Orientation = FQuat(FVector::ForwardVector, I * UE_DOUBLE_TWO_PI / 12.);
        Kit.Part(Frame, {-.7,0,2.4}, {.9,1.26,.48});
        Kit.Part(Fire, {-.7,0,2.68}, {.9,1.,.18});
        if (!(I % 4))
        {
            Kit.Part(Rust, {-.7,0,1.65}, {.8,.45,2.8});
            Kit.Part(Fire, {-.7,0,3.1}, {.82,.58,.34});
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
    for (auto& Mount : Drones) Mount.Change(INDEX_NONE);
    Flagship.Change(INDEX_NONE);
    Mission.Change(INDEX_NONE);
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
        Core->SetWorldScale3D(FVector(65. * Spread));
        if (auto* Surface = Cast<UMaterialInstanceDynamic>(Core->GetMaterial(0)))
            Surface->SetVectorParameterValue(TEXT("Tint"), Hue * float(Beat * .42));
        const auto Turn = bWreck ? FRotator(20.,11.,29.).Quaternion() : FQuat(FVector::UpVector, Clock * .35);
        Mount.Pose(FTransform(Turn, Centre, FVector(Spread)));
        if (bWreck) continue;
        const auto Station = S::At(DorbitFlight::Outpost01);
        const auto Out = (Centre - Station).GetSafeNormal();
        ContactDrives.Connect(Centre, Station + Out*7000., 290., Hue * .24f);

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
    if (Flagship.Change(bBoss ? int32(bExposed) : INDEX_NONE))
    {
        S::FKit Kit;
        S::CommandShip(Kit, bExposed);
        PlaceKit(Kit.Batches, &Flagship.Parts);
    }
    if (bBoss)
    {
        const auto* Hull = Contacts[First].Get();
        const auto Centre = Hull->GetComponentLocation();
        const auto Hue = bExposed ? FLinearColor(1.f,.38f,.04f) : S::Crimson;
        Flagship.Pose(FTransform(Hull->GetComponentQuat(), Centre));
        if (!CommandLight) CommandLight = Lamp(Centre, Hue, 13000.f, 540000.f);
        CommandLight->SetWorldLocation(Centre + Hull->GetUpVector() * 3400.);
        CommandLight->SetLightColor(Hue);
        ContactDrives.Append(Centre - Hull->GetForwardVector() * 4000., -Hull->GetForwardVector(),
            560., 2000., Hue);
        if (bField)
        {
            if (!Barrier) Barrier = Glow(S::Sphere, {10.f,.11f,.45f}, TEXT("M_Shield"));
            S::Field(*Barrier, Centre, 5800., bReduceMotion ? .42f : .42f + .07f*FMath::Sin(TimeInFlight*2.f));
        }
    }
    if (CommandLight) CommandLight->SetVisibility(bBoss);
    if (Barrier && !bField) Barrier->SetVisibility(false);
    int32 Used = 0;
    for (int32 I = First + 1; bField && I < Contacts.Num() && Used < int32(UE_ARRAY_COUNT(Drones)); ++I)
    {
        auto* Hull = Contacts[I].Get();
        if (!Hull->IsVisible() || ContactModels[I] != uint32(Kind::ShieldDrone)) continue;
        auto& Mount = Drones[Used++];
        if (Mount.Change(0))
        {
            S::FKit Kit;
            S::Drone(Kit);
            PlaceKit(Kit.Batches, &Mount.Parts);
        }
        const auto Centre = Hull->GetComponentLocation();
        Mount.Pose(FTransform(Hull->GetComponentQuat(), Centre));
        ContactDrives.Connect(Centre, Contacts[First]->GetComponentLocation(), 400., S::Crimson * .85f);
    }
    for (; Used < int32(UE_ARRAY_COUNT(Drones)); ++Used) Drones[Used].Change(INDEX_NONE);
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
