#include "FlightLaunch.h"

#include "FlightPilot.h"
#include "FlightReports.h"
#include "FlightLink.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Misc/FileHelper.h"

namespace
{
constexpr float LaunchX = 52.f, LaunchWidth = 328.f, LaunchY = 194.f, LaunchPitch = 56.f;

constexpr float ReportX = 428.f, ReportY = 26.f, ReportW = 504.f, ReportH = 109.f;

bool DecimalField(const FString& Text, int32 Length, int32 MaxValue)
{
    if (Text.IsEmpty() || Text.Len() > Length) return false;
    for (TCHAR C : Text)
        if (C < '0' || C > '9') return false;
    const int32 Value = FCString::Atoi(*Text);
    return Value <= MaxValue && LexToString(Value) == Text;
}
}

void FFlightLaunch::Open(EPage Next, int32 Focus, FString Message)
{
    Page = Next;
    Row = Focus;
    AddressDigit = 0;
    bReplace = true;
    Notice = MoveTemp(Message);
    bReleasing = Next == EPage::Closed;
}

bool FFlightLaunch::Validate()
{
    Host.TrimStartAndEndInline();
    Port.TrimStartAndEndInline();
    TArray<FString> Parts;
    Host.ParseIntoArray(Parts, TEXT("."), false);
    if (Parts.Num() != 4 || Host == TEXT("0.0.0.0") ||
        Parts.ContainsByPredicate([](const FString& Part) { return !DecimalField(Part, 3, 255); }))
    {
        Open(EPage::Address, 0, TEXT("Enter four IPv4 numbers, each from 0 to 255."));
        return false;
    }
    if (!DecimalField(Port, 5, 65535) || Port == TEXT("0"))
    {
        Open(EPage::Address, 1, TEXT("Enter a TCP port from 1 to 65535."));
        return false;
    }
    return true;
}

void FFlightLaunch::Load(const FString& File)
{
    Host = TEXT("127.0.0.1");
    Port = TEXT("7777");
    bEnabled = true;
    Path = File;
    FString Value;
    const int64 Size = Path.IsEmpty() ? 0 : IFileManager::Get().FileSize(*Path);
    if (Size > 0 && Size <= 64 &&
        FFileHelper::LoadFileToString(Value, *Path) && Value.Split(TEXT(":"), &Host, &Port) && !Validate())
    {
        Host = TEXT("127.0.0.1");
        Port = TEXT("7777");
    }
    Open(EPage::Home);
}

void FFlightLaunch::Joined()
{
    // Called only after login and the first validated owner snapshot.
    const bool bSaved = Path.IsEmpty() || (IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true) &&
        FFileHelper::SaveStringToFile(Endpoint(), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
    Open(EPage::Home, 0, bSaved ? TEXT("Connected. Choose Enter flight when ready.") :
        TEXT("Connected. Could not remember this address."));
}

void FFlightLaunch::EditAddress(const FFlightGamepad& Pad, TCHAR Add, bool bClear, bool bErase)
{
    using G = DorbitFlight::Gamepad;
    if (Page != EPage::Address || (Row != 0 && Row != 1)) return;
    AddressDigit = (AddressDigit + 10 + Pad.Horizontal) % 10;
    if (Pad.Tap(G::X)) Add = TCHAR('0' + AddressDigit);
    if (!Row && Pad.Tap(G::RB)) Add = '.';
    bErase |= Pad.Tap(G::Y);
    if (!Add && !bClear && !bErase) return;
    FString& Field = Row == 0 ? Host : Port;
    if (bClear || (Add && bReplace)) Field.Reset();
    if (bErase && !Field.IsEmpty()) Field.LeftChopInline(1);
    if (Add && Field.Len() < (Row ? 5 : 15)) Field.AppendChar(Add);
    bReplace = false;
    Notice.Reset();
}

FFlightLaunch::EAction FFlightLaunch::Poll(APlayerController& PC, const FFlightGamepad& Pad, bool bOnline, bool bCanResume, bool bCanReset)
{
    const auto Pressed = [&](FKey Key) { return PC.WasInputKeyJustPressed(Key) || Pad.Navigate(Key); };
    if (Page == EPage::ConfirmReset && (!bCanReset || FPlatformTime::Seconds() >= ResetDeadline))
    {
        Open(EPage::Home, 0, TEXT("Guest reset cancelled."));
        return EAction::None;
    }
    if (Page == EPage::Connecting)
    {
        if (Pressed(EKeys::Escape) || Pressed(EKeys::Enter)) return EAction::Cancel;
        if (!Pressed(EKeys::LeftMouseButton)) return EAction::None;
    }
    else if (Pressed(EKeys::Escape) || Pressed(EKeys::F7))
    {
        if (Page == EPage::Home) return bCanResume ? EAction::Play : EAction::None;
        Open(EPage::Home, Page == EPage::Quit ? 3 : Page == EPage::ConfirmReset ? 0 : 1);
        return EAction::None;
    }
    else if (Pressed(EKeys::F6))
    {
        if (Page == EPage::ConfirmReset) Open(EPage::Home);
        return EAction::Settings;
    }
    const bool bReport = Page == EPage::Home && FlightReports::Pending() != FlightReports::Notice::None;
    if (bReport && (Pressed(EKeys::D) || Pad.Tap(DorbitFlight::Gamepad::X)))
    {
        FlightReports::Dismiss();
        return EAction::None;
    }
    const bool bFiveRows = Page == EPage::Home && bCanReset;
    const float Pitch = bFiveRows ? 50.f : LaunchPitch;
    const int32 Count = Page == EPage::Connecting ? 1 :
        Page == EPage::Quit || Page == EPage::ConfirmReset ? 2 : bFiveRows ? 5 : 4;
    const bool bClick = Pressed(EKeys::LeftMouseButton);
    if (bClick)
    {
        int32 W = 0, H = 0;
        PC.GetViewportSize(W, H);
        const FFlightMenuLayout Layout(W, H);
        FVector2D Mouse;
        if (Layout.Scale <= 0 || !PC.GetMousePosition(Mouse.X, Mouse.Y)) return EAction::None;
        const auto Point = (Mouse - Layout.Offset) / Layout.Scale;
        if (bReport && Point.X >= ReportX && Point.X <= ReportX + ReportW &&
            Point.Y >= ReportY && Point.Y <= ReportY + ReportH)
        {
            FlightReports::Dismiss();
            return EAction::None;
        }
        const int32 Index = FMath::RoundToInt((Point.Y - LaunchY) / Pitch);
        if (Index < 0 || Index >= Count || Point.X < LaunchX || Point.X > LaunchX + LaunchWidth ||
            FMath::Abs(Point.Y - LaunchY - Index * Pitch) > 24.f) return EAction::None;
        Row = Index;
        bReplace = true;
        if (Page == EPage::Connecting) return EAction::Cancel;
    }
    else if (Pressed(EKeys::Up) || Pressed(EKeys::Down) || Pressed(EKeys::Tab))
    {
        Row = (Row + Count + (Pressed(EKeys::Up) ? -1 : 1)) % Count;
        bReplace = true;
        return EAction::None;
    }
    if (Page == EPage::Address && Row < 2)
    {
        if (Pressed(EKeys::Enter))
        {
            ++Row;
            bReplace = true;
            return EAction::None;
        }
        const FKey Numbers[] = {EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four,
            EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine};
        const FKey Keypad[] = {EKeys::NumPadZero, EKeys::NumPadOne, EKeys::NumPadTwo, EKeys::NumPadThree,
            EKeys::NumPadFour, EKeys::NumPadFive, EKeys::NumPadSix, EKeys::NumPadSeven, EKeys::NumPadEight, EKeys::NumPadNine};
        TCHAR Add = 0;
        for (int32 I = 0; I < 10; ++I)
            if (Pressed(Numbers[I]) || Pressed(Keypad[I])) Add = TCHAR('0' + I);
        if (!Row && (Pressed(EKeys::Period) || Pressed(EKeys::Decimal))) Add = '.';
        EditAddress(Pad, Add, Pressed(EKeys::Delete), Pressed(EKeys::BackSpace));
        return EAction::None;
    }
    if (!bClick && !Pressed(EKeys::Enter)) return EAction::None;
    if (Page == EPage::ConfirmReset)
    {
        const bool bConfirmed = Row == 1;
        Open(EPage::Home);
        return bConfirmed ? EAction::ResetGuest : EAction::None;
    }
    if (Page == EPage::Quit)
    {
        if (Row == 1) return EAction::Exit;
        Open(EPage::Home, 3);
    }
    else if (Page == EPage::Address)
    {
        if (Row == 2) return Validate() ? EAction::Connect : EAction::None;
        Open(EPage::Home, 1);
    }
    else if (Row == 0) return EAction::Play;
    else if (Row == 1)
    {
        if (bOnline) return EAction::Disconnect;
        Open(EPage::Address, 2);
    }
    else if (Row == 2) return EAction::Settings;
    else if (Row == 4 && bFiveRows)
    {
        ResetDeadline = FPlatformTime::Seconds() + 5.;
        Open(EPage::ConfirmReset);
    }
    else Open(EPage::Quit);
    return EAction::None;
}

void AFlightHUD::DrawLaunch(const AFlightPilot& Pilot)
{
    using Page = FFlightLaunch::EPage;
    const auto& Menu = Pilot.MainMenu;
    const FFlightMenuLayout Layout(Canvas->SizeX, Canvas->SizeY);
    const float S = Layout.Scale;
    const FLinearColor Ink(.006f, .014f, .025f), Tile(.023f, .047f, .068f), Ice(.2f, .81f, 1.f);
    const FLinearColor Amber(1.f, .43f, .045f), White(.94f, .97f, 1.f), Soft(.54f, .70f, .78f);
    const auto Box = [&](float X, float Y, float W, float H, FLinearColor Color)
    {
        DrawRect(Color, Layout.Offset.X + X * S, Layout.Offset.Y + Y * S, W * S, H * S);
    };
    const auto Text = [&](const FString& Run, float X, float Y, float Room, FLinearColor Color,
                          float Size = .58f, bool bTitle = false)
    {
        UFont* Face = bTitle ? SpeedFont.Get() : MenuFont.Get();
        float W = 0.f, H = 0.f;
        Canvas->TextSize(Face, Run, W, H);
        Size = FMath::Min(Size, Room / FMath::Max(W, 1.f));
        const auto Point = Layout.Offset + FVector2D(X, Y - H * Size * .5f) * S;
        FCanvasTextItem Item(FVector2D(FMath::RoundToFloat(Point.X), FMath::RoundToFloat(Point.Y)),
            FText::FromString(Run), Face, Color);
        Item.Scale = FVector2D(Size * S);
        Canvas->DrawItem(Item);
    };
    const bool bFiveRows = Menu.Page == Page::Home && Pilot.CanResetGuest();
    const auto Button = [&](int32 Index, const TCHAR* Label, const FString& Value = {})
    {
        const bool bFocus = Menu.Row == Index;
        const float Y = LaunchY + (bFiveRows ? 50.f : LaunchPitch) * Index;
        Box(LaunchX, Y - 24, LaunchWidth, 48, bFocus ? Amber : Tile);
        Text(Label, LaunchX + 16, Y, Value.IsEmpty() ? 285 : 98, bFocus ? Ink : White, .70f);
        if (!Value.IsEmpty()) Text(Value, LaunchX + 124, Y, 190, bFocus ? Ink : Ice, .68f);
        else if (bFocus) Text(TEXT(">"), LaunchX + 298, Y, 18, Ink, .8f);
    };

    // Keep the live ship and outpost visible between the navigation rail and session card.
    DrawRect(FLinearColor(0, .003f, .008f, .24f), 0, 0, Canvas->SizeX, Canvas->SizeY);
    Box(28, 26, 376, 488, Ink);
    Box(28, 26, 376, 3, Amber);
    Box(52, 61, 8, 40, Amber);
    Box(65, 69, 5, 24, Amber);
    Text(TEXT("DORBIT"), 84, 80, 260, White, 1.17f, true);
    Box(52, 119, 328, 1, Tile);
    Box(428, 393, 504, 121, Ink);
    Box(428, 393, 504, 2, Ice);
    FString Heading, Status, Hint, Footer;
    if (Menu.Page == Page::Address)
    {
        Text(TEXT("PRIVATE MULTIPLAYER"), 52, 143, 328, Ice);
        Button(0, TEXT("IPv4"), Menu.Host.IsEmpty() ? TEXT("_") : Menu.Host);
        Button(1, TEXT("TCP port"), Menu.Port.IsEmpty() ? TEXT("_") : Menu.Port);
        Button(2, TEXT("Connect"));
        Button(3, TEXT("Back"));
        Heading = TEXT("OPERATOR-ISSUED PILOT");
        Status = TEXT("Use a trusted LAN or VPN. Traffic is unencrypted.");
        Hint = TEXT("Set DORBIT_PILOT_FILE before launch. Only successful addresses are saved.");
        Footer = TEXT("Type to replace    Backspace to edit    Esc to go back");
    }
    else if (Menu.Page == Page::Connecting)
    {
        Text(TEXT("PRIVATE MULTIPLAYER"), 52, 143, 328, Ice);
        Button(0, TEXT("Cancel connection"));
        Heading = TEXT("CONNECTING    /    TCP");
        Status = Menu.Endpoint();
        Hint = FString::Printf(TEXT("Authenticating pilot    /    %d second timeout"), DorbitFlight::PilotAccess::TimeoutSeconds);
        Footer = TEXT("Enter or Esc to cancel");
    }
    else if (Menu.Page == Page::ConfirmReset)
    {
        Text(TEXT("RESET OFFLINE PROGRESS?"), 52, 143, 328, Amber);
        Button(0, TEXT("Keep current guest"));
        Button(1, TEXT("Start new guest"));
        Heading = TEXT("REPLACE THE OFFLINE GUEST");
        Status = TEXT("All guest progression will restart.");
        Hint = TEXT("A backup stays in Offline. Private pilots are unaffected.");
        Footer = TEXT("Confirm within five seconds    /    Esc to cancel");
    }
    else if (Menu.Page == Page::Quit)
    {
        Text(TEXT("QUIT DORBIT?"), 52, 143, 328, Ice);
        Button(0, TEXT("Keep playing"));
        Button(1, TEXT("Quit to desktop"));
        Heading = TEXT("END SESSION");
        Status = Pilot.Link ? TEXT("Your private pilot will disconnect.") : TEXT("Leave the game?");
        Hint = TEXT("Only saved progress carries over to the next session.");
        Footer = TEXT("Esc to go back");
    }
    else
    {
        const auto Report = FlightReports::Pending();
        if (Report != FlightReports::Notice::None)
        {
            Box(ReportX, ReportY, ReportW, ReportH, Ink);
            Box(ReportX, ReportY, 3, ReportH, Amber);
            Text(TEXT("PREVIOUS SESSION ENDED UNEXPECTEDLY"), 450, 49, 462, Amber);
            Text(Report == FlightReports::Notice::Saved ?
                TEXT("UTC times saved in DorbitUE / Reports / LastSession.txt") :
                TEXT("Could not save a local report."), 450, 80, 462, White);
            Text(Pilot.Menu.Pad.bActive ? TEXT("Report stays local.    X    Dismiss") :
                TEXT("Report stays local.    Press D or click here to dismiss."), 450, 111, 462, Soft);
        }
        Text(TEXT("MAIN MENU"), 52, 143, 328, Ice);
        Button(0, Pilot.Link ? TEXT("Enter flight") : Pilot.Solo ? TEXT("Resume guest flight") : TEXT("Fly offline"));
        Button(1, Pilot.Link ? TEXT("Disconnect") : TEXT("Private multiplayer"));
        Button(2, TEXT("Settings and controls"));
        Button(3, TEXT("Quit to desktop"));
        if (bFiveRows) Button(4, TEXT("Reset guest progress"));
        if (Pilot.Link)
        {
            Heading = TEXT("ONLINE    /    ") + Menu.Endpoint();
            Status = Pilot.Link->Status();
            Hint = TEXT("Flight continues here. The server saves your pilot.");
        }
        else if (Pilot.Solo)
        {
            Heading = TEXT("OFFLINE GUEST    /    PAUSED");
            Status = FString::Printf(TEXT("%u CR     /     Hull %.0f     Shield %.0f"),
                Pilot.Combat.View.credits, Pilot.Combat.View.pilotHull, Pilot.Combat.View.pilotShield);
            Hint = !Pilot.GuestWarning.IsEmpty() ? Pilot.GuestWarning :
                Pilot.bSaveError ? TEXT("Progress may be lost. Quit and check the save folder.") :
                TEXT("Progress saves on this device. Switching keeps your flight paused.");
        }
        else
        {
            Heading = TEXT("M1    /    OUTPOST 01");
            Status = TEXT("Choose a flight");
            Hint = TEXT("Fly a guest saved on this device or join your private server.");
        }
        Footer = TEXT("Up / Down    Select      Enter    Open      F6    Settings");
    }
    Text(Heading, 450, 418, 462, Ice);
    Text(Status, 450, 451, 462, White, .79f);
    Text(Hint, 450, 488, 462, Soft);
    if (Pilot.bSaveError) Text(TEXT("Guest save failed. Progress may be lost."), 52, 426, 328, Amber);
    else Text(Menu.Notice, 52, bFiveRows ? 438 : 426, 328, Amber);
    Box(52, 459, 328, 1, Tile);
    if (Pilot.Menu.Pad.bActive)
    {
        Footer = TEXT("D-pad    Select       A    Open       B    Back");
        if (Menu.Page == Page::Address && Menu.Row < 2)
        {
            Text(FString::Printf(TEXT("Left / Right    Digit    < %d >      X    Enter digit"), Menu.AddressDigit),
                52, 476, 328, Ice);
            Footer = Menu.Row == 0 ? TEXT("RB    Dot      Y    Erase      A    Next      B    Back") :
                TEXT("Y    Erase      A    Next      B    Back");
            Text(Footer, 52, 500, 328, Soft);
            return;
        }
    }
    Text(Footer, 52, 485, 328, Soft);
}
