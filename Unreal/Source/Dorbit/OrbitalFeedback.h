#pragma once

#include "CoreMinimal.h"
#include "Encounter.h"

struct FOrbitalHUD;
struct FFlightMenu;
class APlayerController;
class FCanvas;

// Presentation history only. Contact ids index the same fixed roster as snapshots.
struct FFlightFeedback
{
    struct FMeter
    {
        float Target = 1, Shown = 1, Ghost = 1, Hold = 0, Flash = 0, Broken = 0, Since = .25f;
        void Update(float Fraction, float Delta, bool bSnap, bool bShield);
    };
    struct FNumber
    {
        FVector Point = FVector::ZeroVector;
        float Age = -1, Pop = 0, Fade = 1, Loss = 0, Maximum = 0;
        uint32 Owner = 0, Life = 0;
        int32 Lane = 0;
        bool bLock = false, bHull = false, bKill = false;
        FString Digits;
    };
    struct FHealth
    {
        uint32 Id = 0, Life = 0;
        float Shield = 0, Hull = 0;
        bool bAlive = false;
    };

    static constexpr float Lifetime = .95f, HitTime = .22f, KillTime = .6f;
    FMeter Shield, Hull;
    FNumber Numbers[24];
    FHealth Health[DorbitFlight::MaxContacts]{};
    int32 Next = 0;
    uint32 Map = 0, Life = 0, Lock = 0, HitTarget = 0, PaidContact = 0;
    float Intro = 0, Hit = 0, Kill = 0, Confirmation = 0, Toast = 0;
    FVector KillPoint = FVector::ZeroVector, ConfirmationPoint = FVector::ZeroVector;
    FString Receipt;
    bool bFlying = false, bPaused = false, bReduced = false, bShieldBroken = false;
    enum EPanel { Mission, Radar, Guidance, Ship, Target, Speed, Ammo, Controls };
    enum ENotice { Repair, Barrier, Cargo, Disconnect, Sealed, NoticeCount };
    float Clock = 0, Appeared[NoticeCount]{}, Seen[NoticeCount]{};

#if WITH_DEV_AUTOMATION_TESTS
    static void Check(class FAutomationTestBase& Test);
#endif
    void Update(const DorbitFlight::EncounterView& View, uint32 Sector, uint32 Selected,
        float ShieldLevel, float HullLevel, float Delta, bool bReduce);
    float Reveal(EPanel Panel) const;
    float Settle(ENotice Notice);
    void Draw(const FOrbitalHUD& Art, APlayerController& PC, const FFlightMenu& Options,
        TArray<FBox2D,TInlineAllocator<64>>& Reserved) const;
    void Rescue(const FOrbitalHUD& Art, int32 Ticks, FLinearColor Warning) const;
private:
    void Spawn(const DorbitFlight::ContactView& Unit, float Loss, float Maximum, bool bLocked, bool bHull);
};

// Canvas sprites and text use AlphaModulate. Instrument strokes read it when batched.
struct FPanelReveal
{
    FCanvas& Canvas;
    float Before;
    bool bMoving;
    FPanelReveal(const FOrbitalHUD& Art, float Amount, FVector2D Centre, bool bNotice = false);
    ~FPanelReveal();
};
