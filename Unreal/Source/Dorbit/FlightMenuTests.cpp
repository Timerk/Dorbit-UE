#include "FlightMenu.h"
#include "FlightLaunch.h"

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
    TestTrue(TEXT("Default mix and accessibility preserve the original flight"),
        Menu.MasterPercent == 100 && Menu.EnginePercent == 40 && Menu.MusicPercent == 30 &&
        Menu.AmbiencePercent == 40 && Menu.MessagePercent == 100 && !Menu.ShakePercent &&
        !Menu.Vision && !Menu.bSymbols && !Menu.bSolidMessages);
    const auto Baseline = Menu.Look(2, 1);
    TestTrue(TEXT("Original raw mouse scale"), Baseline.Equals(FVector2D(
        FMath::RadiansToDegrees(.006), FMath::RadiansToDegrees(.003))));
    Menu.Move(-1);
    TestEqual(TEXT("Up wraps to Return"), Menu.Row, int32(FFlightMenu::Resume));
    Menu.bCanReturn = true;
    Menu.Move(-1);
    TestEqual(TEXT("Withdrawal is separate from resume"), Menu.Row, int32(FFlightMenu::ReturnToStation));
    Menu.ReturnUntil = 10.;
    Menu.Move(1);
    TestTrue(TEXT("Navigating cancels withdrawal"), !Menu.ReturnUntil && Menu.Row == FFlightMenu::Resume);
    Menu.bCanReturn = false;
    Menu.Move(1);
    Menu.Adjust(1);
    Menu.Move(1);
    Menu.Adjust(1);
    Menu.Move(1);
    Menu.Adjust(-1);
    for (int32 I = FFlightMenu::Ambience; I <= FFlightMenu::Performance; ++I)
    {
        Menu.Move(1);
        Menu.Adjust(1);
    }
    Menu.Row = FFlightMenu::MasterVolume;
    Menu.Adjust(-1);
    Menu.Row = FFlightMenu::Palette;
    Menu.Adjust(1);
    TestTrue(TEXT("Color mode enables symbols"), Menu.bSymbols);
    Menu.Row = FFlightMenu::Symbols;
    Menu.Adjust(1);
    Menu.Row = FFlightMenu::MessageSize;
    for (int32 I = 0; I < 4; ++I) Menu.Adjust(1);
    Menu.Row = FFlightMenu::SolidMessages;
    Menu.Adjust(1);
    Menu.Row = FFlightMenu::Shake;
    Menu.Adjust(1);
    TestFalse(TEXT("Device settings saved"), Menu.bSaveFailed);
    FFlightMenu Reloaded;
    Reloaded.Load(File);
    TestTrue(TEXT("Sensitivity scales both axes, invert changes only pitch"),
        Reloaded.Look(2, 1).Equals(FVector2D(1.1 * Baseline.X, -1.1 * Baseline.Y)));
    TestTrue(TEXT("Mute preserves volume"), Reloaded.bMuted && Reloaded.EffectsPercent == 60);
    TestTrue(TEXT("Separate mix levels survive reload"), Reloaded.AmbiencePercent == 50 && Reloaded.bNight &&
        Reloaded.MasterPercent == 90 && Reloaded.EnginePercent == 50 && Reloaded.MusicPercent == 40);
    TestTrue(TEXT("Color and message options survive reload"), Reloaded.Vision == 1 && !Reloaded.bSymbols &&
        Reloaded.MessagePercent == 160 && Reloaded.bSolidMessages && Reloaded.ShakePercent == 10);
    TestTrue(TEXT("Role colors differ"), Reloaded.Tint(FFlightMenu::ERole::Hostile, FLinearColor::White) !=
        Reloaded.Tint(FFlightMenu::ERole::Pilot, FLinearColor::White));
    for (bool bReturn : {false, true})
    {
        Menu.bCanReturn = bReturn;
        for (int32 I = 0; I < Menu.Rows(); ++I)
        {
            Menu.Row = Menu.Item(I);
            TestTrue(TEXT("Selected row stays in the visible area"), Menu.VisibleIndex() == I &&
                I >= Menu.FirstRow() && I < Menu.FirstRow() + FFlightMenu::VisibleRows);
        }
    }
    TestTrue(TEXT("HUD and motion survive reload"), Reloaded.bReducedMotion && Reloaded.bPerformance && Reloaded.bSolidText);

    TestTrue(TEXT("Write legacy mute fixture"), FFileHelper::SaveStringToFile(TEXT("[Flight]\nAmbience=0\n"), *File));
    Reloaded.Load(File);
    TestTrue(TEXT("Legacy ambience mute includes the engine"), !Reloaded.AmbiencePercent && !Reloaded.EnginePercent);
    Reloaded.Row = FFlightMenu::Ambience;
    Reloaded.Adjust(1);
    Reloaded.Load(File);
    TestTrue(TEXT("First save separates the two buses"), Reloaded.AmbiencePercent == 10 && !Reloaded.EnginePercent);

    TestTrue(TEXT("Write legacy mix fixture"), FFileHelper::SaveStringToFile(TEXT("[Flight]\nAmbience=80\n"), *File));
    Reloaded.Load(File);
    TestEqual(TEXT("Legacy engine inherits the saved level"), Reloaded.EnginePercent, 80);
    TestTrue(TEXT("Write invalid engine fixture"), FFileHelper::SaveStringToFile(
        TEXT("[Flight]\nAmbience=80\nEngine=25\n"), *File));
    Reloaded.Load(File);
    TestEqual(TEXT("An invalid explicit engine level keeps the default"), Reloaded.EnginePercent, 40);

    TestTrue(TEXT("Write malformed settings fixture"), FFileHelper::SaveStringToFile(
        TEXT("[Flight]\nSensitivity=0\nEffects=5x\nInvertY=True\nVision=3\nMessageSize=110\nMusic=-10\n"), *File));
    Reloaded.Load(File);
    TestTrue(TEXT("Bad percentages use defaults, valid fields still load"),
        Reloaded.LookPercent == 100 && Reloaded.EffectsPercent == 70 && Reloaded.bInvert && !Reloaded.bMuted &&
        !Reloaded.Vision && Reloaded.MessagePercent == 100 && Reloaded.MusicPercent == 30);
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

    using Page = FFlightLaunch::EPage;
    FFlightLaunch Launch;
    Launch.Load(File);
    TestTrue(TEXT("No automatic connection"), Launch.Page == Page::Home && Launch.Endpoint() == TEXT("127.0.0.1:7777"));
    for (const TCHAR* Host : {TEXT(" "), TEXT("127..0.1"), TEXT("127.1"), TEXT("1.2.3.256"), TEXT("1.2.3.04"),
        TEXT("1.2.3.4:5"), TEXT("pilot@1.2.3.4"), TEXT("1.2.3.4/"), TEXT("0.0.0.0")})
    {
        Launch.Host = Host;
        TestTrue(TEXT("Reject malformed address locally"), !Launch.Validate() && Launch.Row == 0 && Launch.Page == Page::Address);
    }
    Launch.Host = TEXT(" 10.1.0.20 ");
    for (const TCHAR* Port : {TEXT("0"), TEXT(""), TEXT("65536"), TEXT("1e3"), TEXT("-7"), TEXT("+2")})
    {
        Launch.Port = Port;
        TestTrue(TEXT("Reject malformed port locally"), !Launch.Validate() && Launch.Row == 1);
    }
    Launch.Port = TEXT(" 65535 ");
    TestTrue(TEXT("Normalize the private endpoint"), Launch.Validate() && Launch.Endpoint() == TEXT("10.1.0.20:65535"));
    Launch.Open(Page::Connecting);
    TestFalse(TEXT("Attempt does not persist the address"), FPaths::FileExists(File));
    Launch.Joined();
    FString Stored;
    TestTrue(TEXT("Only the accepted endpoint is stored"),
        FFileHelper::LoadFileToString(Stored, *File) && Stored == Launch.Endpoint());
    Launch.Host = TEXT("127.0.0.1");
    Launch.Open(Page::Connecting);
    Launch.Open(Page::Address, 2, TEXT("Cancelled"));
    FFlightLaunch Restart;
    Restart.Load(File);
    TestTrue(TEXT("Cancelled attempt leaves the previous address and waits for input"),
        Restart.Page == Page::Home && Restart.Endpoint() == Stored);
    TestTrue(TEXT("Corrupt preferences fixture"), FFileHelper::SaveStringToFile(TEXT("1.2.3.4:99999"), *File));
    Restart.Load(File);
    TestEqual(TEXT("Corrupt address resets both fields"), Restart.Endpoint(), FString(TEXT("127.0.0.1:7777")));
    TestTrue(TEXT("Remove connection fixture"), IFileManager::Get().Delete(*File));
    Restart.Load({});
    Restart.Joined();
    TestFalse(TEXT("Probe cannot overwrite preferences"), FPaths::FileExists(File));
    return true;
}
#endif
