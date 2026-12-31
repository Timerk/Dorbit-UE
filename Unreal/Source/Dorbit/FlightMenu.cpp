#include "FlightMenu.h"

#include "FlightLink.h"
#include "FlightPilot.h"
#include "StationKit.h"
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
constexpr float RowX = 52.f, RowY = 126.f, RowWidth = 390.f;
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
    Pad.Load(Path);
    if (Path.IsEmpty() || !FPaths::FileExists(Path)) return;
    FConfigFile File;
    File.Read(Path);
    // Return whether the key exists. Invalid steps keep their defaults.
    auto ReadPercent = [&](const TCHAR* Key, int32& Value, int32 Minimum, int32 Maximum)
    {
        FString Raw;
        if (!File.GetString(Section, Key, Raw)) return false;
        if (Raw.IsEmpty() || Raw.Len() > 3) return true;
        const int32 Number = FCString::Atoi(*Raw);
        if (Raw == LexToString(Number) && Number >= Minimum && Number <= Maximum && Number % 10 == 0)
            Value = Number;
        return true;
    };
    ReadPercent(TEXT("Sensitivity"), LookPercent, 10, 300);
    ReadPercent(TEXT("Master"), MasterPercent, 0, 100);
    ReadPercent(TEXT("Ambience"), AmbiencePercent, 0, 100);
    // Before the split, Ambience also controlled the engine. Only a missing key inherits it.
    if (!ReadPercent(TEXT("Engine"), EnginePercent, 0, 100)) EnginePercent = AmbiencePercent;
    ReadPercent(TEXT("Music"), MusicPercent, 0, 100);
    ReadPercent(TEXT("Effects"), EffectsPercent, 0, 100);
    ReadPercent(TEXT("Shake"), ShakePercent, 0, 100);
    ReadPercent(TEXT("MessageSize"), MessagePercent, 100, 160);
    if (MessagePercent % 20) MessagePercent = 100;
    FString Mode;
    if (File.GetString(Section, TEXT("Vision"), Mode) && (Mode == TEXT("1") || Mode == TEXT("2")))
        Vision = FCString::Atoi(*Mode);
    File.GetBool(Section, TEXT("Symbols"), bSymbols);
    File.GetBool(Section, TEXT("SolidMessages"), bSolidMessages);
    File.GetBool(Section, TEXT("Night"), bNight);
    File.GetBool(Section, TEXT("SolidText"), bSolidText);
    File.GetBool(Section, TEXT("InvertY"), bInvert);
    File.GetBool(Section, TEXT("Mute"), bMuted);
    File.GetBool(Section, TEXT("ReduceMotion"), bReducedMotion);
    File.GetBool(Section, TEXT("ShowFPS"), bPerformance);
}

FLinearColor FFlightMenu::Tint(ERole Role, FLinearColor Standard) const
{
    // Same sRGB role colours as the two accessibility palettes in hud_palette.gd.
    if (!Vision) return Standard;
    constexpr uint32 Roles[2][4] = {{0xe5432d, 0x5aa9ff, 0xe6f0ff, 0xfff07a},
                                    {0xf2304c, 0x46dcd6, 0x35a392, 0xffe6b0}};
    const uint32 RGB = Roles[Vision - 1][int32(Role)];
    return FLinearColor::FromSRGBColor(FColor(uint8(RGB >> 16), uint8(RGB >> 8), uint8(RGB)));
}

void FFlightMenu::Move(int32 Direction)
{
    ReturnUntil = 0.;
    const int32 Current = !bCanReturn && Row == Resume ? Rows() - 1 : Row;
    Row = Item((Current + Rows() + Direction) % Rows());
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
    case MasterVolume: MasterPercent = FMath::Clamp(MasterPercent + 10 * Direction, 0, 100); break;
    case EngineVolume: EnginePercent = FMath::Clamp(EnginePercent + 10 * Direction, 0, 100); break;
    case MusicVolume: MusicPercent = FMath::Clamp(MusicPercent + 10 * Direction, 0, 100); break;
    case Palette:
        Vision = (Vision + Direction + 3) % 3;
        if (Vision) bSymbols = true;
        break;
    case Symbols: bSymbols = !bSymbols; break;
    case MessageSize: MessagePercent = FMath::Clamp(MessagePercent + 20 * Direction, 100, 160); break;
    case SolidMessages: bSolidMessages = !bSolidMessages; break;
    case Shake: ShakePercent = FMath::Clamp(ShakePercent + 10 * Direction, 0, 100); break;
    default: return;
    }
    if (Path.IsEmpty()) return;
    FConfigFile File;
    File.SetInt64(Section, TEXT("Sensitivity"), LookPercent);
    File.SetInt64(Section, TEXT("Master"), MasterPercent);
    File.SetInt64(Section, TEXT("Engine"), EnginePercent);
    File.SetInt64(Section, TEXT("Music"), MusicPercent);
    File.SetInt64(Section, TEXT("Effects"), EffectsPercent);
    File.SetInt64(Section, TEXT("Vision"), Vision);
    File.SetInt64(Section, TEXT("MessageSize"), MessagePercent);
    File.SetInt64(Section, TEXT("Shake"), ShakePercent);
    File.SetBool(Section, TEXT("Symbols"), bSymbols);
    File.SetBool(Section, TEXT("SolidMessages"), bSolidMessages);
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
    if (Pad.bSettings) return false;
    if ((bOpen && Pad.Tap(DorbitFlight::Gamepad::View)) || PC.WasInputKeyJustPressed(EKeys::F7)) return true;
    if (!bOpen || bReleasing || !PC.WasInputKeyJustPressed(EKeys::LeftMouseButton)) return false;
    int32 W = 0, H = 0;
    PC.GetViewportSize(W, H);
    const FFlightMenuLayout Layout(W, H,true);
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
    using G = DorbitFlight::Gamepad;
    if (!bOpen || bReleasing || !bCanReturn || Pad.bSettings) ReturnUntil = 0.;
    Row = Item(Row);
    if (bOpen && Pad.bSettings) { Pad.Configure(PC); return true; }
    if (bOpen && !bReleasing && (Pad.Tap(G::X) || PC.WasInputKeyJustPressed(EKeys::Tab)))
    {
        Pad.bSettings = true;
        return true;
    }
    const auto Pressed = [&](FKey Key) { return PC.WasInputKeyJustPressed(Key) || (bOpen && Pad.Navigate(Key)); };
    const bool bToggle = Pressed(EKeys::F6) || Pad.Tap(G::Start) || (!bOpen && Pad.bDisconnected);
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
    const auto Activate = [&]()
    {
        if (Row == Resume) bClose = true;
        else if (Row == ReturnToStation && bCanReturn)
        {
            const double Now = FPlatformTime::Seconds();
            if (Now < ReturnUntil) bRequestReturn = bClose = true;
            else ReturnUntil = Now + 5.;
            Play(&PC, ECue::Click);
        }
        else Direction = 1;
    };
    if (!bClose)
    {
        if (Pressed(EKeys::Up) || Pressed(EKeys::MouseScrollUp)) Move(-1);
        else if (Pressed(EKeys::Down) || Pressed(EKeys::MouseScrollDown)) Move(1);
        else if (Pressed(EKeys::Left)) Direction = -1;
        else if (Pressed(EKeys::Right)) Direction = 1;
        else if (Pressed(EKeys::Enter)) Activate();
        else if (Pressed(EKeys::LeftMouseButton))
        {
            int32 W = 0, H = 0;
            PC.GetViewportSize(W, H);
            const FFlightMenuLayout Layout(W, H,true);
            FVector2D Mouse;
            if (Layout.Scale > 0 && PC.GetMousePosition(Mouse.X, Mouse.Y))
            {
                const auto P = (Mouse - Layout.Offset) / Layout.Scale;
                const int32 Index = FMath::RoundToInt((P.Y - RowY) / Pitch());
                if (P.X >= RowX && P.X <= RowX + RowWidth && Index >= 0 && Index < VisibleRows &&
                    FMath::Abs(P.Y - RowY - Index * Pitch()) <= 14.f)
                {
                    const int32 Next = Item(FirstRow() + Index);
                    if (Row != Next) ReturnUntil = 0.;
                    Row = Next;
                    if (Row != Sensitivity && Row != Volume && Row != Ambience && Row != MasterVolume &&
                        Row != EngineVolume && Row != MusicVolume && Row != Palette && Row != MessageSize && Row != Shake)
                        Activate();
                    else if (P.X >= ValueX - 72) Direction = P.X < ValueX ? -1 : 1;
                }
            }
        }
    }
    if (bClose)
    {
        // Edge-triggered actions are consumed even on the last menu frame.
        // Level-triggered controls must be released before we hand them back.
        bReleasing = ControlsHeld(PC) || Pad.AnyHeld();
        bOpen = bReleasing;
    }
    else if (Direction && Row < ReturnToStation)
    {
        Adjust(Direction);
        Play(&PC, ECue::Click);
    }
    return true;
}

void AFlightHUD::DrawFlightMenu(const AFlightPilot& Pilot)
{
    using G = DorbitFlight::Gamepad;
    const auto& Menu=Pilot.Menu;
    const auto& Pad=Menu.Pad;
    const auto& State=Pilot.Console;
    const auto Controls=Pilot.ConsoleControls();
    const float Scale=FMath::Min(Canvas->SizeX/1920.f,Canvas->SizeY/1080.f);
    // Controller settings share the rail's page ID but have their own entrance.
    auto& Fx=Pilot.Deck.Panels;
    Fx.now=State.now;
    Fx.change(Pad.bSettings ? FFlightDeck::ControllerPanel : FFlightDeck::OptionsPanel,Fx.now);
    Fx.changed=Fx.shot>=0 || State.shot>=0 ? State.changed : FMath::Max(Fx.changed,State.changed);
    FStationKit K{*this,*Canvas,InstrumentMask,LabelFont,KeyFont,ConsoleArt,Fx,Scale,Menu.bReducedMotion};
    const Station::Entrance Entry{Fx.now-Fx.changed,K.Reduced};
    if (Fx.changed>State.changed && Entry.sweep()<1.)
        K.Box({264,94+986*Entry.sweep(),1656,1},K.Amber.CopyWithNewOpacity(.45*(1.-Entry.sweep())));
    K.Opacity=Entry.fade();
    K.Shift=Entry.slide();
    K.Title(TEXT("SYSTEM"), Pad.bSettings ? TEXT("Controller") :
        Pilot.bStation || Pilot.MainMenu.Visible() || Pilot.FirstFlight.InConsole() ? TEXT("Settings") : TEXT("Flight menu"));
    // The station rail owns the shared focus frame. Keep the rows on its
    // exact hit rectangles, including during the title entrance.
    K.Shift=0.;
    const bool Flying=!Pilot.MainMenu.Visible() && !Pilot.bStation && !Pilot.FirstFlight.InConsole();
    if (Flying)
    {
        const auto& View=Pilot.Combat.View;
        K.Text(Pilot.Link ? TEXT("ONLINE   /   FLIGHT CONTINUES") : TEXT("SOLO   /   FLIGHT CONTINUES"),
            1872,141,K.Amber,19,1,3);
        K.Text(TEXT("Hull   ")+K.Number(View.pilotHull)+TEXT("      Shield   ")+K.Number(View.pilotShield),
            1872,179,View.pilotHull<=0 ? K.Loss : K.Ink,25,1);
    }
    const auto RowBox=[&](int I){ return Controls.find(Station::SettingBase+I); };
    const auto Scroll=[&](int First,int Visible,int Count)
    {
        const auto R=RowBox(0);
        const double H=RowBox(Visible-1).y+R.h-R.y, X=R.x+R.w+12;
        K.Box({X,R.y,3,H},K.LineColor);
        K.Box({X,R.y+H*First/Count,3,H*Visible/Count},K.Amber);
    };
    if (Pad.bSettings)
    {
        K.Shift=Entry.slide();
        K.Glass({312,227,1560,775});
        K.Shift=0.;
        const int32 Count = G::Actions + 4;
        const int32 First = FMath::Clamp(Pad.Row - 5, 0, Count - 12);
        Scroll(First,12,Count);
        for (int32 I = First; I < First + 12; ++I)
        {
            const bool Focus = I == Pad.Row;
            const auto R=RowBox(I-First);
            K.Tile(R,Focus);
            const TCHAR* Name = I == 0 ? TEXT("Steering sensitivity") : I == 1 ? TEXT("Stick dead zone") :
                I == 2 ? TEXT("Invert vertical steering") : I == Count - 1 ? TEXT("Reset controller defaults") :
                FFlightGamepad::Name(I - 3);
            FString Value;
            if (I <= 1) Value = FString::Printf(TEXT("%d%%"), I == 0 ? Pad.Settings.sensitivity : Pad.Settings.deadZone);
            else if (I == 2) Value = Pad.Settings.invert ? TEXT("On") : TEXT("Off");
            else if (I < Count - 1) Value = Focus && Pad.bCapture ? TEXT("Press a button") : Pad.Label(I - 3);
            else Value=Pad.bActive ? TEXT("A") : TEXT("Enter");
            K.Text(Name,R.x+24,R.y+24,Focus ? K.Amber : K.Ink,23);
            if (I<=1) K.Meter({1050,R.y+22,420,4},I ? Pad.Settings.deadZone : Pad.Settings.sensitivity,I ? 40 : 300,K.Amber);
            K.Plate({1525,R.y+6,280,36},K.Field,K.LineColor,6);
            K.Text(Value,1665,R.y+24,K.Ink,22,.5,1,252,true);
        }
        K.Text(Pad.bSaveFailed ? TEXT("Save failed. Controller changes apply for this session.") :
            Pad.bCapture ? TEXT("Press a button or hold the modifier and press a button. Start or Esc cancels.") :
            TEXT("Occupied buttons swap. Start, B or Esc returns to settings."),356,948,Pad.bSaveFailed ? K.Loss : K.Muted,22);
        K.Text(Pad.bCapture ? TEXT("Waiting for controller input") :
            Pad.bActive ? TEXT("LB / RB    Page      D-pad    Select or adjust      A    Bind") :
            TEXT("Up / Down    Select       Left / Right    Change       Enter    Bind"),312,1042,K.Ink,21);
        K.Hint({1660,1020,212,44},Pad.bActive ? (Pad.bCapture ? TEXT("START") : TEXT("B")) : TEXT("ESC"),TEXT("BACK"));
        return;
    }
    if (Pilot.MainMenu.bEnabled && !Pilot.MainMenu.Visible())
    {
        const FFlightMenuLayout L(1920,1080,true);
        const Station::Rect Hit{L.Offset.X+MainX*L.Scale,L.Offset.Y+MainY*L.Scale,MainWidth*L.Scale,MainHeight*L.Scale};
        const Station::Rect Home{Hit.x,Hit.y,Hit.w,Hit.h-14.};
        Fx.glow.point(!State.keyboard && Hit.contains(State.mouseX,State.mouseY) ? Home : Station::Rect{},Fx.now,K.Reduced);
        K.Button(Home,TEXT("Main menu"),false,true,Pad.bActive ? TEXT("View") : TEXT("F7"));
        K.Focus();
    }
    K.Shift=Entry.slide();
    K.Glass({312,227,759,774});
    K.Glass({1087,227,785,774});
    K.Shift=0.;
    K.Section(TEXT("PREFERENCES"),356,264,872);
    K.Text(FString::Printf(TEXT("%02d / %02d"),Menu.VisibleIndex()+1,Menu.Rows()),1026,264,K.Muted,20,1,2);
    K.Section(TEXT("FLIGHT CONTROLS"),1120,264,1510);
    K.Hint({1528,243,310,42},Pad.bActive ? TEXT("X") : TEXT("TAB"),TEXT("CONTROLLER SETTINGS"));
    Scroll(Menu.FirstRow(),FFlightMenu::VisibleRows,Menu.Rows());
    const TCHAR* Names[] = {TEXT("Mouse sensitivity"), TEXT("Invert vertical look"), TEXT("Effects volume"),
        TEXT("Ambience volume"), TEXT("Master volume"), TEXT("Engine volume"), TEXT("Music volume"), TEXT("Mute all"), TEXT("Night mode"), TEXT("Reduce motion"),
        TEXT("HUD contrast"), TEXT("Show FPS"),
        TEXT("Color vision"), TEXT("Extra symbols"), TEXT("Message size"), TEXT("Solid messages"), TEXT("Hit shake"),
        FPlatformTime::Seconds() < Menu.ReturnUntil ? TEXT("Confirm station return") : TEXT("Return to station"),
        Pilot.MainMenu.Visible() ? TEXT("Return to menu") : Pilot.bStation ? TEXT("Return to services") : TEXT("Return to flight")};
    const auto OnOff = [](bool bOn) { return bOn ? TEXT("On") : TEXT("Off"); };
    const FString Values[] = {FString::Printf(TEXT("%d%%"), Menu.LookPercent), OnOff(Menu.bInvert),
        FString::Printf(TEXT("%d%%"), Menu.EffectsPercent), FString::Printf(TEXT("%d%%"), Menu.AmbiencePercent),
        FString::Printf(TEXT("%d%%"), Menu.MasterPercent), FString::Printf(TEXT("%d%%"), Menu.EnginePercent),
        FString::Printf(TEXT("%d%%"), Menu.MusicPercent), OnOff(Menu.bMuted), OnOff(Menu.bNight), OnOff(Menu.bReducedMotion),
        OnOff(Menu.bSolidText), OnOff(Menu.bPerformance),
        Menu.Vision == 1 ? TEXT("Red-green") : Menu.Vision == 2 ? TEXT("Blue-yellow") : TEXT("Standard"),
        OnOff(Menu.bSymbols), FString::Printf(TEXT("%d%%"), Menu.MessagePercent), OnOff(Menu.bSolidMessages),
        FString::Printf(TEXT("%d%%"), Menu.ShakePercent), Pad.bActive ? TEXT("A") : TEXT("Enter"),
        Pad.bActive ? TEXT("A") : TEXT("Enter")};
    static_assert(UE_ARRAY_COUNT(Names) == FFlightMenu::Count && UE_ARRAY_COUNT(Values) == FFlightMenu::Count);
    for (int32 Offset = 0; Offset < FFlightMenu::VisibleRows; ++Offset)
    {
        const int32 I = Menu.Item(Menu.FirstRow() + Offset);
        const auto R=RowBox(Offset);
        const double Y=R.y+R.h*.5, X=R.x+310.*1.72;
        const bool Focus=I==Menu.Row;
        const bool Overridden=I==FFlightMenu::Shake && Menu.bReducedMotion;
        const auto Tint=Overridden ? K.Disabled : Focus ? K.Amber : K.Ink;
        K.Tile(R,Focus);
        K.Text(Names[I],R.x+21,Y,Tint,23,0,0,288,Focus);
        if (I<FFlightMenu::ReturnToStation)
        {
            if (Values[I].EndsWith(TEXT("%")))
            {
                const int Max=I==FFlightMenu::Sensitivity ? 300 : I==FFlightMenu::MessageSize ? 160 : 100;
                K.Meter({R.x+283,Y-2,130,4},FCString::Atoi(*Values[I]),Max,Overridden ? K.Muted : K.Amber);
            }
            K.Text(TEXT("<"),X-91,Y,K.Muted,25,.5);
            K.Text(TEXT(">"),X+91,Y,K.Muted,25,.5);
        }
        K.Plate({X-67,Y-17,134,34},K.Field,K.LineColor,6);
        K.Text(Values[I],X,Y,Tint,21,.5,0,122,true);
    }
    const TCHAR* Hints[] = {TEXT("Mouse steering defaults to 100%."),
        TEXT("Reverses up and down while steering."), TEXT("Menu clicks, laser fire and damage."),
        TEXT("Background sounds in the sector."), TEXT("Set the volume of the whole mix."),
        TEXT("Adjust ship thrust sounds."), TEXT("Adjust music separately from effects."), TEXT("Silence the mix without changing volume."),
        TEXT("Soften blasts and damage peaks."), TEXT("No banking, speed zoom or automatic orbit."),
        TEXT("Add dark backgrounds to flight readouts."),
        TEXT("Show frames per second on the flight HUD."),
        TEXT("Choose colors for contacts, objectives and gauges."), TEXT("Add contact symbols and urgent alert marks."),
        TEXT("Scale radio text, warnings and order messages."), TEXT("Add an opaque background to messages."),
        TEXT("Reduce motion overrides this camera effect."),
        DorbitFlight::GalaxyGates::find(Pilot.Drive.Ship.map) ?
            TEXT("Leaving mid-wave costs one life. Confirm within 5 seconds.") :
            TEXT("Dock at Outpost 01 with current supplies. Confirm within 5 seconds."),
        TEXT("Flight input resumes after release.")};
    static_assert(UE_ARRAY_COUNT(Hints) == FFlightMenu::Count);
    K.Text(Menu.Row==FFlightMenu::Resume && Pilot.MainMenu.Visible() ? TEXT("Back to the main menu.") :
        Hints[Menu.Row],356,862,K.Ink,21,0,0,668);
    K.Box({356,904,667,1},K.LineColor);
    K.Text(Menu.bSaveFailed ? TEXT("Save failed. Changes apply for this session.") :
        Menu.Path.IsEmpty() ? TEXT("Temporary settings for this session") : TEXT("Changes save automatically on this device"),
        356,947,Menu.bSaveFailed ? K.Loss : K.Muted,21,0,0,666);
    double Y = 325;
    const auto Key = [&](FKey Default) { return Pilot.Deck.Caption(Default); };
    const auto Help = [&](const FString& Keys, const TCHAR* Action)
    {
        K.Plate({1120,Y-15,240,30},K.Field,K.LineColor,5);
        K.Text(Keys,1240,Y,K.Ink,19,.5,0,222,true);
        K.Text(Action,1384,Y,K.Ink,21,0,0,460);
        Y += 37.;
    };
    if (Pad.bActive)
    {
        Help(TEXT("LS / RS"), TEXT("Thrust and strafe / Steer"));
        Help(Pad.Label(G::Rise) + TEXT(" / ") + Pad.Label(G::Descend), TEXT("Rise / Descend"));
        Help(Pad.Label(G::Boost) + TEXT(" / ") + Pad.Label(G::Cruise) + TEXT(" / ") + Pad.Label(G::Evade),
            TEXT("Boost / Cruise / Evade"));
        Help(Pad.Label(G::Cycle) + TEXT(" / ") + Pad.Label(G::Reticle), TEXT("Cycle / Select at reticle"));
        Help(Pad.Label(G::Fire) + TEXT(" / ") + Pad.Label(G::Rocket) + TEXT(" / ") + Pad.Label(G::Launcher),
            TEXT("Auto fire / Rocket / Launcher"));
        Help(Pad.Label(G::Jump) + TEXT(" / ") + Pad.Label(G::Relay), TEXT("Gate / Relay"));
        Help(Pad.Label(G::RepairHull) + TEXT(" / ") + Pad.Label(G::Autopilot), TEXT("Repair / Autopilot"));
        Help(Pad.Label(G::Map) + TEXT(" / ") + Pad.Label(G::Discoveries), TEXT("Map / Discoveries"));
        Help(Pad.Label(G::Modifier), TEXT("Hold for second function"));
        if (!Pilot.MainMenu.Visible() && !Pilot.FirstFlight.InConsole() && !Pilot.bTrial && !Pilot.bStation)
        {
            Help(TEXT("IN THIS MENU"), TEXT(" "));
            Help(TEXT("RB / RT"), TEXT("Quickslots / HUD layout"));
            Help(TEXT("Y / LB"), TEXT("Services / Dock or launch"));
            if (Pilot.bCampaign) Help(TEXT("L3 / R3"), TEXT("Campaign / Job route"));
            if (Pilot.Link) Help(TEXT("LT"), TEXT("Trade"));
            else if (Pilot.Escort) Help(TEXT("LT"), TEXT("Toggle wingman"));
        }
    }
    else
    {
        Help(Key(EKeys::W) + TEXT(" ") + Key(EKeys::A) + TEXT(" ") + Key(EKeys::S) + TEXT(" ") + Key(EKeys::D) +
            TEXT(" / ") + Key(EKeys::Q) + TEXT(" ") + Key(EKeys::E), TEXT("Move   /   Descend, climb"));
        Help(TEXT("Hold ") + Key(EKeys::RightMouseButton), TEXT("Steer"));
        Help(Key(EKeys::LeftShift) + TEXT(" / ") + Key(EKeys::V) + TEXT(" / ") + Key(EKeys::X), TEXT("Boost   /   Cruise   /   Evade"));
        Help(Key(EKeys::LeftMouseButton) + TEXT(" / ") + Key(EKeys::Tab) + TEXT(" / ") + Key(EKeys::Y), TEXT("Lock   /   Nearest   /   Browse"));
        Help(Key(EKeys::SpaceBar) + TEXT(" / ") + Key(EKeys::T), TEXT("Auto fire   /   Cycle Pulse"));
        Help((Pilot.bTrial ? FString(TEXT("N")) : TEXT("Alt+") + Key(EKeys::N)) + TEXT(" / ") + Key(EKeys::P), TEXT("Marker   /   Autopilot on or off"));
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
            Help(TEXT("M or F4 / ") + Key(EKeys::N) + TEXT(" / F5"), TEXT("Map / Discoveries / Cockpit"));
            Help(TEXT("Shift + ") + Key(EKeys::P), TEXT("Follow locked target"));
            Help(TEXT("Alt+M   /   ") + Key(EKeys::J), TEXT("Sector   /   Use gate or relay"));
            Help(TEXT("Enter   /   ") + Key(EKeys::R), TEXT("Dock or launch   /   Repair"));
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
    }
    const TCHAR* ReturnHint=Pad.bActive ? TEXT("B / START") : TEXT("ESC / F6");
    K.Text(Menu.bReleasing ? (Pad.bActive ? TEXT("Release buttons and centre sticks to return") :
        TEXT("Release movement, Shift, fire, Enter and mouse buttons to return")) :
        Pad.bActive ? TEXT("D-pad    Select or change      A    Activate") :
        TEXT("Up / Down    Select       Left / Right    Change       Enter    Activate"),
        312,1042,Menu.bReleasing ? K.Amber : K.Ink,21);
    K.Hint({1572,1020,300,44},ReturnHint,TEXT("RETURN"));
}
