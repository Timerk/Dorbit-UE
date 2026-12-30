#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "StationConsole.h"

class APlayerController;
namespace DorbitFlight { struct EncounterView; }

// Local UI state. Shortcuts choose an existing command; the authority still
// checks inventory, target identity, cooldowns and fees.
struct FFlightDeck
{
    enum EPage { Bindings, Shortcuts, Instruments, Video, Pages };
    // Animation identities only. The saved cockpit page range ends at Pages.
    enum EPanel { PickerPanel = Pages, CrewPanel, InvitePanel, TradePanel, OptionsPanel, ControllerPanel };
    enum EInstrument { Speed, Target, Radar, Bar, Performance, Tips, Reticle, Destination, Objective, InstrumentCount };
    enum EShortcut { Empty, Pulse1, Pulse2, Pulse3, Pulse4, Kite1, Kite2, Kite3, Kite4,
        RookS, RookH, Single, Launcher, Unload, Repair, Watchdog, Quartermaster, Regulator, ShortcutCount };

    using FSlots = TArray<int32, TInlineAllocator<10>>;
    TArray<FKey> Keys;
    int32 Slots[10]{};
    FVector2D Offset[InstrumentCount]{};
    bool Hidden[InstrumentCount]{}, Explicit[InstrumentCount]{}, bSnap = true;
    int32 Percent[InstrumentCount]{};
    FIntPoint Ratio[InstrumentCount]{};
    int32 Introduction = 0;
    mutable Station::State Panels; // Motion only, never persisted.
    // Transient placement for this lock, independent of the saved instrument.
    uint32 ReadoutContact = 0;
    int32 ReadoutSide = 0;
    double ReadoutSince = 0.;
    FVector2D Nudges = FVector2D::ZeroVector;
    bool bCentreFPS = false;
    bool bPicker = false;
    int32 Assign = INDEX_NONE;
    FString Alert;
    double AlertUntil = 0.;
    void ClosePicker() { bPicker = false; Assign = INDEX_NONE; }
    EShortcut Shortcut(int32 Index, const FSlots& Shown);
    bool BarHit(const FSlots& Shown, FVector2D Mouse, double W, double H) const;
    EShortcut Choose(int32 Item);
    EShortcut NoAmmo(int32 Item);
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
        bool bMoving = false, bResize = false;
        int32 InitialPercent = 100;
        FVector2D Corner = FVector2D::ZeroVector, Extent = FVector2D::ZeroVector;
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
    // Transient conversion from viewport pixels to the flight design space.
    // Kept alongside placement so pointer input and preview use the drawn scale.
    float AutoScale = 1.f, ScaleLimit = 1.5f;
    void SetViewport(float Width, float Height);
    bool Placed(EInstrument Id) const { return Ratio[Id] != FIntPoint(-1,-1) || !Offset[Id].IsZero(); }
    FBox2D GaugeBounds(double W, double H, double Inset) const;
    int32 PreviewCount = 10;
    bool WrapBar(int32 Count) const;
    float DefaultBarFactor(int32 Count) const;
    float BarFactor(int32 Count) const;
    float Factor(EInstrument Id) const;
    bool ShouldShow(EInstrument Id, int32 Story, bool bLocked = false) const;
    void Toggle(EInstrument Id);
    FBox2D LayoutBounds(EInstrument Id, double W, double H) const;
    void MovePanel(EInstrument Id, FVector2D Corner, double W, double H);
    void Resize(EInstrument Id, int32 Value);
    bool LayoutPointer(FVector2D Mouse, double W, double H, bool bPressed, bool bDown, bool bReleased);
    FSlots VisibleSlots(const DorbitFlight::EncounterView& View, uint32 Pulse, uint32 Kite, bool bCampaign,
        bool bPreview = false) const;
    EShortcut Pressed(APlayerController& PC, const FSlots& Shown, bool bShowBar, bool& bClicked);
    FBox2D BarBounds(double W, double H, int32 Count, bool bPreview = false) const;
    FBox2D BarFootprint(double W, double H, int32 Count) const;
    FBox2D PickerBounds(double W, double H, int32 Count) const;
    int32 HitSlot(const FSlots& Shown, FVector2D Mouse, double W, double H) const;
    FVector2D Position(EInstrument Id, FVector2D Anchor, FVector2D Size, double W, double H) const;
};
