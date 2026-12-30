#include "ArenaScenery.h"
#include "GateArena.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "SentinelRules.h"
#include "Engine/StaticMesh.h"
#include "Misc/AutomationTest.h"
#endif

namespace ArenaScenery
{
namespace
{
constexpr auto Iron = TEXT("Kit0171f30ff");
constexpr auto Frame = TEXT("Kit0394659ff");
constexpr auto Plate = TEXT("Kit08495a7ff");
constexpr auto Shell = TEXT("Kit0c4cbd0ff");
constexpr auto Copper = TEXT("Kit0ad663dff");
constexpr auto Lamp = TEXT("Kit0ffe7a480");
constexpr auto Drum = TEXT("Kit1394659ff");
constexpr auto Cowl = TEXT("Kit38495a7ff");
constexpr auto Arch = TEXT("SylithArch");

// Local metres, looking down +X. The two sides of the rift face one
// another across the exit and the wave spawns, leaving the centre open.
struct FWall
{
    TMap<FString, TArray<FTransform>>& Batches;
    FVector Centre;
    FQuat Basis;

    void Add(const TCHAR* Mesh, FVector At, FVector Size, FQuat Q = FQuat::Identity)
    {
        Batches.FindOrAdd(Mesh).Emplace(Basis*Q, Centre+Basis.RotateVector(At*100.), Size);
    }

    void Rift(bool bFar)
    {
        // Tilt the broken races towards the primary. Displaced sections
        // still carry their guide rails and the odd exposed spline.
        const FQuat Tilt(FVector::UpVector, bFar ? -.48 : .36);
        const int32 Count = 60;
        const double Step = UE_DOUBLE_TWO_PI / Count;
        for (int32 I=0; I<Count; ++I)
        {
            const int32 J = (I+(bFar ? 7 : 0))%Count;
            if (J<4 || (J>13 && J<17) || (J>30 && J<37) || (J>45 && J<48)) continue;
            const bool bLoose = J>30 && J<48;
            const bool bBreak = J==4 || J==13 || J==17 || J==30 || J==37 || J==45 || J==48 || J==59;
            const double R = bLoose ? 13600. : 12000.;
            const FQuat Q = Tilt * FQuat(FVector::ForwardVector, Step*I);
            auto Arc = [&](const TCHAR* Mesh, FVector At, FVector Size)
            {
                At.Z += R;
                At.X += bLoose ? 1450. : 0.;
                Add(Mesh,Q.RotateVector(At)+FVector(0,bFar ? -2800. : 2100.,630.),Size,Q);
            };
            Arc(Frame,{0,0,0},{1600,Step*R*1.07,1020});
            Arc(Shell,{-720,0,0},{360,Step*R*.94,850});
            Arc(Iron,{-875,0,60},{210,Step*R*.87,420});
            Arc(Lamp,{-985,0,-80},{52,Step*R*.79,84});
            Arc(Plate,{0,0,-630},{850,Step*R,250});
            if (J%5) Arc(Lamp,{-421,0,-630},{80,Step*R*.96,46});
            if (J%4==0 || bBreak)
            {
                Arc(Plate,{0,0,850},{1980,760,1660});
                Arc(Frame,{-990,0,870},{190,460,1340});
                Arc(Lamp,{-1100,0,560},{65,120,670});
                for (double Side : {-1.,1.})
                    Arc(Shell,{0,Side*290,1690},{680,164,bBreak ? 2120.+570*Side : 950.});
            }
            if (bBreak)
            {
                const double Edge = J==4 || J==17 || J==37 || J==48 ? -1. : 1.;
                Arc(Frame,{0,Edge*690,0},{1700,290,1370});
                Arc(Plate,{-490,Edge*1120,260},{310,1110,264});
                Arc(Shell,{320,Edge*920,-380},{345,730,145});
            }
            if (J>16 && J<31)
            {
                Arc(Frame,{480,0,2340},{650,Step*(R+2500.),520});
                Arc(Plate,{140,0,2340},{170,Step*(R+1950.),360});
                Arc(Iron,{0,0,1490},{410,210,1710});
            }
            if (!bBreak && J%3)
                Arc(Plate,{0,0,540},{1250,Step*R*.89,370});
        }
    }

    void Bastion(bool bFar)
    {
        const FQuat Level(FVector::ForwardVector, bFar ? -.12 : .16);
        auto Block = [&](const TCHAR* Mesh, FVector At, FVector Size, FQuat Q = FQuat::Identity)
        {
            Add(Mesh,Level.RotateVector(At),Size,Level*Q);
        };
        Block(Iron,{0,0,-11600},{4000,48500,5300});
        Block(Frame,{-1730,0,-9550},{1300,46900,2100});
        for (int32 I=-7; I<=7; ++I)
        {
            const double Y = I*3100.;
            Block(I%3 ? Plate : Copper,{-2250,Y,-9720},{950,2770,1790});
            Block(Iron,{-2640,Y,-9630},{290,2400,810});
            if (I%3) Block(Lamp,{-2790,Y,-9510},{60,1850,94});
            Block(Frame,{-2100,Y,-11980},{1280,1570,3380},FQuat(FVector::RightVector,.27));
        }
        for (double Side : {-1.,1.})
        {
            for (int32 I=0; I<4; ++I)
            {
                const double Y = Side*(9380.+4310*I);
                const double Top = (I==1 ? 13700. : I==2 ? 7200. : I==3 ? 4900. : 1800.)+Side*1560.;
                const double H = Top+10600.;
                const FQuat Lean(FVector::ForwardVector,Side*(I==1 ? .17 : .09));
                auto Tower = [&](const TCHAR* Mesh, FVector At, FVector Size)
                {
                    Block(Mesh,FVector(I%2 ? 490. : -780.,Y,-10600.)+Lean.RotateVector(At),Size,Lean);
                };
                Tower(Frame,{0,0,H*.5},{3200,3710,H});
                Tower(Cowl,{0,0,H},{3420,3250,2300});
                Tower(Drum,{0,0,H+1070},{2200,2200,640});
                Tower(Iron,{0,0,H+1390},{1800,1800,440});
                for (double Edge : {-1.,1.})
                {
                    Tower(Plate,{-1450,Edge*1350,H*.54},{1240,880,H*.96});
                    Tower(Iron,{-1770,Edge*1350,H*.91},{920,1020,H*.31});
                    Tower(Copper,{-1820,Edge*1350,H*.765},{950,1030,720});
                    Tower(Plate,{-1710,Edge*1550,H*.34},{1630,980,H*.43});
                    Tower(Frame,{-2510,Edge*1550,H*.36},{310,740,H*.38});
                    Tower(Copper,{-2460,Edge*1550,H*.17},{580,960,390});
                    if (I%2) Tower(Plate,{-540,Edge*1400,H+1220},{940,750,4110.+Edge*1630});
                }
                // Inclined armour louvers over the hot throat of each stack.
                Tower(Iron,{-1560,0,H*.66},{500,2140,H*.57});
                for (int32 K=0; K<4+I; ++K)
                {
                    const double Z = H-1820.-K*850.;
                    Tower(Lamp,{-1810,0,Z},{80,1390,216});
                    Tower(Plate,{-2010,0,Z+295},{760,1810,370});
                    Tower(Iron,{-1890,Side*(I%2 ? 340. : -170.),Z},{170,160,590});
                }
                Tower(Copper,{-1630,0,H*.275},{810,2420,H*.41});
                Tower(Iron,{-2010,0,H*.29},{240,1490,H*.36});
                Tower(Lamp,{-2150,0,H*.25},{62,155,H*.16});
                for (int32 K=0; K<4; ++K)
                {
                    Tower(Plate,{-2270,0,H*(.17+.053*K)},{430,2150,280});
                    Tower(Copper,{-910,-Side*1830,H*(.31+.092*K)},{1840,480,520});
                }
            }
        }
    }

    void Hollow(bool bFar)
    {
        // The stems share a fluted cross section. Let the secondary
        // shoots cross the crown and curl back around the outer roots.
        const FQuat Roll(FVector::ForwardVector, bFar ? -.19 : .23);
        FRandomStream Talus(bFar ? 8671 : 3463);
        auto Grow = [&](FVector Root, FVector Size, double Twist)
        {
            const FQuat Q = Roll*FQuat(FVector::UpVector,Twist);
            Add(Arch,Roll.RotateVector(Root),Size,Q);
            // Both ends root in irregular shelves of the same jade rock
            // as the belt. Bury the ends inside their stone sockets.
            for (double End : {-1.,1.})
            {
                const FVector Base = Roll.RotateVector(Root)+Q.RotateVector({0,End*Size.Y,0});
                Add(TEXT("BasaltFragmentC"),Base,{4500,5100,5100},Q);
                const FQuat Tilt(FVector::ForwardVector, Talus.FRandRange(-.52f,.52f));
                Add(TEXT("BasaltWedge"),Base+Q.RotateVector({-610,End*370,-1730}),
                    {3350,4330,8100},Q*Tilt);
                // Overlap the exposed wedge tips with broken stone below the roots.
                for (double Side : {-1.,1.})
                {
                    const double Depth = Talus.FRandRange(3500.f,5200.f);
                    const double Span = Talus.FRandRange(1850.f,3520.f);
                    const FVector At = Tilt.RotateVector({-970,End*370+Side*910,-Depth});
                    Add(TEXT("BasaltFragmentC"),Base+Q.RotateVector(At),
                        {Span,Span*1.14,Span*.85},Q*Talus.VRand().Rotation().Quaternion());
                }
            }
        };
        Grow({0,0,-10900},{6500,13700,20500},.16);
        Grow({1290,-1250,-11300},{8300,14900,23600},-.15);
        for (double Side : {-1.,1.})
        {
            // Leave a window onto the inclined ice belt from the wave spawns.
            if (bFar && Side>0.)
            {
                Grow({0,13100,-13600},{4100,3210,11100},.21);
                continue;
            }
            Grow({0,Side*14300,-14300},{6100,6120,20100},Side*.33);
            Grow({1600,Side*17500,-14100},{5700,7900,24300},-Side*.36);
            Grow({0,Side*20800,-12500},{7100,5800,14500},Side*.11);
            for (int32 K=0; K<2; ++K)
            {
                const double Span = 2730.+K*890;
                Grow({-350,Side*(9900.+K*3140),-12500},{3000,Span,8400.+K*3980},Side*.27);
            }
        }
    }
};
}

void Build(uint32 MapId, TMap<FString, TArray<FTransform>>& Batches)
{
    using namespace DorbitFlight;
    const FVector Origin(MapOneOrigin.x, MapOneOrigin.y, MapOneOrigin.z);
    const FVector Axis = FVector(.49,-.706,.51).GetSafeNormal();
    for (double Side : {-1.,1.})
    {
        FWall Wall{Batches,Origin+Axis*(Side*2240000.),FRotationMatrix::MakeFromXZ(Axis*Side,FVector::UpVector).ToQuat()};
        switch (MapId)
        {
        case GalaxyGates::Vashar: Wall.Rift(Side>0); break;
        case GalaxyGates::Korrath: Wall.Bastion(Side>0); break;
        case GalaxyGates::Sylith: Wall.Hollow(Side>0); break;
        }
    }
}
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSceneryTest, "Dorbit.Flight.ArenaScenery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FArenaSceneryTest::RunTest(const FString& Parameters)
{
    using namespace DorbitFlight;
    // Grant the best shield/hull ratio AND constant top cruise, even
    // though engines share those slots and each radiation hit locks drive
    // and repairs. SectorWorld returns the ship to M1 on the rescue tick.
    double Ratio = 0., Speed = 0.;
    std::array<uint8,MaxGenerators> Grades;
    Grades.fill(Engineering::MaxLevel);
    ResourceBoosts Boosts;
    Boosts.groups[ShieldBoost] = {FoundryBalance::Violetite,600};
    Boosts.groups[EngineBoost] = {FoundryBalance::Sunsteel,600};
    for (const auto& Hull : ShipCatalog)
    {
        for (uint32 Model=0; Model<GeneratorCatalog.size(); ++Model)
        {
            auto Slots = emptyGenerators<MaxGenerators>();
            std::fill_n(Slots.begin(),Hull.generators,Model);
            const auto Fit = Boosts.stats(Generators::stats(Slots,Hull.speed,
                SkillCatalog[uint32(Skill::Capacitors)].values.back(),0,Grades));
            Ratio = FMath::Max(Ratio,Fit.shield/Hull.hull);
            Speed = FMath::Max(Speed,Fit.speedCm()+24000.);
        }
    }

    const FVector Origin(MapOneOrigin.x, MapOneOrigin.y, MapOneOrigin.z);
    for (const auto& Gate : GalaxyGates::Catalog)
    {
        auto Fight = MakeUnique<SentinelRules>();
        Fight->sector = Gate.map;
        Fight->enemies.clear();
        Fight->bind(0,1);
        auto& Pilot = Fight->pilots[0];
        Pilot.shield = Pilot.generators.shield = Ratio*Pilot.maximumHull();
        Pilot.generators.absorption = 1.;
        SentinelInput Inputs[Capacity]{};
        Inputs[0].id = 1;
        Inputs[0].position = MapOneOrigin+Vector{GalaxyGates::ArenaRadius+1.,0.,0.};
        int32 Ticks = 0;
        while (!Pilot.respawn && Ticks<3600)
        {
            Fight->step(Inputs,[](Vector, Vector) { return true; });
            ++Ticks;
        }
        TestTrue(TEXT("Radiation triggers rescue"),Pilot.respawn>0);
        const double Limit = GalaxyGates::ArenaRadius+(Ticks+1)*TickSeconds*Speed+10000.;
        TestTrue(TEXT("Spawn envelope plus pursuit leash"),Limit>60000.+GalaxyGates::Leash);
        TMap<FString,TArray<FTransform>> Batches;
        ArenaScenery::Build(Gate.map,Batches);
        TestFalse(TEXT("Arena has a landmark"),Batches.IsEmpty());
        double Closest = UE_DOUBLE_BIG_NUMBER;
        int32 Instances = 0;
        for (const auto& Pair : Batches)
        {
            const auto Asset = FString::Printf(TEXT("/Game/Trial/%s.%s"),*Pair.Key,*Pair.Key);
            auto* Mesh = LoadObject<UStaticMesh>(nullptr,*Asset);
            if (!TestNotNull(*Asset,Mesh)) return false;
            // PlaceKit fits basalt pivots and extents to a one-metre cube.
            const auto Box = Pair.Key.StartsWith(TEXT("Basalt")) ?
                FBox(FVector(-50.),FVector(50.)) : Mesh->GetBoundingBox();
            for (const auto& Pose : Pair.Value)
            {
                const auto Point = Box.GetClosestPointTo(Pose.InverseTransformPosition(Origin));
                Closest = FMath::Min(Closest,FVector::Dist(Origin,Pose.TransformPosition(Point)));
                ++Instances;
            }
        }
        AddInfo(FString::Printf(TEXT("Arena %u: %d instances, %d batches, nearest %.1f m, limit %.1f m"),
            Gate.map,Instances,Batches.Num(),Closest*.01,Limit*.01));
        TestTrue(TEXT("Every oriented mesh bound clears flight and pursuit"),Closest>Limit);
    }
    return true;
}
#endif
