#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

class APlayerController;
namespace DorbitFlight { struct EncounterView; }

// Local UI state. Shortcuts choose an existing command; the authority still
// checks inventory, target identity, cooldowns and fees.
struct FFlightDeck
{
    enum EPage { Bindings, Shortcuts, Instruments, Video, Pages };
    enum EInstrument { Speed, Target, Radar, Bar, Performance, Tips, InstrumentCount };
    enum EShortcut { Empty, Pulse1, Pulse2, Pulse3, Pulse4, Kite1, Kite2, Kite3, Kite4,
        RookS, RookH, Single, Launcher, Unload, Repair, Watchdog, ShortcutCount };

    using FSlots = TArray<int32, TInlineAllocator<10>>;
    TArray<FKey> Keys;
    int32 Slots[10]{};
    FVector2D Offset[InstrumentCount]{};
    bool Hidden[InstrumentCount]{};
    bool bCentreFPS = false;
    bool bVertical = false, bCustom = false, bReadFailed = false;
    bool bOpen = false, bListening = false, bReleasing = false, bSaveFailed = false;
    int32 Page = Bindings, Row = 0;
    enum EVideoRow { QualityRow, CapRow, ModeRow, SizeRow, SyncRow, RenderRow, ShadowRow, PostRow, FXRow, HUDRow, VideoRows };
    static constexpr int32 WindowSizes = 6, RenderScales = 4;
    int32 Quality = -1, FrameLimit = -1, WindowType = -1, WindowPreset = -1, VSyncChoice = -1;
    int32 RenderIndex = -1, ShadowLevel = -1, PostLevel = -1, FXLevel = -1, HudIndex = 2;
    bool bTypingCap = false;
    FString TypedCap;
    FString Path, Note;
    struct FDrag
    {
        int32 Item = INDEX_NONE, Slot = INDEX_NONE;
        FVector2D Start = FVector2D::ZeroVector;
        bool bMoving = false;
    };
    FDrag Drag;

    FFlightDeck();
    void Load(const FString& SettingsPath);
    void Save();
    void ResetPage();
    FKey Key(FKey Default) const;
    FString Caption(FKey Default) const;
    FKey SlotKey(int32 Index) const;
    bool Bind(int32 Index, FKey NewKey);
    bool Poll(APlayerController& PC, const struct FFlightGamepad& Pad, float Seconds);
    bool Pointer(FVector2D Mouse, double W, double H, bool bPressed, bool bDown, bool bReleased);
    void ApplyVideo() const;
    bool EditLimit(APlayerController& PC, const FFlightGamepad& Pad);
    static bool ValidCap(int32 Cap) { return !Cap || (Cap >= 30 && Cap <= 1000); }
    void AdjustVideo(int32 Direction, bool bCycle);
    void DescribeVideo(int32 Index, FString& Name, FString& Value) const;
    float HudFactor() const;
    float BarFactor() const
    {
        // At 16:9 reserve the enlarged dial and an 8-unit gutter on both
        // sides of ten 86-unit slots. Draw and hit testing use the same scale.
        const float Zoom = HudFactor();
        return bVertical ? FMath::Min(1.f, Zoom) :
            FMath::Min3(Zoom, 1.f, (1920.f - 988.f * Zoom) / 860.f);
    }
    FSlots VisibleSlots(const DorbitFlight::EncounterView& View, uint32 Pulse, uint32 Kite, bool bCampaign) const;
    EShortcut Pressed(APlayerController& PC, const FSlots& Shown, bool bShowBar, bool& bClicked) const;
    FBox2D BarBounds(double W, double H, int32 Count) const;
    int32 HitSlot(const FSlots& Shown, FVector2D Mouse, double W, double H) const;
    FVector2D Position(EInstrument Id, FVector2D Anchor, FVector2D Size, double W, double H) const;
};
