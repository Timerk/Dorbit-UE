#include "FlightDeck.h"

#include "FlightMenu.h"
#include "Engine/Engine.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/PlayerController.h"
#include "Misc/App.h"

namespace FlightDisplay
{
const FIntPoint Resolutions[] = {{1280,720}, {1440,900}, {1600,900}, {1920,1080}, {2560,1440}, {3840,2160}};
constexpr int32 RenderSteps[] = {50, 75, 85, 100};
constexpr int32 HudSteps[] = {80, 90, 100, 115, 130};
constexpr int32 Caps[] = {0, 30, 60, 90, 120, 144, 165, 240, 360, 500, 1000};
constexpr const TCHAR* Levels[] = {TEXT("System"), TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Epic")};
constexpr const TCHAR* Names[] = {TEXT("Graphics quality"), TEXT("Frame limit"), TEXT("Window mode"),
    TEXT("Window resolution"), TEXT("VSync"), TEXT("Render scale"), TEXT("Shadows"), TEXT("Post processing"),
    TEXT("Effects"), TEXT("Flight HUD size")};
static_assert(UE_ARRAY_COUNT(Names) == FFlightDeck::VideoRows);
static_assert(UE_ARRAY_COUNT(Resolutions) == FFlightDeck::WindowSizes);
static_assert(UE_ARRAY_COUNT(RenderSteps) == FFlightDeck::RenderScales);

// Use the same setters for the live device and the transient automation fixture.
bool ConfigureGraphics(const FFlightDeck& Deck, UGameUserSettings& Settings)
{
    if (Deck.Quality < 0 && Deck.FrameLimit < 0 && Deck.VSyncChoice < 0 && Deck.RenderIndex < 0 &&
        Deck.ShadowLevel < 0 && Deck.PostLevel < 0 && Deck.FXLevel < 0) return false;
    if (Deck.Quality >= 0) Settings.SetOverallScalabilityLevel(Deck.Quality);
    if (Deck.FrameLimit >= 0) Settings.SetFrameRateLimit(float(Deck.FrameLimit));
    if (Deck.VSyncChoice >= 0) Settings.SetVSyncEnabled(Deck.VSyncChoice != 0);
    if (Deck.RenderIndex >= 0) Settings.SetResolutionScaleValueEx(float(RenderSteps[Deck.RenderIndex]));
    if (Deck.ShadowLevel >= 0) Settings.SetShadowQuality(Deck.ShadowLevel);
    if (Deck.PostLevel >= 0) Settings.SetPostProcessingQuality(Deck.PostLevel);
    if (Deck.FXLevel >= 0) Settings.SetVisualEffectQuality(Deck.FXLevel);
    return true;
}
}

void FFlightDeck::ApplyVideo() const
{
    if (!GEngine || Path.IsEmpty() || FApp::IsUnattended()) return;
    const auto Device = FFlightMenu::SettingsPath();
    if (Device.IsEmpty() || Path != (FPaths::GetPath(Device) / TEXT("Cockpit.ini"))) return;
    auto* Settings = GEngine->GetGameUserSettings();
    if (!Settings) return;
    // Unreal saves the applied settings on exit. Only an interactive cockpit
    // profile may change this device. Borderless uses the desktop size.
    if (WindowType >= 0)
    {
        const auto Desktop = Settings->GetDesktopResolution();
        const auto Size = WindowPreset < 0 ? Settings->GetScreenResolution() : FlightDisplay::Resolutions[WindowPreset];
        const auto Fit = Desktop.X > 0 && Desktop.Y > 0 ? Size.ComponentMin(Desktop) : Size;
        Settings->SetFullscreenMode(WindowType ? EWindowMode::WindowedFullscreen : EWindowMode::Windowed);
        Settings->SetScreenResolution(WindowType && Desktop.X > 0 && Desktop.Y > 0 ? Desktop : Fit);
        Settings->ApplyResolutionSettings(false);
        Settings->ConfirmVideoMode();
    }
    if (FlightDisplay::ConfigureGraphics(*this, *Settings)) Settings->ApplyNonResolutionSettings();
}

bool FFlightDeck::EditLimit(APlayerController& PC, const FFlightGamepad& Pad)
{
    if (Page != Video || Row != CapRow) return false;
    const auto Tap = [&](FKey K) { return PC.WasInputKeyJustPressed(K); };
    if (bTypingCap)
    {
        if (Tap(EKeys::Escape) || Tap(EKeys::F5) || Pad.Navigate(EKeys::Escape))
        {
            bTypingCap = false;
            return true;
        }
        if (Tap(EKeys::Enter) || Pad.Navigate(EKeys::Enter))
        {
            if (!ValidCap(FCString::Atoi(*TypedCap))) return true;
            if (!TypedCap.IsEmpty()) FrameLimit = FCString::Atoi(*TypedCap);
            bTypingCap = false;
            return true;
        }
        if (Tap(EKeys::BackSpace) && !TypedCap.IsEmpty()) TypedCap.LeftChopInline(1);
    }
    const FKey Numbers[] = {EKeys::Zero,EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four,
        EKeys::Five,EKeys::Six,EKeys::Seven,EKeys::Eight,EKeys::Nine};
    const FKey Numpad[] = {EKeys::NumPadZero,EKeys::NumPadOne,EKeys::NumPadTwo,EKeys::NumPadThree,EKeys::NumPadFour,
        EKeys::NumPadFive,EKeys::NumPadSix,EKeys::NumPadSeven,EKeys::NumPadEight,EKeys::NumPadNine};
    for (int32 I = 0; I <= 9; ++I)
    {
        if (!Tap(Numbers[I]) && !Tap(Numpad[I])) continue;
        if (!bTypingCap || TypedCap == TEXT("0")) TypedCap.Reset();
        bTypingCap = true;
        const FString Next = TypedCap + FString::FromInt(I);
        if (Next.Len() <= 4) TypedCap = Next;
    }
    return bTypingCap;
}

void FFlightDeck::AdjustVideo(int32 Direction, bool bCycle)
{
    const auto Change = [&](int32& Field, int32 Count)
    {
        Field = Field < 0 ? (Direction < 0 ? Count - 1 : 0) : (Field + Count + Direction) % Count;
    };
    switch (Row)
    {
    case QualityRow:
        Change(Quality, 4);
        ShadowLevel = PostLevel = FXLevel = RenderIndex = -1;
        break;
    case CapRow:
    {
        const int32 Current = FMath::Max(0, FrameLimit);
        if (bCycle || Direction > 0)
        {
            FrameLimit = 0;
            for (int32 Cap : FlightDisplay::Caps)
                if (Cap > Current) { FrameLimit = Cap; break; }
        }
        else
        {
            FrameLimit = Current ? 0 : 1000;
            for (int32 Cap : FlightDisplay::Caps)
                if (Cap < Current) FrameLimit = Cap;
        }
        break;
    }
    case ModeRow: Change(WindowType, 2); break;
    case SizeRow: Change(WindowPreset, WindowSizes); WindowType = 0; break;
    case SyncRow: Change(VSyncChoice, 2); break;
    case RenderRow: Change(RenderIndex, RenderScales); break;
    case ShadowRow: Change(ShadowLevel, 4); break;
    case PostRow: Change(PostLevel, 4); break;
    case FXRow: Change(FXLevel, 4); break;
    case HUDRow: Change(HudIndex, UE_ARRAY_COUNT(FlightDisplay::HudSteps)); break;
    }
}

void FFlightDeck::DescribeVideo(int32 Index, FString& Name, FString& Value) const
{
    using namespace FlightDisplay;
    Name = Names[Index];
    Value = TEXT("System");
    switch (Index)
    {
    case QualityRow: Value = Levels[Quality + 1]; break;
    case CapRow:
        if (bTypingCap) Value = TypedCap + (!ValidCap(FCString::Atoi(*TypedCap)) ? TEXT("  (0 or 30-1000)") : TEXT("_"));
        else if (FrameLimit == 0) Value = TEXT("Unlimited");
        else if (FrameLimit > 0) Value = FString::Printf(TEXT("%d FPS"), FrameLimit);
        break;
    case ModeRow:
        if (WindowType >= 0) Value = WindowType ? TEXT("Borderless fullscreen") : TEXT("Windowed");
        break;
    case SizeRow:
        if (WindowType == 1) Value = TEXT("Desktop");
        else if (WindowPreset >= 0)
            Value = FString::Printf(TEXT("%d x %d"), Resolutions[WindowPreset].X, Resolutions[WindowPreset].Y);
        break;
    case SyncRow:
        if (VSyncChoice >= 0) Value = VSyncChoice ? TEXT("On") : TEXT("Off");
        break;
    case RenderRow:
        if (RenderIndex >= 0) Value = FString::Printf(TEXT("%d%%"), RenderSteps[RenderIndex]);
        break;
    case ShadowRow: Value = Levels[ShadowLevel + 1]; break;
    case PostRow: Value = Levels[PostLevel + 1]; break;
    case FXRow: Value = Levels[FXLevel + 1]; break;
    case HUDRow: Value = FString::Printf(TEXT("%d%%"), HudSteps[HudIndex]); break;
    }
}

float FFlightDeck::HudFactor() const
{
    return FMath::Min(ScaleLimit,AutoScale*(.01f * FlightDisplay::HudSteps[HudIndex]));
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightGraphicsResetTest, "Dorbit.Flight.GraphicsReset",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FFlightGraphicsResetTest::RunTest(const FString& Parameters)
{
    // Never use the desktop's settings or apply CVars during automation.
    auto* Device = NewObject<UGameUserSettings>(GetTransientPackage(), NAME_None, RF_Transient);
    Device->SetFullscreenMode(EWindowMode::Windowed);
    Device->SetScreenResolution({1600, 900});
    FFlightDeck Deck;
    Deck.Page = FFlightDeck::Video;
    TestFalse(TEXT("Fresh cockpit leaves device settings alone"), FlightDisplay::ConfigureGraphics(Deck, *Device));
    Deck.FrameLimit = 30;
    Deck.Quality = Deck.RenderIndex = 0;
    Deck.VSyncChoice = Deck.ShadowLevel = Deck.PostLevel = Deck.FXLevel = 1;
    const auto RenderScale = [&]()
    {
        float Normalized, Value, Min, Max;
        Device->GetResolutionScaleInformationEx(Normalized, Value, Min, Max);
        return Value;
    };
    TestTrue(TEXT("Apply previous settings"), FlightDisplay::ConfigureGraphics(Deck, *Device) &&
        Device->GetFrameRateLimit() == 30.f && Device->GetTextureQuality() == 0 &&
        Device->GetShadowQuality() == 1 && Device->IsVSyncEnabled() && RenderScale() == 50.f);
    Deck.ResetPage();
    TestTrue(TEXT("Reset writes real device values"), FlightDisplay::ConfigureGraphics(Deck, *Device));
    TestTrue(TEXT("High preset replaces custom effects"), Device->GetTextureQuality() == 2 &&
        Device->GetViewDistanceQuality() == 2 && Device->GetShadowQuality() == 2 &&
        Device->GetVisualEffectQuality() == 2 && Device->GetPostProcessingQuality() == 2);
    TestTrue(TEXT("Reset uncaps full-scale rendering"), !Device->IsVSyncEnabled() &&
        Device->GetFrameRateLimit() == 0.f && RenderScale() == 100.f);
    TestTrue(TEXT("Window unchanged"), Device->GetScreenResolution() == FIntPoint(1600, 900) &&
        Device->GetFullscreenMode() == EWindowMode::Windowed);
    return true;
}
#endif
