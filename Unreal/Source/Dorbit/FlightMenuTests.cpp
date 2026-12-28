#include "FlightMenu.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightMenuTest, "Dorbit.Flight.Menu",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FFlightMenuTest::RunTest(const FString& Parameters)
{
    if (FApp::IsUnattended())
        TestTrue(TEXT("Unattended flights skip the device profile"), FFlightMenu::SettingsPath().IsEmpty());
    const FString File = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("FlightMenu-"), TEXT(".ini"));
    FFlightMenu Menu;
    Menu.Load(File);
    const auto Baseline = Menu.Look(2, 1);
    TestTrue(TEXT("Original raw mouse scale"), Baseline.Equals(FVector2D(
        FMath::RadiansToDegrees(.006), FMath::RadiansToDegrees(.003))));
    Menu.Move(-1);
    TestEqual(TEXT("Up wraps to Return"), Menu.Row, int32(FFlightMenu::Resume));
    Menu.Move(1);
    Menu.Adjust(1);
    Menu.Move(1);
    Menu.Adjust(1);
    Menu.Move(1);
    Menu.Adjust(-1);
    for (int32 I = FFlightMenu::Mute; I <= FFlightMenu::Performance; ++I)
    {
        Menu.Move(1);
        Menu.Adjust(1);
    }
    TestFalse(TEXT("Device settings saved"), Menu.bSaveFailed);
    FFlightMenu Reloaded;
    Reloaded.Load(File);
    TestTrue(TEXT("Sensitivity scales both axes, invert changes only pitch"),
        Reloaded.Look(2, 1).Equals(FVector2D(1.1 * Baseline.X, -1.1 * Baseline.Y)));
    TestTrue(TEXT("Mute preserves volume"), Reloaded.bMuted && Reloaded.EffectsPercent == 60);
    TestTrue(TEXT("HUD and motion survive reload"), Reloaded.bReducedMotion && Reloaded.bPerformance);

    TestTrue(TEXT("Write malformed settings fixture"), FFileHelper::SaveStringToFile(
        TEXT("[Flight]\nSensitivity=0\nEffects=5x\nInvertY=True\n"), *File));
    Reloaded.Load(File);
    TestTrue(TEXT("Bad percentages use defaults, valid fields still load"),
        Reloaded.LookPercent == 100 && Reloaded.EffectsPercent == 70 && Reloaded.bInvert && !Reloaded.bMuted);
    TestTrue(TEXT("Remove isolated fixture"), IFileManager::Get().Delete(*File));

    Menu.Load({});
    TestFalse(TEXT("Ephemeral sessions start clean"), Menu.bInvert || Menu.bMuted || Menu.bPerformance);
    for (int32 I = 0; I < 32; ++I) Menu.Adjust(-1);
    TestEqual(TEXT("Steering cannot be disabled"), Menu.LookPercent, 10);
    for (int32 I = 0; I < 32; ++I) Menu.Adjust(1);
    TestEqual(TEXT("Steering upper limit"), Menu.LookPercent, 300);
    Menu.Row = FFlightMenu::Volume;
    for (int32 I = 0; I < 12; ++I) Menu.Adjust(-1);
    TestEqual(TEXT("Volume floor"), Menu.EffectsPercent, 0);
    for (int32 I = 0; I < 12; ++I) Menu.Adjust(1);
    TestEqual(TEXT("Volume ceiling"), Menu.EffectsPercent, 100);
    TestFalse(TEXT("In-memory edits leave the device alone"), FPaths::FileExists(File));
    for (int32 I = 0; I <= 30; ++I) Menu.SampleFrames(1. + I / 60.);
    TestEqual(TEXT("Frame rate over wall time"), Menu.FPS, 60);
    return true;
}
#endif
