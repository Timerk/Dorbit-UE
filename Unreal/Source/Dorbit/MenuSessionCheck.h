#pragma once

#if WITH_EDITOR
#include "CoreMinimal.h"
#include "InputCoreTypes.h"

class AFlightPilot;
class APlayerController;
class FFlightLink;
namespace DorbitFlight { struct PilotAccount; class SectorWorld; }

class FMenuSessionCheck
{
public:
    bool Start(const FString& Mode, bool bDirect);
    void Tick(AFlightPilot& Pilot, APlayerController& PC);

private:
    enum class EStep
    {
        Launch, Guest, Thrust, Park, Private, Address, Port, Connect, Joining, Entered, Launching, Online,
        Partner, Invite, Pending, Withdraw, Reopen, Join, Draft, Offer, Confirm, Locked, Photograph, Cancel, ReturnFlight,
        FlightMenu, ResumeRow, ReturnRow, ReturnConfirm, Berth,
        TradeRow, TradeOpened, TradeClosed, TradeKey, TradeBack,
        PadInvite, PadOffer, PadReview, PadLocked, PartnerEdit, PadRelocked, PadCapture, PadCancel,
        PartnerInvite, PadReceive, PadAccept, PartnerTerms, PartnerLock, PartnerGone, PadBack,
        OnlineMenu,
        Disconnect, Recovery, Back, Resume, Resumed, Done
    };
    void Finish(const TCHAR* Error = nullptr);

    EStep Step = EStep::Launch;
    FKey Release;
    FString Port;
    FString TradeCapture;
    int32 Digit = 0;
    bool bRejected = false, bLost = false, bTrade = false;
    double Deadline = 0.;
    TWeakPtr<DorbitFlight::PilotAccount> Guest;
    const DorbitFlight::SectorWorld* Solo = nullptr;
    FVector Position = FVector::ZeroVector, Velocity = FVector::ZeroVector;
    uint32 GuestTick = 0, Sent = 0;
    uint32 Reviewed = 0, Credits = 0, OtherCredits = 0, Revision = 0, OtherRevision = 0;
    TSharedPtr<FFlightLink> Attempt;
    TSharedPtr<FFlightLink> Partner;
};
#endif
