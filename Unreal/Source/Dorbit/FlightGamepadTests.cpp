#include "FlightGamepad.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "FlightLaunch.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightGamepadTest, "Dorbit.Flight.Gamepad",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FFlightGamepadTest::RunTest(const FString& Parameters)
{
    using G = DorbitFlight::Gamepad;
    FFlightGamepad Pad;
    const auto Tick = [&](uint32 Buttons, bool bFlight = true)
    {
        Pad.Update(Buttons, Buttons & ~Pad.Held, FVector2D::ZeroVector, FVector2D::ZeroVector, .016f, bFlight);
    };
    const auto Bit = [](int I) { return 1u << I; };
    TestTrue(TEXT("Default buttons form a complete mapping"), Pad.Settings.valid());
    for (int32 Slot = 0; Slot < 10; ++Slot)
    {
        const int32 Button = Slot == 9 ? int32(G::RT) : Slot == 8 ? int32(G::LT) : int32(G::Up) + Slot % 4;
        Tick(Bit(Button) | (Slot >= 4 ? Bit(G::LB) : 0));
        TestTrue(TEXT("All ten shortcuts use their flight slot"), Pad.Hit(G::Slot1 + Slot));
        Tick(Bit(Button));
        TestFalse(TEXT("Releasing LB first cannot boost or fire"), Pad.HeldAction(G::Boost) || Pad.Hit(G::Fire));
        Tick(0);
    }
    Tick(Bit(G::L3));
    Tick(0);
    TestTrue(TEXT("Cruise survives click release"), Pad.bCruise);
    Tick(Bit(G::Start));
    TestFalse(TEXT("Start cancels cruise"), Pad.bCruise);
    Tick(Bit(G::A), false);
    TestTrue(TEXT("A selects in menus"), Pad.Navigate(EKeys::Enter));
    Tick(Bit(G::A));
    TestFalse(TEXT("Held accept cannot become climb"), Pad.HeldAction(G::Rise));
    Tick(0);
    Tick(Bit(G::A));
    TestTrue(TEXT("New press can climb"), Pad.HeldAction(G::Rise));
    Tick(0);
    Tick(Bit(G::L3) | Bit(G::LT));
    Pad.bDisconnected = true;
    Pad.Suspend();
    Pad.bDisconnected = false;
    TestTrue(TEXT("Device loss clears boost and cruise"), !Pad.bCruise && !Pad.HeldAction(G::Boost) && !Pad.AnyHeld());
    Tick(0, false);
    Tick(Bit(G::A) | Bit(G::Down), false);
    TestTrue(TEXT("Held controls on reconnect cannot confirm or navigate"),
        !Pad.Navigate(EKeys::Enter) && !Pad.Navigate(EKeys::Down));
    Pad.Update(0, 0, FVector2D(0., .9), FVector2D::ZeroVector, .5f, false);
    TestTrue(TEXT("Wait for a centred stick too"), Pad.Vertical == 0 && Pad.Move.IsZero());
    Tick(0, false);
    Tick(Bit(G::A), false);
    TestTrue(TEXT("A fresh press confirms after reconnect"), Pad.Navigate(EKeys::Enter));
    Pad.Suspend();
    Tick(Bit(G::RT));
    TestFalse(TEXT("Held trigger after focus returns cannot fire"), Pad.Hit(G::Fire));
    Tick(0);
    Tick(Bit(G::RT));
    TestTrue(TEXT("Fresh trigger press after focus returns can fire"), Pad.Hit(G::Fire));
    Tick(0);

    FFlightLaunch Launch;
    Launch.Open(FFlightLaunch::EPage::Address);
    const auto Edit = [&](G::Button Button)
    {
        Tick(Bit(Button), false);
        Launch.EditAddress(Pad);
        Tick(0, false);
    };
    Edit(G::Left);
    TestTrue(TEXT("Choosing a digit leaves the saved address intact"),
        Launch.AddressDigit == 9 && Launch.Host == TEXT("127.0.0.1"));
    for (auto Key : {G::Right, G::Right, G::X, G::Left, G::X, G::RB, G::X, G::RB, G::X, G::RB, G::Right, G::X})
        Edit(Key);
    TestEqual(TEXT("Enter IPv4 entirely with the controller"), Launch.Host, FString(TEXT("10.0.0.1")));
    Launch.Open(FFlightLaunch::EPage::Address, 1);
    Edit(G::X);
    TestFalse(TEXT("Reject controller port zero"), Launch.Validate());
    for (auto Key : {G::Left, G::X, G::Y, G::Left, G::X, G::RB, G::X, G::X, G::X})
        Edit(Key);
    TestTrue(TEXT("Correct and validate port with no decimal point"), Launch.Validate() &&
        Launch.Endpoint() == TEXT("10.0.0.1:8888"));
    Pad.Update(0, 0, FVector2D(.1, .1), FVector2D(.95, 0.), .016f, true);
    TestTrue(TEXT("Radial dead zone and full turn rate"), Pad.Move.IsZero() && FMath::IsNearlyEqual(Pad.Look.X, 1.9));
    Pad.Settings.invert = true;
    Pad.Update(0, 0, FVector2D(1., 1.), FVector2D(0., 1.), .016f, true);
    TestTrue(TEXT("Normalized diagonal and inverted pitch"), FMath::IsNearlyEqual(Pad.Move.Size(), 1.) && Pad.Look.Y < 0.);
    TestTrue(TEXT("Trigger hysteresis"), G::trigger(.5, false) && G::trigger(.4, true) &&
        !G::trigger(.4, false) && !G::trigger(.34, true));
    TestFalse(TEXT("Menu button reserved"), Pad.Settings.bind(G::Boost, G::Start));
    TestTrue(TEXT("Moving modifier keeps both layers reachable"), Pad.Settings.bind(G::Modifier, G::A) &&
        Pad.Settings.valid() && Pad.Label(G::Rise) == TEXT("LB") && Pad.Label(G::Jump) == TEXT("A+LB"));
    TestTrue(TEXT("Occupied buttons swap"), Pad.Settings.bind(G::Rocket, G::Y) && Pad.Settings.codes[G::Launcher] == G::X);
    const FString File = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("FlightPad-"), TEXT(".ini"));
    Pad.Path = FPaths::ChangeExtension(File, TEXT("pad.ini"));
    Pad.Settings.sensitivity = 145;
    Pad.Settings.deadZone = 26;
    Pad.Save();
    FFlightGamepad Reload;
    Reload.Load(File);
    TestTrue(TEXT("Controls and tuning survive reload"), !Pad.bSaveFailed && Reload.Settings.codes == Pad.Settings.codes &&
        Reload.Settings.invert && Reload.Settings.sensitivity == 145 && Reload.Settings.deadZone == 26);
    TestTrue(TEXT("Corrupt fixture"), FFileHelper::SaveStringToFile(TEXT("[Gamepad]\nDeadZone=99\nBind1=6\n"), *Pad.Path));
    Reload.Load(File);
    TestTrue(TEXT("Duplicate binding and invalid tuning retain defaults"), Reload.Settings.codes == G().codes &&
        Reload.Settings.deadZone == 15);
    TestTrue(TEXT("Remove isolated fixture"), IFileManager::Get().Delete(*Pad.Path));

    for (double Fraction : {.15, .5, .85, 1.})
    {
        DorbitFlight::Ship Ship;
        DorbitFlight::Input Command;
        for (int32 I = 0; I < 120; ++I)
        {
            G::steer(Command, Ship, {Fraction, 0., 0.});
            if (!Command.valid()) return false;
            simulate(Ship, Command, {});
        }
        TestTrue(TEXT("Partial thrust tracks requested speed"), FMath::Abs(Ship.vx - Fraction * Ship.speed) < 110.);
    }
    DorbitFlight::Input Dodge;
    Dodge.evade = 1;
    G::steer(Dodge, {}, {0., -.2, 0.});
    TestTrue(TEXT("Evade follows left stick"), Dodge.right == -1 && Dodge.valid());
    return true;
}
#endif
