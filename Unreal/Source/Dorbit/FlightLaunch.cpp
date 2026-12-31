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
    Open(EPage::Home, 0, bSaved ? TEXT("Connected. Choose START when ready.") :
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

FFlightLaunch::EAction FFlightLaunch::Poll(APlayerController& PC, const FFlightGamepad& Pad, bool bOnline, bool bCanResume, bool bCanReset, int Hit)
{
    const auto Pressed = [&](FKey Key) { return PC.WasInputKeyJustPressed(Key) || Pad.Navigate(Key); };
    if (Page == EPage::Quit && FPlatformTime::Seconds() >= ResetDeadline)
    {
        Open(EPage::Home,0,TEXT("Quit cancelled."));
        return EAction::None;
    }
    if (Page == EPage::ConfirmReset && (!bCanReset || FPlatformTime::Seconds() >= ResetDeadline))
    {
        Open(EPage::Home, 0, TEXT("Guest reset cancelled."));
        return EAction::None;
    }
    if (Page == EPage::Connecting)
    {
        if (Pressed(EKeys::Escape) || Pressed(EKeys::Enter)) return EAction::Cancel;
        if (Hit != Station::Field) return EAction::None;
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
    const bool bFiveRows = Page == EPage::Home && bCanReset;
    const int32 Count = Page == EPage::Connecting ? 1 :
        Page == EPage::Quit || Page == EPage::ConfirmReset ? 2 : bFiveRows ? 5 : 4;
    const bool bClick = Hit >= 0;
    if (bClick)
    {
        if (Page == EPage::Connecting) return EAction::Cancel;
        if (Page == EPage::Home)
        {
            if (Hit == Station::Start) Row = 0;
            else if (Hit == Station::Connection) Row = 1;
            else if (Hit == Station::Settings) Row = 2;
            else if (Hit == Station::Quit) Row = 3;
            else if (Hit == Station::Reset && bCanReset) Row = 4;
            else return EAction::None;
        }
        else
        {
            if (Hit < Station::Field || Hit >= Station::Field+Count) return EAction::None;
            Row = Hit-Station::Field;
        }
        bReplace = true;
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
    else
    {
        ResetDeadline = FPlatformTime::Seconds() + 5.;
        Open(EPage::Quit);
    }
    return EAction::None;
}
