#include "FlightMenu.h"

#include "FlightLink.h"
#include "FlightPilot.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"

namespace
{
constexpr float RowX = 52.f, RowY = 126.f, RowWidth = 390.f, RowPitch = 31.f;
constexpr float ValueX = 362.f;
constexpr float MainX = 316.f, MainY = 32.f, MainWidth = 168.f, MainHeight = 36.f;

constexpr const TCHAR* Section = TEXT("Flight");
}

FString FFlightMenu::SettingsPath()
{
    // Tests have their own guest profiles. Never load a player's preferences
    // or write changes back from a scripted run, even without -unattended.
    if (FApp::IsUnattended() || !FApp::CanEverRender() || FParse::Param(FCommandLine::Get(), TEXT("nowrite"))) return {};
    for (const TCHAR* Flag : {TEXT("DorbitSmoke"), TEXT("DorbitJourney"), TEXT("DorbitReturn"),
        TEXT("DorbitCrew"), TEXT("DorbitCrewReturn"), TEXT("DorbitPairTest"), TEXT("DorbitWingman"), TEXT("DorbitMenu")})
        if (FParse::Param(FCommandLine::Get(), Flag)) return {};
    return FFlightLink::ProfileRoot(false) / TEXT("Flight.ini");
}

void FFlightMenu::Load(const FString& SettingsPath)
{
    *this = {};
    Path = SettingsPath;
    if (Path.IsEmpty() || !FPaths::FileExists(Path)) return;
    FConfigFile File;
    File.Read(Path);
    // Accept only whole selectable steps. Invalid fields keep their defaults.
    auto ReadPercent = [&](const TCHAR* Key, int32& Value, int32 Minimum, int32 Maximum)
    {
        FString Raw;
        if (!File.GetString(Section, Key, Raw) || Raw.IsEmpty() || Raw.Len() > 3) return;
        const int32 Number = FCString::Atoi(*Raw);
        if (Raw == LexToString(Number) && Number >= Minimum && Number <= Maximum && Number % 10 == 0)
            Value = Number;
    };
    ReadPercent(TEXT("Sensitivity"), LookPercent, 10, 300);
    ReadPercent(TEXT("Effects"), EffectsPercent, 0, 100);
    ReadPercent(TEXT("Ambience"), AmbiencePercent, 0, 100);
    File.GetBool(Section, TEXT("Night"), bNight);
    File.GetBool(Section, TEXT("SolidText"), bSolidText);
    File.GetBool(Section, TEXT("InvertY"), bInvert);
    File.GetBool(Section, TEXT("Mute"), bMuted);
    File.GetBool(Section, TEXT("ReduceMotion"), bReducedMotion);
    File.GetBool(Section, TEXT("ShowFPS"), bPerformance);
}

void FFlightMenu::Move(int32 Direction)
{
    Row = (Row + Count + Direction) % Count;
}

void FFlightMenu::Adjust(int32 Direction)
{
    switch (Row)
    {
    case Sensitivity: LookPercent = FMath::Clamp(LookPercent + 10 * Direction, 10, 300); break;
    case Invert: bInvert = !bInvert; break;
    case Volume: EffectsPercent = FMath::Clamp(EffectsPercent + 10 * Direction, 0, 100); break;
    case Ambience: AmbiencePercent = FMath::Clamp(AmbiencePercent + 10 * Direction, 0, 100); break;
    case Night: bNight = !bNight; break;
    case SolidText: bSolidText = !bSolidText; break;
    case Mute: bMuted = !bMuted; break;
    case ReduceMotion: bReducedMotion = !bReducedMotion; break;
    case Performance: bPerformance = !bPerformance; break;
    default: return;
    }
    if (Path.IsEmpty()) return;
    FConfigFile File;
    File.SetInt64(Section, TEXT("Sensitivity"), LookPercent);
    File.SetInt64(Section, TEXT("Effects"), EffectsPercent);
    File.SetInt64(Section, TEXT("Ambience"), AmbiencePercent);
    File.SetBool(Section, TEXT("Night"), bNight);
    File.SetBool(Section, TEXT("SolidText"), bSolidText);
    File.SetBool(Section, TEXT("InvertY"), bInvert);
    File.SetBool(Section, TEXT("Mute"), bMuted);
    File.SetBool(Section, TEXT("ReduceMotion"), bReducedMotion);
    File.SetBool(Section, TEXT("ShowFPS"), bPerformance);
    // play-pair uses -Multiprocess, which silently disables FConfigFile::Write.
    // This file belongs to the interactive player's isolated UserDir.
    FString Contents;
    File.WriteToString(Contents);
    bSaveFailed = !IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true) ||
        !FFileHelper::SaveStringToFile(Contents, *Path);
}

void FFlightMenu::SampleFrames(double Now)
{
    if (!SampleStart)
    {
        SampleStart = Now;
        return;
    }
    ++Frames;
    if (Now - SampleStart >= .5)
    {
        FPS = FMath::RoundToInt(Frames / (Now - SampleStart));
        Frames = 0;
        SampleStart = Now;
    }
}

bool FFlightMenu::RequestsMainMenu(APlayerController& PC) const
{
    if (PC.WasInputKeyJustPressed(EKeys::F7)) return true;
    if (!bOpen || bReleasing || !PC.WasInputKeyJustPressed(EKeys::LeftMouseButton)) return false;
    int32 W = 0, H = 0;
    PC.GetViewportSize(W, H);
    const FFlightMenuLayout Layout(W, H);
    FVector2D Mouse;
    if (Layout.Scale <= 0 || !PC.GetMousePosition(Mouse.X, Mouse.Y)) return false;
    const auto P = (Mouse - Layout.Offset) / Layout.Scale;
    return P.X >= MainX && P.X <= MainX + MainWidth && P.Y >= MainY && P.Y <= MainY + MainHeight;
}

bool FFlightMenu::ControlsHeld(APlayerController& PC)
{
    for (const FKey& Key : {EKeys::W, EKeys::A, EKeys::S, EKeys::D, EKeys::Q, EKeys::E,
        EKeys::V, EKeys::X, EKeys::LeftShift, EKeys::RightShift, EKeys::RightMouseButton,
        EKeys::LeftMouseButton, EKeys::Enter, EKeys::SpaceBar})
        if (PC.IsInputKeyDown(Key)) return true;
    return false;
}

bool FFlightMenu::Poll(APlayerController& PC, bool bEscapeOpens)
{
    const auto Pressed = [&](FKey Key) { return PC.WasInputKeyJustPressed(Key); };
    const bool bToggle = Pressed(EKeys::F6);
    const bool bEscape = Pressed(EKeys::Escape);
    if (!bOpen)
    {
        if (!bToggle && !(bEscapeOpens && bEscape)) return false;
        bOpen = true;
        Row = Sensitivity;
        Play(&PC, ECue::Click);
        return true;
    }

    bool bClose = bToggle || bEscape || bReleasing;
    int32 Direction = 0;
    if (!bClose)
    {
        if (Pressed(EKeys::Up)) Move(-1);
        else if (Pressed(EKeys::Down)) Move(1);
        else if (Pressed(EKeys::Left)) Direction = -1;
        else if (Pressed(EKeys::Right)) Direction = 1;
        else if (Pressed(EKeys::Enter))
        {
            if (Row == Resume) bClose = true;
            else Direction = 1;
        }
        else if (Pressed(EKeys::LeftMouseButton))
        {
            int32 W = 0, H = 0;
            PC.GetViewportSize(W, H);
            const FFlightMenuLayout Layout(W, H);
            FVector2D Mouse;
            if (Layout.Scale > 0 && PC.GetMousePosition(Mouse.X, Mouse.Y))
            {
                const auto P = (Mouse - Layout.Offset) / Layout.Scale;
                const int32 Index = FMath::RoundToInt((P.Y - RowY) / RowPitch);
                if (P.X >= RowX && P.X <= RowX + RowWidth && Index >= 0 && Index < Count &&
                    FMath::Abs(P.Y - RowY - Index * RowPitch) <= 14.f)
                {
                    Row = Index;
                    if (Row == Resume) bClose = true;
                    else if (Row != Sensitivity && Row != Volume && Row != Ambience) Direction = 1;
                    else if (P.X >= ValueX - 72) Direction = P.X < ValueX ? -1 : 1;
                }
            }
        }
    }
    if (bClose)
    {
        // Edge-triggered actions are consumed even on the last menu frame.
        // Level-triggered controls must be released before we hand them back.
        bReleasing = ControlsHeld(PC);
        bOpen = bReleasing;
    }
    else if (Direction && Row != Resume)
    {
        Adjust(Direction);
        Play(&PC, ECue::Click);
    }
    return true;
}

void AFlightHUD::DrawFlightMenu(const AFlightPilot& Pilot)
{
    const auto& Menu = Pilot.Menu;
    const FFlightMenuLayout Layout(Canvas->SizeX, Canvas->SizeY);
    const float S = Layout.Scale;
    const FLinearColor White(.89f, .96f, 1.f), Soft(.54f, .72f, .82f), Ice(.18f, .85f, 1.f);
    const FLinearColor Amber(1.f, .61f, .19f), Navy(.006f, .019f, .038f), Tile(.015f, .045f, .076f);
    const auto Box = [&](float X, float Y, float Width, float Height, FLinearColor Color)
    {
        DrawRect(Color, Layout.Offset.X + X * S, Layout.Offset.Y + Y * S, Width * S, Height * S);
    };
    const auto Text = [&](const FString& Run, float X, float Y, float Room, FLinearColor Color,
                          float Align = 0.f, float Size = .56f)
    {
        float Width = 0.f, Height = 0.f;
        Canvas->TextSize(MenuFont, Run, Width, Height);
        Size = FMath::Min(Size, Room / FMath::Max(Width, 1.f));
        const auto Point = Layout.Offset + FVector2D(X - Width * Size * Align, Y - Height * Size * .5f) * S;
        FCanvasTextItem Item(FVector2D(FMath::RoundToFloat(Point.X), FMath::RoundToFloat(Point.Y)),
            FText::FromString(Run), MenuFont, Color);
        Item.Scale = FVector2D(Size * S);
        Canvas->DrawItem(Item);
    };
    DrawRect(FLinearColor(0, .003f, .008f, .68f), 0, 0, Canvas->SizeX, Canvas->SizeY);
    Box(28, 17, 904, 506, Navy);
    Box(28, 17, 904, 3, Ice);
    Text(TEXT("Flight menu"), 52, 50, 250, White, 0, .96f);
    Text(Pilot.Link ? TEXT("Online   /   Flight continues") :
        Pilot.MainMenu.Visible() ? TEXT("Main menu   /   Settings and controls") : TEXT("Solo   /   Flight continues"),
        906, 42, 380, Amber, 1);
    if (Pilot.MainMenu.bEnabled && !Pilot.MainMenu.Visible())
    {
        Box(MainX, MainY, MainWidth, MainHeight, Tile);
        Text(TEXT("F7    Main menu"), MainX + MainWidth * .5f, MainY + MainHeight * .5f, MainWidth - 16.f, Ice, .5f);
    }
    if (Pilot.Link || Pilot.Solo)
        Text(FString::Printf(TEXT("Hull %.0f     Shield %.0f"), Pilot.Combat.View.pilotHull, Pilot.Combat.View.pilotShield),
            906, 65, 380, White, 1);
    Box(52, 81, 854, 1, Tile);
    Text(TEXT("SETTINGS"), 52, 96, 180, Ice);
    Text(TEXT("CONTROLS"), 472, 96, 250, Ice);
    const TCHAR* Names[] = {TEXT("Mouse sensitivity"), TEXT("Invert vertical look"), TEXT("Effects volume"),
        TEXT("Engine ambience"), TEXT("Mute all"), TEXT("Night mode"), TEXT("Reduce motion"),
        TEXT("HUD contrast"), TEXT("Show FPS"),
        Pilot.MainMenu.Visible() ? TEXT("Return to menu") : Pilot.bStation ? TEXT("Return to services") : TEXT("Return to flight")};
    const auto OnOff = [](bool bOn) { return bOn ? TEXT("On") : TEXT("Off"); };
    const FString Values[] = {FString::Printf(TEXT("%d%%"), Menu.LookPercent), OnOff(Menu.bInvert),
        FString::Printf(TEXT("%d%%"), Menu.EffectsPercent), FString::Printf(TEXT("%d%%"), Menu.AmbiencePercent),
        OnOff(Menu.bMuted), OnOff(Menu.bNight), OnOff(Menu.bReducedMotion),
        OnOff(Menu.bSolidText), OnOff(Menu.bPerformance), TEXT("Enter")};
    static_assert(UE_ARRAY_COUNT(Names) == FFlightMenu::Count && UE_ARRAY_COUNT(Values) == FFlightMenu::Count);
    for (int32 I = 0; I < FFlightMenu::Count; ++I)
    {
        const float Y = RowY + I * RowPitch;
        const bool bFocus = I == Menu.Row;
        Box(RowX, Y - 14, RowWidth, 28, bFocus ? Ice : Tile);
        Text(Names[I], RowX + 16, Y, 211, bFocus ? Navy : White, 0, .62f);
        Text(Values[I], ValueX, Y, 72, bFocus ? Navy : Ice, .5f, .62f);
        if (I != FFlightMenu::Resume)
        {
            Text(TEXT("<"), ValueX - 54, Y, 20, bFocus ? Navy : Soft, .5f);
            Text(TEXT(">"), ValueX + 54, Y, 20, bFocus ? Navy : Soft, .5f);
        }
    }
    const TCHAR* Hints[] = {TEXT("Hold right mouse to steer. Default is 100%."),
        TEXT("Reverses up and down while steering."), TEXT("Menu clicks, laser fire and damage."),
        TEXT("Background thrust while flying."), TEXT("Silence the mix without changing volume."),
        TEXT("Soften blasts and damage peaks."), TEXT("No banking, speed zoom or automatic orbit."),
        TEXT("Add dark backgrounds to flight readouts."),
        TEXT("Show frames per second on the flight HUD."), TEXT("Flight input resumes after release.")};
    static_assert(UE_ARRAY_COUNT(Hints) == FFlightMenu::Count);
    Text(Menu.Row == FFlightMenu::Resume && Pilot.MainMenu.Visible() ? TEXT("Back to the main menu.") : Hints[Menu.Row], 52, 432, 392, Soft);
    Text(Menu.bSaveFailed ? TEXT("Save failed. Changes apply for this session.") :
        Menu.Path.IsEmpty() ? TEXT("Temporary settings for this session") : TEXT("Changes save automatically on this device"),
        52, 456, 392, Menu.bSaveFailed ? Amber : Soft);

    float Y = 125;
    const auto Key = [&](FKey Default) { return Pilot.Deck.Caption(Default); };
    const auto Help = [&](const FString& Keys, const TCHAR* Action)
    {
        Text(Keys, 472, Y, 153, Ice);
        Text(Action, 636, Y, 270, White);
        Y += 20.f;
    };
    Help(Key(EKeys::W) + TEXT(" ") + Key(EKeys::A) + TEXT(" ") + Key(EKeys::S) + TEXT(" ") + Key(EKeys::D) +
        TEXT(" / ") + Key(EKeys::Q) + TEXT(" ") + Key(EKeys::E), TEXT("Move   /   Descend, climb"));
    Help(TEXT("Hold right mouse"), TEXT("Steer"));
    Help(TEXT("Shift / ") + Key(EKeys::V) + TEXT(" / ") + Key(EKeys::X), TEXT("Boost   /   Cruise   /   Evade"));
    Help(TEXT("Click / Tab / ") + Key(EKeys::Y), TEXT("Lock   /   Cycle   /   Browse"));
    Help(Key(EKeys::SpaceBar) + TEXT(" / ") + Key(EKeys::T), TEXT("Auto fire   /   Cycle Pulse"));
    Help(Pilot.bTrial ? TEXT("N   /   P") : TEXT("Alt+N   /   P"), TEXT("Marker   /   Autopilot on or off"));
    Help(Key(EKeys::H) + TEXT(" / ") + Key(EKeys::C), TEXT("HUD   /   Inspect ship"));
    if (Pilot.bTrial && !Pilot.Link)
    {
        Help(TEXT("1 to 5   /   R"), TEXT("Tour stops   /   Reset"));
    }
    else
    {
        Help(Key(EKeys::F) + TEXT(" / ") + Key(EKeys::K), TEXT("Fire Kite   /   Cycle Kite"));
        Help(Key(EKeys::G) + TEXT(" / ") + Key(EKeys::O) + TEXT(" / ") + Key(EKeys::U),
            TEXT("Load or fire Rook   /   Type   /   Unload"));
        Help(TEXT("M or F4 / N / F5"), TEXT("Map / Discoveries / Cockpit"));
        Help(TEXT("Shift + P"), TEXT("Follow locked target"));
        Help(TEXT("Alt+M   /   J"), TEXT("Sector   /   Use gate or relay"));
        Help(TEXT("Enter   /   R"), TEXT("Dock or launch   /   Repair"));
        Help(TEXT("B or I   /   Tab"), TEXT("Services   /   Next panel"));
        if (Pilot.bCampaign)
        {
            Help(TEXT("L   /   Z"), TEXT("Journal   /   Campaign route"));
            Help(TEXT("PgUp   /   PgDn"), TEXT("Roll Call   /   Job route"));
        }
        if (Pilot.Link) Help(TEXT("F8"), TEXT("Trade with another pilot"));
        else if (Pilot.Escort) Help(TEXT("Backspace"), TEXT("Toggle AI wingman"));
    }
    Help(TEXT("Esc"), TEXT("Close panel or cancel route"));
    Box(52, 475, 854, 1, Tile);
    if (Menu.bReleasing)
        Text(TEXT("Release movement, Shift, fire, Enter and mouse buttons to return"), 480, 498, 845, Amber, .5f);
    else
    {
        Text(TEXT("Up / Down    Select       Left / Right    Change       Enter    Activate"), 52, 498, 610, White);
        Text(TEXT("Esc or F6    Return"), 906, 498, 220, Ice, 1);
    }
}
