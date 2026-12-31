#pragma once

#include "CoreMinimal.h"

class APlayerController;

struct FFlightLaunch
{
    enum class EPage { Closed, Home, Address, Connecting, Quit, ConfirmReset };
    enum class EAction { None, Play, Settings, Connect, Cancel, Disconnect, Exit, ResetGuest };
    EPage Page = EPage::Closed;
    int32 Row = 0, AddressDigit = 0;
    bool bEnabled = false, bProbe = false, bReleasing = false;
    FString Host = TEXT("127.0.0.1"), Port = TEXT("7777");
    FString Notice;

    void Open(EPage Next, int32 Focus = 0, FString Message = {});
    bool Visible() const { return Page != EPage::Closed; }
    FString Endpoint() const { return Host + TEXT(":") + Port; }
    bool Validate();
    void EditAddress(const struct FFlightGamepad& Pad, TCHAR Add = 0, bool bClear = false, bool bErase = false);
    void Load(const FString& File);
    void Joined();
    EAction Poll(APlayerController& PC, const struct FFlightGamepad& Pad, bool bOnline, bool bCanResume, bool bCanReset, int Hit = -1);

private:
    FString Path;
    bool bReplace = true;
    double ResetDeadline = 0.;
};
