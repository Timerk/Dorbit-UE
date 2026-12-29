#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "FlightGamepadRules.h"

class APlayerController;

// One state per local player. Menu navigation is fixed, never looked up in
// the editable flight bindings. Button presses remember their original layer.
struct FFlightGamepad
{
    using G = DorbitFlight::Gamepad;
    G Settings;
    FString Path;
    bool bActive = false, bDisconnected = false, bCruise = false, bSettings = false;
    bool bTrade = false;
    bool bCapture = false, bSaveFailed = false;
    int32 Row = 0, Digit = 1;
    FVector2D Move = FVector2D::ZeroVector, Look = FVector2D::ZeroVector;
    int32 Horizontal = 0, Vertical = 0, ScrollX = 0, ScrollY = 0;
    uint32 Held = 0, Pressed = 0, Actions = 0, Levels = 0;
    double CruiseAge = 0., CycleAge = 0.;
    TArray<uint32> Visited;

    void Load(const FString& MenuPath);
    void Save();
    void Sample(APlayerController& PC, float Seconds, bool bFlight);
    void Suspend();
    void ResetPointer() { LastPointer.Reset(); Travel = MouseTime = 0.f; }
    void Update(uint32 Down, uint32 Edges, FVector2D LS, FVector2D RS, float Seconds, bool bFlight);
    bool AnyHeld() const { return bActive && (Held || !Move.IsNearlyZero() || !Look.IsNearlyZero()); }
    bool Tap(int32 Button) const { return (Pressed & (1u << Button)) != 0; }
    bool Down(int32 Button) const { return (Held & (1u << Button)) != 0; }
    bool Hit(int32 Action) const { return (Actions & (1u << Action)) != 0; }
    bool HeldAction(int32 Action) const { return (Levels & (1u << Action)) != 0; }
    bool Navigate(FKey Key) const;
    void Configure(APlayerController& PC);
    FString Label(int32 Action) const;
    static const TCHAR* Name(int32 Action);

private:
    FInputDeviceId Device = INPUTDEVICEID_NONE;
    int32 Latched[G::Buttons]{};
    int32 LastDirection = 0, LastScroll = 0;
    float Repeat = 0, ScrollRepeat = 0, MouseTime = 0;
    double Travel = 0.;
    TOptional<FVector2D> LastPointer;
    bool bAwake = false, bRelease = false;
    bool bAwaitNeutral = false, bAwaitReconnect = false;
};
