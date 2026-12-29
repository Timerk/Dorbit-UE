#include "FlightPilot.h"
#include "FlightSector.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "FlightLink.h"
#include "ImageCore.h"
#include "Engine/StaticMesh.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFleetArtTest, "Dorbit.Flight.FleetArt",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FFleetArtTest::RunTest(const FString& Parameters)
{
    using namespace DorbitFlight;
    TSet<UStaticMesh*> Models;
    auto CheckModel = [&](UStaticMesh* Mesh, const FString& Name)
    {
        if (!TestNotNull(*Name, Mesh)) return;
        TestEqual(*Name, Mesh->GetName(), Name);
        TestTrue(*Name, Mesh->GetBounds().SphereRadius > 0.f && !Mesh->GetStaticMaterials().IsEmpty());
        TestFalse(*Name, Models.Contains(Mesh));
        Models.Add(Mesh);
    };
    double FleetRadius = 0.;
    for (uint32 I = 0; I < ShipCatalog.size(); ++I)
    {
        auto* Hull = AFlightPilot::LoadHull(I);
        CheckModel(Hull, UTF8_TO_TCHAR(ShipCatalog[I].name));
        if (!Hull) return false;
        const auto Bounds = Hull->GetBounds();
        FleetRadius = FMath::Max(FleetRadius, Bounds.Origin.Size() + Bounds.SphereRadius);
    }

    // The exterior curve is independent of pad height and model. A sphere
    // about the pivot encloses every bank angle and every hull in the fleet.
    // Exclude the interior lift, where the pad intentionally touches the ship.
    const auto Shapes = FWaymarkDrive::LoadField();
    TestEqual(TEXT("Station field loaded"), Shapes.Num(), 166);
    double MinGap = 1.e9;
    for (int32 Slot = 0; Slot < int32(Capacity); ++Slot)
    {
        FBayDeparture Shot;
        Shot.Berth = FVector(0., Slot % 2 * 480., Slot / 2 * 800.);
        for (int32 Tick = 0; Tick <= 258; ++Tick)
        {
            Shot.Age = Shot.Cut + Tick / 120.;
            const auto Pose = Shot.Pose(FVector(Outpost01.x,Outpost01.y,Outpost01.z), 0., Waymark);
            for (const auto& Shape : Shapes)
            {
                const auto& P = Shape.position;
                const auto& E = Shape.extent;
                const auto Delta = (Pose.Point - FVector(P.x,P.y,P.z)).GetAbs() - FVector(E.x,E.y,E.z);
                const double Gap = Delta.ComponentMax(FVector::ZeroVector).Size() - Shape.radius - FleetRadius;
                MinGap = FMath::Min(MinGap, Gap);
            }
        }
    }
    AddInfo(FString::Printf(TEXT("Exterior launch radius %.2f cm, minimum gap %.2f cm"), FleetRadius, MinGap));
    TestTrue(TEXT("All berths clear of the service roof at 120 Hz"), MinGap > 0.);
    for (uint32 I = 0; I < uint32(Species::Harbinger); ++I)
    {
        const FString Name = UTF8_TO_TCHAR(ContactCatalog[I].model);
        const FString Path = FString::Printf(TEXT("/Game/Trial/%s.%s"), *Name, *Name);
        CheckModel(LoadObject<UStaticMesh>(nullptr, *Path), Name);
    }
    return TestEqual(TEXT("Unique fleet and alien hulls"), Models.Num(), 33);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightNavigationTest, "Dorbit.Flight.Navigation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FFlightNavigationTest::RunTest(const FString& Parameters)
{
    using namespace DorbitFlight;
    const auto Shapes = FWaymarkDrive::LoadField();
    const Field Map{Shapes.GetData(), Shapes.Num()};
    FWaymarkDrive Drive;
    Ship Server{7};
    Server.x = 23500;
    Server.y = -1150;
    Server.z = 300;
    Server.life = 2;
    Prediction Owner;
    Owner.reconcile(Server, 0, Map);
    Drive.Navigator.start(Server, 0, true);
    Drive.Destination = 0;
    Drive.Target = Outpost01;
    bool bSawThrust = false;
    for (int I = 0; I < 1200 && Drive.Navigator.enabled(); ++I)
    {
        Input Command;
        Command.life = Server.life;
        Command.encounter = 27;
        Command.profile[1] = 92;
        Drive.Guide(Command, Owner.ship, Map);
        const auto Sample = Owner.predict(Command, Map);
        if (!Sample.valid() || Sample.profile[1] != 92 || Sample.life != 2 || Sample.encounter != 27)
        {
            AddError(FString::Printf(TEXT("Invalid navigation sample at tick %d"), I));
            return false;
        }
        if (!bSawThrust && Drive.GuidedPower > 0)
        {
            bSawThrust = true;
            auto Cancelled = Drive;
            Cancelled.CancelRoute();
            TestFalse(TEXT("Cancelling disables guidance"), Cancelled.Navigator.enabled());
            TestEqual(TEXT("Cancelling resets the engines"), Cancelled.GuidedPower, 0.f);
        }
        simulate(Server, Sample, Map);
        if (I % 3 == 2 && !Owner.reconcile(Server, Sample.sequence, Map))
        {
            AddError(FString::Printf(TEXT("Route reconciliation failed at tick %d"), I));
            return false;
        }
    }
    TestTrue(TEXT("Guidance powers the engines"), bSawThrust);
    TestTrue(TEXT("Autopilot reaches a safe station approach"),
        Drive.Navigator.status() == FlightAutopilot::Status::Arrived &&
        (Server.position() - Outpost01).squared() <= 5101. * 5101. && Server.velocity().squared() < 100. * 100.);
    TestTrue(TEXT("The authority reproduced the predicted route"), !(Owner.ship.position() - Server.position()).squared());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightWingmanTest, "Dorbit.Flight.Wingman",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FFlightWingmanTest::RunTest(const FString& Parameters)
{
    FImage Frame(1920, 1080, ERawImageFormat::BGRA8);
    const auto Pixels = Frame.AsBGRA8();
    const FIntPoint Player(1330, 725), Wingman(960, 725);
    for (auto& Pixel : Pixels) Pixel = FColor::Black;
    for (int32 I = 0; I < 1920 * 120; ++I) Pixels[I] = FColor::White;
    TestFalse(TEXT("Reject a HUD over a black scene"), FFlightLink::IsFormationFrame(Frame, Player, Wingman));
    for (auto& Pixel : Pixels) Pixel = FColor(48, 48, 48);
    auto PaintHull = [&](FIntPoint Point)
    {
        for (int32 Y = Point.Y - 16; Y < Point.Y + 16; ++Y)
            for (int32 X = Point.X - 16; X < Point.X + 16; ++X)
                Pixels[Y * Frame.SizeX + X] = FColor::White;
    };
    PaintHull(Player);
    TestFalse(TEXT("Reject an empty wingman projection"), FFlightLink::IsFormationFrame(Frame, Player, Wingman));
    PaintHull(Wingman);
    TestTrue(TEXT("Accept the rendered pair"), FFlightLink::IsFormationFrame(Frame, Player, Wingman));
    TestFalse(TEXT("Reject overlapping ships"), FFlightLink::IsFormationFrame(Frame, Player, Player));
    TestFalse(TEXT("Reject a clipped ship"), FFlightLink::IsFormationFrame(Frame, Player, FIntPoint(0, 10)));

    DorbitFlight::Snapshot State;
    State.owner = State.ships[0].id = 1;
    auto& Leader = State.ships[1];
    Leader.id = 2;
    Leader.y = 480;
    const auto Idle = FFlightLink::Follow(State);
    TestTrue(TEXT("Waits in formation"), !Idle.forward && !Idle.right && !Idle.up && !Idle.boost);
    Leader.x = 2000;
    auto Command = FFlightLink::Follow(State);
    TestTrue(TEXT("Closes gap through boost"), Command.valid() && Command.forward == 1 && Command.boost);
    Leader.cruising = 1;
    Command = FFlightLink::Follow(State);
    TestTrue(TEXT("Wingman can keep up with cruise"), Command.cruise && !Command.boost);
    Leader.cruising = 0;
    Leader.x = -480;
    Leader.y = 0;
    Leader.yaw = 90;
    Leader.vy = 4100;
    State.ships[0].vy = 4100;
    Command = FFlightLink::Follow(State);
    TestTrue(TEXT("Tracks turned leader"), Command.yaw == 90 && Command.forward == 1 && !Command.right);
    Leader.id = 0;
    State.ships[2].id = 3;
    State.ships[2].x = 4000;
    Command = FFlightLink::Follow(State, true);
    TestTrue(TEXT("Pair check ignores traffic when the player leaves"),
        !Command.forward && !Command.right && !Command.up && !Command.boost);
    State.ships[2].id = 0;
    Command = FFlightLink::Follow(State);
    TestTrue(TEXT("Stops on disconnect"), !Command.forward && !Command.right && !Command.up && !Command.boost);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMapOnePlacementTest, "Dorbit.Flight.MapOne",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FMapOnePlacementTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("Godot launch pose is the Unreal origin"), AFlightSector::MapPoint({0,0,45}).IsZero());
    TestTrue(TEXT("Approach to station"), AFlightSector::MapPoint({-38,-8,0}).Equals({4500,-3800,-800}));
    TestTrue(TEXT("M2 gate sits 945 m ahead and 120 m up"), AFlightSector::MapPoint({0,120,-900}).Equals({94500,0,12000}));
    TestTrue(TEXT("Aegis Array sits right of the hunting lane"),
        AFlightSector::MapPoint({1800,350,-1850}).Equals({189500,180000,35000}));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaymarkDriveTest, "Dorbit.Flight.Waymark",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FWaymarkDriveTest::RunTest(const FString& Parameters)
{
    using namespace DorbitFlight;
    Ship State;
    Input Command;
    auto Run = [&](int Frames)
    {
        while (Frames-- > 0) simulate(State, Command, {});
    };
    Command.forward = 1;
    Run(30);
    FWaymarkDrive Drive;
    Drive.BufferEvade(true, false);
    TestFalse(TEXT("No queued burst on rejoin"), Drive.ConsumeEvade());
    Drive.BufferEvade(true, true);
    for (int I = 0; I < 7; ++I) TestTrue(TEXT("Buffered evade"), Drive.ConsumeEvade());
    TestFalse(TEXT("Evade request expires"), Drive.ConsumeEvade());
    Drive.StepDelta = FVector(100, 0, 0);
    Drive.Steps(1.f / 120.f);
    TestTrue(TEXT("Half step between renders"), Drive.Presentation().Equals(FVector(-50, 0, 0), .001));
    TestTrue(TEXT("Launch at 40 m/s squared"), FMath::IsNearlyEqual(State.vx, 2000.f, .01f));
    Run(60);
    TestEqual(TEXT("Cruise at 41 m/s"), State.vx, 4100.f);
    Command.forward = -1;
    Run(15);
    TestTrue(TEXT("Counter-thrust at 80 m/s squared"), FMath::IsNearlyEqual(State.vx, 2100.f, .01f));
    Command.forward = 0;
    Command.boost = 1;
    Run(15);
    TestTrue(TEXT("Release brakes at 60 m/s squared"), FMath::IsNearlyEqual(State.vx, 600.f, .01f));
    TestFalse(TEXT("Shift alone consumes no boost"), State.boost != 0);
    Run(15);
    TestEqual(TEXT("Stops without reversing"), State.vx, 0.f);
    Command.forward = Command.right = Command.up = 1;
    Run(150);
    TestTrue(TEXT("Diagonal boost capped at 83 m/s"), FMath::IsNearlyEqual(std::sqrt(State.velocity().squared()), 8300., .01));
    TestTrue(TEXT("Boost drains 28 per second"), FMath::IsNearlyEqual(State.energy, 30.f, .001f));
    State.energy = 0;
    Run(4);
    TestTrue(TEXT("Held boost recharges above one"), !State.boost && FMath::IsNearlyEqual(State.energy, 1.2f));
    Run(1);
    TestTrue(TEXT("Boost resumes on tick five"), State.boost && State.energy < 1.f);
    State = {};
    Command = {};
    Command.evade = 1;
    Run(18);
    TestTrue(TEXT("Default burst to starboard"), State.vy == 9600 && State.y == 2880 && !State.burst);
    TestTrue(TEXT("Burst costs 25 and recharges"), FMath::IsNearlyEqual(State.energy, 80.4f, .001f));
    Run(1);
    TestTrue(TEXT("Burst cannot repeat on cooldown"), State.vy < 9600 && State.cooldown == 132);
    Command = {};
    Command.forward = Command.cruise = 1;
    Run(180);
    TestEqual(TEXT("Drive speed"), State.vx, 28100.f);
    const auto Shapes = FWaymarkDrive::LoadField();
    Ship Approach;
    for (int I = 0; I < 180; ++I) simulate(Approach, Command, {Shapes.GetData(), Shapes.Num()});
    TestTrue(TEXT("Cruise stops at station box 13"), FMath::IsNearlyEqual(Approach.x, 30828.9f, .1f) &&
        FMath::IsNearlyZero(Approach.vx));
    Command.boost = 1;
    Run(1);
    TestTrue(TEXT("Drive exit brakes before boost"), State.braking && !State.boost && State.vx == 27600.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightReplayTest, "Dorbit.Flight.Replay",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FFlightReplayTest::RunTest(const FString& Parameters)
{
    using namespace DorbitFlight;
    const Collider Wall{{3000, 0, 0}, {10, 5000, 5000}, 0};
    const Field Obstacles{&Wall, 1};
    Prediction Client;
    Ship Server;
    Server.id = 1;
    InputBuffer Buffer;
    Client.reconcile(Server, 0, Obstacles);
    // Nine ticks of round-trip delay. Drop a snapshot and defer input delivery
    // on every twentieth update to model TCP retransmission after loss.
    Input Sent[360]{};
    Ship States[360]{};
    uint32 Acks[360]{};
    int Delivered = 0;
    bool bContact = false;
    for (int I = 0; I < 360; ++I)
    {
        Input Command;
        Command.forward = I < 180 ? 1 : -1;
        Command.boost = I < 90;
        Command.evade = I == 98;
        Command.yaw = I > 180 ? 140.f : 0.f;
        Sent[I] = Client.predict(Command, Obstacles);
        if (I % 20 != 0)
            while (Delivered <= I - 5) TestTrue(TEXT("Ordered input"), Buffer.receive(Sent[Delivered++]));
        if (I >= 5) simulate(Server, Buffer.consume(Server), Obstacles);
        States[I] = Server;
        Acks[I] = Buffer.ack;
        bContact |= Server.x == 2770.f;
        if (I >= 9 && I % 3 == 0 && I % 60 != 0)
        {
            TestTrue(TEXT("Accept delayed state"), Client.reconcile(States[I - 4], Acks[I - 4], Obstacles));
            TestTrue(TEXT("Corrections bounded"), Client.offset.squared() < 400. * 400.);
        }
    }
    TestTrue(TEXT("Slides along obstacle"), bContact);
    TestTrue(TEXT("Replays a round trip"), Client.size >= 9);
    while (Delivered < 360) Buffer.receive(Sent[Delivered++]);
    while (Buffer.size) simulate(Server, Buffer.consume(Server), Obstacles);
    TestTrue(TEXT("Converges after loss"), Client.reconcile(Server, 360, Obstacles) && !Client.size &&
        Client.ship.x == Server.x && Client.ship.cooldown == Server.cooldown);
    TestFalse(TEXT("Reject stale ack"), Client.reconcile(Server, 359, Obstacles));
    TestFalse(TEXT("Reject future ack"), Client.reconcile(Server, 361, Obstacles));
    Client.ship.x += 40000.f;
    Client.reconcile(Server, 360, Obstacles);
    TestTrue(TEXT("Teleport snaps back"), Client.ship.x == Server.x && !Client.offset.squared());
    Client = {};
    TestTrue(TEXT("Fresh session forgets old inputs"), !Client.size && !Client.sequence && !Client.ship.id);
    // A ship switch or gate jump changes life. A delayed pre-switch input
    // must not move the replacement or restore its predecessor's speed.
    Input OldThrust;
    OldThrust.forward = 1;
    Client.predict(OldThrust, {});
    Ship Pinhole{1};
    Pinhole.model = shipModel("phoenix");
    Pinhole.life = 1;
    Pinhole.speed = 3840;
    const BoostReserve LastTick{FoundryBalance::Sunsteel, 1, 59};
    TestTrue(TEXT("Reconcile a boosted Pinhole"), Client.reconcile(Pinhole, 0, {}, LastTick));
    TestTrue(TEXT("Stale flight input only advances the engine clock"),
        Client.ship.model == Pinhole.model && Client.ship.speed == 3200 && !Client.engine.remaining &&
        !Client.ship.x && !Client.ship.vx && !Client.offset.squared());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSentinelCombatTest, "Dorbit.Flight.Sentinel",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FSentinelCombatTest::RunTest(const FString& Parameters)
{
    using namespace DorbitFlight;
    Encounter Battle;
    const auto Shapes = FWaymarkDrive::LoadField();
    Field Map{Shapes.GetData(), Shapes.Num()};
    Ship Ships[Capacity]{};
    Ships[0].id = 1;
    TestTrue(TEXT("Station edge inclusive"), protectedOnMapOne(Outpost01 + Vector{12000, 0, 0}) &&
        !protectedOnMapOne(Outpost01 + Vector{12001, 0, 0}));
    TestTrue(TEXT("Gate edge inclusive"), protectedOnMapOne(OuterPatrolGate + Vector{7500, 0, 0}) &&
        !protectedOnMapOne(OuterPatrolGate + Vector{7501, 0, 0}));
    Ships[0].x = 13500;
    Input Inputs[Capacity]{};
    auto& Fire = Inputs[0];
    Fire.fire = Fire.target = Fire.encounter = 1;
    Battle.fight.bind(0, 1, 4, 3);
    auto& Pilot = Battle.fight.pilots[0];
    Battle.advance(Ships, Inputs, Map);
    TestTrue(TEXT("Outpost protects beyond gate radius"), Pilot.volley == Volley::Protection && !Pilot.shots);
    Ships[0].x = 16800;
    Battle.advance(Ships, Inputs, Map);
    TestTrue(TEXT("Incomplete volley costs nothing"), Pilot.rounds == 3 && !Pilot.shots && Pilot.volley == Volley::Ammo);
    Pilot.rounds = 100;
    for (int I = 0; I < 300; ++I) Battle.advance(Ships, Inputs, Map);
    TestTrue(TEXT("Twelve charged volleys"), Pilot.rounds == 52 && Pilot.shots == 12);
    TestTrue(TEXT("One reward"), Pilot.kills == 1 && Pilot.credits == 1500 && Battle.fight.enemies[0].respawn);
    TestTrue(TEXT("Took return fire"), Pilot.hull < 116000 && Pilot.hull > 0);
    const auto Drop = Battle.fight.boxes[0].position;
    Ships[0].x = float(Drop.x);
    Ships[0].y = float(Drop.y);
    Ships[0].z = float(Drop.z);
    for (int I = 0; I < 740; ++I) Battle.advance(Ships, Inputs, Map);
    TestTrue(TEXT("Pickup and stale fire after respawn"), cargoUnits(Pilot.cargo) >= 23 &&
        Pilot.shots == 12 && Battle.fight.enemies[0].hull == 4000);
    TestFalse(TEXT("Station wall blocks lasers"), clearSegment(Map, {}, {40000, 0, 0}));
    return true;
}
#endif
