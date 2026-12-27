#include "FlightPilot.h"
#include "FlightSector.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "FlightLink.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightWingmanTest, "Dorbit.Flight.Wingman",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FFlightWingmanTest::RunTest(const FString& Parameters)
{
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
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSentinelCombatTest, "Dorbit.Flight.Sentinel",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FSentinelCombatTest::RunTest(const FString& Parameters)
{
    FSentinelCombat Combat;
    const FVector Ahead = FVector::ForwardVector;
    const FVector Edge = Ahead * 31000.0;
    Combat.bSelected = true;
    TestFalse(TEXT("Selection alone cannot fire"), Combat.Step(0.f, Edge, Ahead, true));
    Combat.bAuto = true;
    TestFalse(TEXT("One cm beyond range"), Combat.Step(0.f, Edge + Ahead, Ahead, true));
    TestFalse(TEXT("Outside forward arc"), Combat.Step(0.f, Edge, FVector::RightVector, true));
    TestFalse(TEXT("Occluded"), Combat.Step(0.f, Edge, Ahead, false));
    TestFalse(TEXT("Do not fire inside the shield"), Combat.Step(0.f, Ahead * 500., Ahead, true));
    TestEqual(TEXT("Blocked shots deal no damage"), Combat.Shield, Combat.MaxShield);
    TestTrue(TEXT("Exactly 310 metres is in range"), Combat.Step(0.f, Edge, Ahead, true));
    TestFalse(TEXT("Wait for reload"), Combat.Step(0.40f, Edge, Ahead, true));
    TestEqual(TEXT("Shield takes first hit"), Combat.Shield, 1480.f);
    TestTrue(TEXT("Normal shield contact"), Combat.Impact() == EFlightImpact::Shield);
    TestEqual(TEXT("Shield protects hull"), Combat.Hull, Combat.MaxHull);
    for (int32 Frame = 0; Frame < 100; ++Frame) Combat.Step(0.01f, Edge, Ahead, true);
    TestEqual(TEXT("Fourth shot depletes shield"), Combat.Shield, 0.f);
    TestTrue(TEXT("One shield break"), Combat.Impact() == EFlightImpact::ShieldBreak);
    TestEqual(TEXT("Excess damage reaches hull"), Combat.Hull, 3920.f);
    for (int32 Frame = 0; Frame < 350; ++Frame)
    {
        if (Combat.Step(0.01f, Edge, Ahead, true))
            TestTrue(TEXT("Hull hits until the killing volley"),
                Combat.Impact() == (Combat.Kills ? EFlightImpact::Destruction : EFlightImpact::Hull));
    }
    TestEqual(TEXT("One kill after twelve volleys"), Combat.Kills, 1);
    TestFalse(TEXT("Death clears lock and fire"), Combat.bAuto || Combat.bSelected);
    TestTrue(TEXT("Target remains hidden before respawn"), Combat.Respawn > 11.f);
    Combat.Step(12.f, Edge, Ahead, true);
    TestEqual(TEXT("Restored hull"), Combat.Hull, Combat.MaxHull);
    TestEqual(TEXT("Restored shield"), Combat.Shield, Combat.MaxShield);
    TestFalse(TEXT("No automatic retarget"), Combat.Step(1.f, Edge, Ahead, true));
    return true;
}
#endif
