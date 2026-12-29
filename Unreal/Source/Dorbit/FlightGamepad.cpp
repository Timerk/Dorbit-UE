#include "FlightGamepad.h"

#include "GameFramework/InputDeviceLibrary.h"
#include "GameFramework/InputDeviceSubsystem.h"
#include "GameFramework/InputSettings.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"

const TCHAR* FFlightGamepad::Name(int32 Action)
{
    static const TCHAR* Names[] = {TEXT("Hold for second function"), TEXT("Automatic fire"), TEXT("Boost"),
        TEXT("Cycle from reticle"), TEXT("Rise"), TEXT("Descend"), TEXT("Fire rocket"), TEXT("Load or fire launcher"),
        TEXT("Toggle cruise"), TEXT("Evade"), TEXT("Sector map"), TEXT("Gate jump"), TEXT("Relay jump"),
        TEXT("Repair"), TEXT("Autopilot"), TEXT("Select at reticle"), TEXT("Discoveries"),
        TEXT("Quickslot 1"), TEXT("Quickslot 2"), TEXT("Quickslot 3"), TEXT("Quickslot 4"), TEXT("Quickslot 5"),
        TEXT("Quickslot 6"), TEXT("Quickslot 7"), TEXT("Quickslot 8"), TEXT("Quickslot 9"), TEXT("Quickslot 10")};
    static_assert(UE_ARRAY_COUNT(Names) == G::Actions);
    return Names[Action];
}

FString FFlightGamepad::Label(int32 Action) const
{
    static const TCHAR* Buttons[] = {TEXT("A"), TEXT("B"), TEXT("X"), TEXT("Y"), TEXT("LB"), TEXT("RB"),
        TEXT("LT"), TEXT("RT"), TEXT("L3"), TEXT("R3"), TEXT("View"), TEXT("Up"), TEXT("Right"),
        TEXT("Down"), TEXT("Left"), TEXT("Start")};
    static_assert(UE_ARRAY_COUNT(Buttons) == G::Buttons);
    const int32 Code = Settings.codes[Action];
    if (Code < G::chord) return Buttons[Code];
    return FString(Buttons[Settings.codes[G::Modifier]]) + TEXT("+") + Buttons[Code - G::chord];
}

void FFlightGamepad::Load(const FString& MenuPath)
{
    *this = {};
    if (MenuPath.IsEmpty()) return;
    Path = FPaths::ChangeExtension(MenuPath, TEXT("pad.ini"));
    if (!FPaths::FileExists(Path)) return;
    FConfigFile File;
    File.Read(Path);
    auto Read = [&](const TCHAR* Key, int32 Low, int32 High, int32 Fallback)
    {
        FString Raw;
        if (!File.GetString(TEXT("Gamepad"), Key, Raw) || Raw.IsEmpty() || Raw.Len() > 3) return Fallback;
        const int32 Number = FCString::Atoi(*Raw);
        return Raw == LexToString(Number) && Number >= Low && Number <= High ? Number : Fallback;
    };
    Settings.sensitivity = Read(TEXT("Sensitivity"), 25, 300, 100);
    Settings.deadZone = Read(TEXT("DeadZone"), 5, 40, 15);
    File.GetBool(TEXT("Gamepad"), TEXT("InvertY"), Settings.invert);
    for (int32 I = 0; I < G::Actions; ++I)
        Settings.codes[I] = Read(*FString::Printf(TEXT("Bind%d"), I), 0, G::chord * 2 - 1, Settings.codes[I]);
    if (!Settings.valid()) Settings.codes = G().codes;
}

void FFlightGamepad::Save()
{
    if (Path.IsEmpty()) return;
    FConfigFile File;
    File.SetInt64(TEXT("Gamepad"), TEXT("Sensitivity"), Settings.sensitivity);
    File.SetInt64(TEXT("Gamepad"), TEXT("DeadZone"), Settings.deadZone);
    File.SetBool(TEXT("Gamepad"), TEXT("InvertY"), Settings.invert);
    for (int32 I = 0; I < G::Actions; ++I)
        File.SetInt64(TEXT("Gamepad"), *FString::Printf(TEXT("Bind%d"), I), Settings.codes[I]);
    FString Data;
    File.WriteToString(Data);
    bSaveFailed = !IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true) ||
        !FFileHelper::SaveStringToFile(Data, *Path);
}

void FFlightGamepad::Suspend()
{
    bActive = bCapture = false;
    ResetPointer();
    bAwaitNeutral = false;
    Update(0, 0, FVector2D::ZeroVector, FVector2D::ZeroVector, 0.f, false);
    bAwaitNeutral = true;
    bAwaitReconnect |= bDisconnected;
}

void FFlightGamepad::Sample(APlayerController& PC, float Seconds, bool bFlight)
{
    static const FKey Buttons[] = {EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_FaceButton_Right,
        EKeys::Gamepad_FaceButton_Left, EKeys::Gamepad_FaceButton_Top, EKeys::Gamepad_LeftShoulder,
        EKeys::Gamepad_RightShoulder, EKeys::Gamepad_LeftTriggerAxis, EKeys::Gamepad_RightTriggerAxis,
        EKeys::Gamepad_LeftThumbstick, EKeys::Gamepad_RightThumbstick, EKeys::Gamepad_Special_Left,
        EKeys::Gamepad_DPad_Up, EKeys::Gamepad_DPad_Right, EKeys::Gamepad_DPad_Down, EKeys::Gamepad_DPad_Left,
        EKeys::Gamepad_Special_Right};
    static_assert(UE_ARRAY_COUNT(Buttons) == G::Buttons);
    bDisconnected = bActive && Device.IsValid() &&
        UInputDeviceLibrary::GetInputDeviceConnectionState(Device) == EInputDeviceConnectionState::Disconnected;
    if (!PC.PlayerInput || (!FApp::HasFocus() && !FApp::IsUnattended()) || bDisconnected)
    {
        Suspend();
        return;
    }
    if (bAwaitReconnect && Device.IsValid() &&
        UInputDeviceLibrary::GetInputDeviceConnectionState(Device) == EInputDeviceConnectionState::Connected)
        bAwaitReconnect = false;
    const auto Raw = [&](const FKey& Key) { return PC.PlayerInput->GetRawKeyValue(Key); };
    const FVector2D LS(Raw(EKeys::Gamepad_LeftX), Raw(EKeys::Gamepad_LeftY));
    const FVector2D RS(Raw(EKeys::Gamepad_RightX), Raw(EKeys::Gamepad_RightY));
    uint32 State = 0, Edges = 0;
    for (int32 I = 0; I < G::Buttons; ++I)
    {
        const FKey& Key = Buttons[I];
        const bool bAxis = I == G::LT || I == G::RT;
        const bool bDown = bAxis ? G::trigger(Raw(Key), Down(I)) : PC.IsInputKeyDown(Key);
        if (bDown) State |= 1u << I;
        if (bAxis ? bDown && !Down(I) : PC.WasInputKeyJustPressed(Key)) Edges |= 1u << I;
    }
    // GameAndUI releases mouse capture. Raw MouseX/Y are then zero even
    // though the viewport cursor is moving. Seed on the pad activation frame.
    FVector2D Pointer;
    const bool bPointer = PC.GetMousePosition(Pointer.X, Pointer.Y);
    if (!bActive || !bPointer) ResetPointer();
    if (bActive)
    {
        static const TArray<FKey> Keys = []
        {
            TArray<FKey> All;
            EKeys::GetAllKeys(All);
            All.RemoveAll([](const FKey& K) { return K.IsGamepadKey() || K.IsAxis1D() ||
                K.IsAxis2D() || K.IsAxis3D() || K == EKeys::AnyKey; });
            return All;
        }();
        MouseTime += Seconds;
        if (MouseTime > .4f) { MouseTime = 0; Travel = 0.; }
        if (bPointer && LastPointer.IsSet()) Travel += FVector2D::Distance(Pointer, LastPointer.GetValue());
        if (Travel >= 12. || (PC.WasInputKeyJustPressed(EKeys::AnyKey) &&
            Keys.ContainsByPredicate([&](const FKey& K) { return PC.WasInputKeyJustPressed(K); })))
        {
            bActive = false;
            ResetPointer();
        }
    }
    Update(State, Edges, LS, RS, Seconds, bFlight);
    if (bActive && bPointer) LastPointer = Pointer;
    if (bActive)
        if (auto* Devices = UInputDeviceSubsystem::Get())
            Device = Devices->GetMostRecentlyUsedInputDeviceId(PC.GetPlatformUserId(), EHardwareDevicePrimaryType::Gamepad);
}

void FFlightGamepad::Update(uint32 State, uint32 Edges, FVector2D LS, FVector2D RS, float Seconds, bool bFlight)
{
    // Missing devices also report zeroes. Wait for a reconnect or activity
    // from a replacement pad, then a neutral sample before accepting input.
    // This guard covers menus too, including purchases and confirmations.
    if (bAwaitNeutral)
    {
        const double Dead = Settings.deadZone * .01;
        if (State || Edges || LS.Size() > Dead || RS.Size() > Dead) bAwaitReconnect = false;
        else if (!bAwaitReconnect) bAwaitNeutral = false;
        return;
    }
    const bool bMoved = LS.Size() >= .45 || RS.Size() >= .45;
    if (Edges || (bMoved && !bAwake)) bActive = true;
    bAwake = bMoved;
    Held = State;
    Pressed = Edges;
    Move = bActive ? LS * Settings.scale(LS.Size(), 1.3) : FVector2D::ZeroVector;
    Look = bActive ? RS * Settings.scale(RS.Size(), 1.7) : FVector2D::ZeroVector;
    const auto Step = [&](int32 X, int32 Y, int32& Last, float& Delay, int32& OutX, int32& OutY)
    {
        const int32 Direction = X + 3 * Y;
        Delay -= Seconds;
        const bool bFire = Direction && (Direction != Last || Delay <= 0);
        if (bFire) Delay = Direction == Last ? .105f : .35f;
        OutX = bFire ? X : 0;
        OutY = bFire ? Y : 0;
        Last = Direction;
    };
    const auto Axis = [](double V) { return int32(V > .55) - int32(V < -.55); };
    Step(Axis(LS.X), -Axis(LS.Y), LastDirection, Repeat, Horizontal, Vertical);
    Step(Axis(RS.X), -Axis(RS.Y), LastScroll, ScrollRepeat, ScrollX, ScrollY);
    if (!bActive) Horizontal = Vertical = ScrollX = ScrollY = 0;
    if (Tap(G::Up) || Tap(G::Down)) Vertical = Tap(G::Down) ? 1 : -1;
    if (Tap(G::Left) || Tap(G::Right)) Horizontal = Tap(G::Right) ? 1 : -1;
    Actions = Levels = 0;
    CycleAge += Seconds;
    if (!bActive || !bFlight || Tap(G::Start))
    {
        bCruise = false;
        Visited.Reset();
        for (auto& Action : Latched) Action = G::Actions;
        bRelease = AnyHeld();
        return;
    }
    if (bRelease)
    {
        bRelease = AnyHeld();
        Move = Look = FVector2D::ZeroVector;
        Pressed = 0;
        return;
    }
    for (int32 I = 0; I < G::Start; ++I)
    {
        int32& Action = Latched[I];
        if (Tap(I))
        {
            Action = Settings.action(I, Down(Settings.codes[G::Modifier]));
            if (Action != G::Actions) Actions |= 1u << Action;
        }
        if (!Down(I)) Action = G::Actions;
        else if (Action != G::Actions) Levels |= 1u << Action;
    }
    if (Hit(G::Cruise))
    {
        bCruise = !bCruise;
        CruiseAge = 0.;
    }
    CruiseAge += Seconds;
    Look *= 1.9 * Settings.sensitivity * .01;
    if (Settings.invert) Look.Y *= -1.;
}

bool FFlightGamepad::Navigate(FKey Key) const
{
    return (Key == EKeys::Up && Vertical < 0) || (Key == EKeys::Down && Vertical > 0) ||
        (Key == EKeys::Left && Horizontal < 0) || (Key == EKeys::Right && Horizontal > 0) ||
        (Key == EKeys::Enter && Tap(G::A)) || (Key == EKeys::Escape && (Tap(G::B) || Tap(G::Start)));
}

void FFlightGamepad::Configure(APlayerController& PC)
{
    const auto Key = [&](FKey K) { return PC.WasInputKeyJustPressed(K); };
    if (bCapture)
    {
        if (Tap(G::Start) || Key(EKeys::Escape)) { bCapture = false; return; }
        const int32 Shift = Settings.codes[G::Modifier];
        for (int32 I = 0; I < G::Start; ++I)
            if (Tap(I) && Settings.bind(Row - 3, I + (Down(Shift) && Row != 3 ? G::chord : 0)))
            {
                bCapture = false;
                Save();
                return;
            }
        return;
    }
    if (Navigate(EKeys::Escape) || Key(EKeys::Escape) || Key(EKeys::F6)) { bSettings = false; return; }
    const int32 Count = G::Actions + 4;
    const int32 Jump = 8 * (int32(Tap(G::RB)) - int32(Tap(G::LB)));
    Row = (Row + Count + Vertical + Jump + int32(Key(EKeys::Down)) - int32(Key(EKeys::Up))) % Count;
    const bool bAccept = Tap(G::A) || Key(EKeys::Enter);
    const int32 Change = Horizontal + int32(Key(EKeys::Right)) - int32(Key(EKeys::Left));
    if (Row == 0 && Change) Settings.sensitivity = FMath::Clamp(Settings.sensitivity + Change * 5, 25, 300);
    else if (Row == 1 && Change) Settings.deadZone = FMath::Clamp(Settings.deadZone + Change, 5, 40);
    else if (Row == 2 && (Change || bAccept)) Settings.invert = !Settings.invert;
    else if (Row == Count - 1 && bAccept) Settings = {};
    else
    {
        if (bAccept && Row >= 3) bCapture = true;
        return;
    }
    Save();
}
