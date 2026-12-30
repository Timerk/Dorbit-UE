#include "FlightDeck.h"
#include "FlightLayout.h"
#include "InstrumentRules.h"

#include "FlightPilot.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"

namespace DeckUI
{
using D = FFlightDeck;
struct FBinding { FKey Key; const TCHAR* Name; };
const TArray<FBinding>& Defaults()
{
    static const TArray<FBinding> List = {
        {EKeys::W,TEXT("Forward")}, {EKeys::S,TEXT("Reverse")}, {EKeys::A,TEXT("Strafe left")},
        {EKeys::D,TEXT("Strafe right")}, {EKeys::Q,TEXT("Descend")}, {EKeys::E,TEXT("Climb")},
        {EKeys::V,TEXT("Cruise")}, {EKeys::X,TEXT("Evade")}, {EKeys::C,TEXT("Orbit camera")},
        {EKeys::SpaceBar,TEXT("Laser fire")}, {EKeys::F,TEXT("Fire Kite")}, {EKeys::G,TEXT("Rook launcher")},
        {EKeys::T,TEXT("Cycle Pulse")}, {EKeys::K,TEXT("Cycle Kite")}, {EKeys::O,TEXT("Select Rook")},
        {EKeys::U,TEXT("Unload")}, {EKeys::Y,TEXT("Browse contacts")}, {EKeys::H,TEXT("Show HUD")},
        {EKeys::LeftShift,TEXT("Boost")}, {EKeys::RightMouseButton,TEXT("Hold to steer")},
        {EKeys::LeftMouseButton,TEXT("Select under cursor")}, {EKeys::Tab,TEXT("Nearest target")},
        {EKeys::R,TEXT("Repair hull")}, {EKeys::P,TEXT("Autopilot")}, {EKeys::J,TEXT("Gate or relay jump")},
        {EKeys::N,TEXT("Discovery journal")},
        // Keep the ten slot bindings together, in bar order. Keys belong to positions.
        {EKeys::One,TEXT("Quickslot 1")}, {EKeys::Two,TEXT("Quickslot 2")}, {EKeys::Three,TEXT("Quickslot 3")},
        {EKeys::Four,TEXT("Quickslot 4")}, {EKeys::Five,TEXT("Quickslot 5")}, {EKeys::Six,TEXT("Quickslot 6")},
        {EKeys::Seven,TEXT("Quickslot 7")}, {EKeys::Eight,TEXT("Quickslot 8")}, {EKeys::Nine,TEXT("Quickslot 9")},
        {EKeys::Zero,TEXT("Quickslot 10")}
    };
    return List;
}
constexpr const TCHAR* Titles[] = {TEXT("Controls"), TEXT("Quickslots"), TEXT("HUD layout"), TEXT("Graphics")};
constexpr const TCHAR* Instruments[] = {TEXT("Ship status and speed"), TEXT("Target"), TEXT("Radar"),
    TEXT("Quickslots"), TEXT("Frame rate"), TEXT("Key hints"), TEXT("Reticle"), TEXT("Destination"), TEXT("Objective")};
constexpr const TCHAR* Names[] = {TEXT("Empty"), TEXT("Pulse I"), TEXT("Pulse II"), TEXT("Pulse III"), TEXT("Pulse IV"),
    TEXT("Kite I"), TEXT("Kite II"), TEXT("Kite III"), TEXT("Kite IV"), TEXT("Rook S"), TEXT("Rook H"),
    TEXT("Fire Kite"), TEXT("Launcher"), TEXT("Unload"), TEXT("Repair"), TEXT("Watchdog"),
    TEXT("Quartermaster"), TEXT("Regulator")};
constexpr int32 Limits[] = {0, 30, 60, 90, 120, 144};
static_assert(UE_ARRAY_COUNT(Names) == D::ShortcutCount && UE_ARRAY_COUNT(Instruments) == D::InstrumentCount);

bool Allowed(int32 Index, FKey Key)
{
    // Do not turn an ordinary pointer click or Shift chord into thrust,
    // fire or a quickslot. Check the displaced key before swapping, too.
    if (Key == EKeys::LeftMouseButton || Key == EKeys::LeftShift)
        return Defaults()[Index].Key == Key;
    if (Defaults().ContainsByPredicate([&](const FBinding& B){ return B.Key == Key; })) return true;
    for (const FKey& Extra : {EKeys::MiddleMouseButton, EKeys::ThumbMouseButton, EKeys::ThumbMouseButton2,
            EKeys::NumPadZero, EKeys::NumPadOne, EKeys::NumPadTwo, EKeys::NumPadThree, EKeys::NumPadFour,
            EKeys::NumPadFive, EKeys::NumPadSix, EKeys::NumPadSeven, EKeys::NumPadEight, EKeys::NumPadNine,
            EKeys::LeftBracket, EKeys::RightBracket, EKeys::Comma, EKeys::Period, EKeys::Slash})
        if (Key == Extra) return true;
    return false;
}
int32 Count(int32 Page)
{
    return Page == D::Bindings ? Defaults().Num() : Page == D::Shortcuts ? 11 : Page == D::Instruments ? int32(D::InstrumentCount) : int32(D::VideoRows);
}
constexpr float Pitch = 72.f, Tile = 68.f;
constexpr float FlightWidth = 80.f, FlightHeight = 94.f, Gap = 6.f;
float FlightPitch(bool bVertical) { return (bVertical ? FlightHeight : FlightWidth) + Gap; }
constexpr int32 LayoutVersion = 2;

// Unversioned files store displacements from the old flight instruments.
// Translate only instruments the pilot moved. Position() clamps their new
// footprints to the actual viewport, including on ultrawide displays.
void MigrateLayout(D& Deck)
{
    const auto Shift = [&](D::EInstrument Id, double X, double Y)
    {
        auto& P = Deck.Offset[Id];
        if (P.IsZero()) return;
        P.X = FMath::Clamp(P.X + X, -1920., 1920.);
        P.Y = FMath::Clamp(P.Y + Y, -1080., 1080.);
    };
    const double Inset = Deck.bVertical && !Deck.Hidden[D::Bar] ? 92. : 0.;
    Shift(D::Speed, 54. - (32. + Inset), 304. - 166.);
    Shift(D::Radar, 382. - 350., 488. - 34.);
    // Both hint strips are centred. Keep the primary line at its old height.
    Shift(D::Tips, -Inset, -6.);
    // FPS changed from centre to right anchoring. Its delta depends on
    // the viewport width, which isn't known when reading the settings.
    Deck.bCentreFPS = !Deck.Offset[D::Performance].IsZero();

    // A moved bar already showed every occupied slot, even in the tutorial.
    int32 Occupied = 0;
    for (int32 Action : Deck.Slots) if (Action != D::Empty) ++Occupied;
    const double Extra = Occupied * (FlightPitch(Deck.bVertical) - Pitch) * .5;
    if (Deck.bVertical) Shift(D::Bar, 32. - 12., Extra);
    else Shift(D::Bar, Extra, 188. - 224.);
}
constexpr double PreviewGap = 24.;
FBox2D Panel(double W, double H, bool bVertical)
{
    const FVector2D Size(820., 660.);
    // Reserve room below the editor for the horizontal quickslot preview.
    const FVector2D Corner((W - Size.X) * .5, (H - Size.Y - (bVertical ? 0. : Tile + PreviewGap)) * .5);
    return {Corner, Corner + Size};
}

FBox2D Tab(FVector2D Origin, int32 Page)
{
    const FVector2D Corner = Origin + FVector2D(36 + 187 * Page, 88);
    return {Corner, Corner + FVector2D(183, 42)};
}

FBox2D Picker(FVector2D Origin, int32 Action)
{
    // Append new actions to preserve saved slot IDs. Clear stays last.
    static_assert(D::ShortcutCount == 18);
    const int32 Cell = Action == D::Empty ? D::ShortcutCount - 1 : Action - 1;
    const FVector2D Corner = Origin + FVector2D(36 + 150 * (Cell % 5), 182 + 75 * (Cell / 5));
    return {Corner, Corner + FVector2D(146, Tile)};
}

FBox2D Plus(FBox2D Bar, bool bVertical, double W)
{
    const double X = Bar.Max.X + 48. <= W ? Bar.Max.X + 4. : Bar.Min.X - 46.;
    const FVector2D P(X, Bar.Min.Y + (bVertical ? 0. : 26.));
    return {P, P + FVector2D(42.)};
}

FVector2D Popup(FBox2D Bar, bool bVertical, double W, double H)
{
    if (bVertical)
        return {Bar.GetCenter().X < W * .5 ? W - 788. : 16., (H - 360.) * .5};
    return {(W - 772.) * .5, Bar.GetCenter().Y < H * .5 ? H - 366. : 6.};
}

FBox2D LiveTile(FVector2D Origin, int32 A)
{
    return Picker(Origin - FVector2D(24., 124.), A);
}

FBox2D Rotate(FVector2D Origin)
{
    return {Origin + FVector2D(556, 488), Origin + FVector2D(780, 530)};
}

int32 TileAt(const FBox2D& Bounds, FVector2D Mouse, bool bVertical, bool bEditor)
{
    if (!Bounds.IsInsideOrOn(Mouse)) return INDEX_NONE;
    const auto P = Mouse - Bounds.Min;
    const double Along = bVertical ? P.Y : P.X;
    const double Span = bVertical ? Bounds.GetSize().Y : Bounds.GetSize().X;
    const double Step = bEditor ? Pitch : FlightPitch(bVertical);
    if (Along >= Span || FMath::Fmod(Along, Step) >= (bEditor ? Tile : Step - Gap)) return INDEX_NONE;
    return int32(Along / Step);
}

FString ShortKey(FKey Key)
{
    if (Key == EKeys::SpaceBar) return TEXT("Space");
    if (Key == EKeys::LeftShift) return TEXT("Shift");
    if (Key == EKeys::LeftMouseButton) return TEXT("LMB");
    if (Key == EKeys::RightMouseButton) return TEXT("RMB");
    if (Key == EKeys::MiddleMouseButton) return TEXT("M3");
    if (Key == EKeys::ThumbMouseButton) return TEXT("M4");
    if (Key == EKeys::ThumbMouseButton2) return TEXT("M5");
    if (Key == EKeys::LeftBracket) return TEXT("[");
    if (Key == EKeys::RightBracket) return TEXT("]");
    if (Key == EKeys::Comma) return TEXT(",");
    if (Key == EKeys::Period) return TEXT(".");
    if (Key == EKeys::Slash) return TEXT("/");
    const FKey Numbers[] = {EKeys::NumPadZero,EKeys::NumPadOne,EKeys::NumPadTwo,EKeys::NumPadThree,
        EKeys::NumPadFour,EKeys::NumPadFive,EKeys::NumPadSix,EKeys::NumPadSeven,EKeys::NumPadEight,EKeys::NumPadNine};
    for (int32 I=0; I<10; ++I)
        if (Key == Numbers[I]) return FString::Printf(TEXT("N%d"), I);
    return Key.GetDisplayName().ToString();
}
}

FFlightDeck::FFlightDeck()
{
    for (int32 I = 0; I < InstrumentCount; ++I)
    {
        Offset[I] = FVector2D::ZeroVector;
        Ratio[I] = FIntPoint(-1,-1);
        Percent[I] = 100;
    }
    for (const auto& Entry : DeckUI::Defaults()) Keys.Add(Entry.Key);
    Slots[0] = Pulse1; Slots[1] = Pulse2; Slots[2] = Pulse3; Slots[3] = Pulse4;
    Slots[4] = Kite1; Slots[5] = RookS; Slots[6] = Single; Slots[7] = Launcher; Slots[8] = Unload;
}

FKey FFlightDeck::Key(FKey Default) const
{
    const int32 At = DeckUI::Defaults().IndexOfByPredicate([&](const auto& B){ return B.Key == Default; });
    return At == INDEX_NONE ? Default : Keys[At];
}

FString FFlightDeck::Caption(FKey Default) const
{
    return DeckUI::ShortKey(Key(Default));
}

FKey FFlightDeck::SlotKey(int32 Index) const
{
    return Keys[Keys.Num() - int32(UE_ARRAY_COUNT(Slots)) + Index];
}

bool FFlightDeck::Bind(int32 Index, FKey NewKey)
{
    if (!Keys.IsValidIndex(Index) || !DeckUI::Allowed(Index, NewKey)) return false;
    const int32 Other = Keys.Find(NewKey);
    if (Other != INDEX_NONE && !DeckUI::Allowed(Other, Keys[Index])) return false;
    if (Other != INDEX_NONE) Keys[Other] = Keys[Index];
    Keys[Index] = NewKey;
    return true;
}

void FFlightDeck::Load(const FString& SettingsPath)
{
    *this = FFlightDeck();
    if (SettingsPath.IsEmpty()) return;
    Path = FPaths::GetPath(SettingsPath) / TEXT("Cockpit.ini");
    if (!FPaths::FileExists(Path)) return;
    FString Contents;
    if (IFileManager::Get().FileSize(*Path) > 65536 || !FFileHelper::LoadFileToString(Contents, *Path))
    {
        bReadFailed = true;
        return;
    }
    FConfigFile File;
    File.ProcessInputFileContents(Contents, Path);
    bReadFailed = !File.Contains(TEXT("Controls")) && !File.Contains(TEXT("Cockpit"));
    const auto Read = [&](const TCHAR* Name, int32 Fallback, int32 Low, int32 High)
    {
        FString Value;
        if (!File.GetString(TEXT("Cockpit"), Name, Value)) return Fallback;
        if (Value.Len() <= 5)
        {
            const int32 Number = FCString::Atoi(*Value);
            if (Value == LexToString(Number) && Number >= Low && Number <= High) return Number;
        }
        bReadFailed = true;
        return Fallback;
    };
    const auto Flag = [&](const TCHAR* Name)
    {
        FString Value;
        if (!File.GetString(TEXT("Cockpit"), Name, Value)) return false;
        if (Value.Equals(TEXT("True"), ESearchCase::IgnoreCase) || Value == TEXT("1")) return true;
        if (!Value.Equals(TEXT("False"), ESearchCase::IgnoreCase) && Value != TEXT("0")) bReadFailed = true;
        return false;
    };
    // Validate the entire permutation before applying it. Swapping one row at a
    // time can silently steal a key if two saved entries claim the same input.
    TArray<FKey> Restored;
    for (int32 I = 0; I < Keys.Num(); ++I)
    {
        FString Value;
        FKey Binding = Keys[I];
        if (File.GetString(TEXT("Controls"), *DeckUI::Defaults()[I].Key.ToString(), Value))
            Binding = Value.Len() <= 32 ? FKey(FName(*Value)) : FKey();
        if (!DeckUI::Allowed(I, Binding) || Restored.Contains(Binding))
        {
            bReadFailed = true;
            break;
        }
        Restored.Add(Binding);
    }
    if (Restored.Num() == Keys.Num()) Keys = MoveTemp(Restored);
    for (int32 I = 0; I < 10; ++I)
        Slots[I] = Read(*FString::Printf(TEXT("Slot%d"),I), Slots[I], 0, ShortcutCount - 1);
    bVertical = Flag(TEXT("Vertical"));
    bCustom = Flag(TEXT("Custom"));
    const FFlightDeck Default;
    for (int32 I = 0; I < 10; ++I) bCustom |= Slots[I] != Default.Slots[I];
    for (int32 I = 0; I < InstrumentCount; ++I)
    {
        Offset[I].X = Read(*FString::Printf(TEXT("X%d"),I), 0, -1920, 1920);
        Offset[I].Y = Read(*FString::Printf(TEXT("Y%d"),I), 0, -1080, 1080);
        Hidden[I] = Flag(*FString::Printf(TEXT("Hide%d"),I));
    }
    FString Version;
    if (!File.GetString(TEXT("Cockpit"), TEXT("LayoutVersion"), Version) || Version == TEXT("1"))
        DeckUI::MigrateLayout(*this);
    else if (Version == LexToString(DeckUI::LayoutVersion))
        bCentreFPS = Flag(TEXT("CentreFPS"));
    else
    {
        bReadFailed = true;
        for (auto& P : Offset) P = FVector2D::ZeroVector;
    }
    if (Version == LexToString(DeckUI::LayoutVersion))
    {
        bSnap = !Flag(TEXT("FreeMove"));
        for (int32 I = 0; I < InstrumentCount; ++I)
        {
            Percent[I] = Read(*FString::Printf(TEXT("Zoom%d"),I),100,80,300);
            Ratio[I].X = Read(*FString::Printf(TEXT("Across%d"),I),-1,-1,1000);
            Ratio[I].Y = Read(*FString::Printf(TEXT("Down%d"),I),-1,-1,1000);
            Explicit[I] = Flag(*FString::Printf(TEXT("Override%d"),I));
        }
    }
    for (int32 I = 0; I < InstrumentCount; ++I)
        Explicit[I] |= Hidden[I] || !Offset[I].IsZero();
    Quality = Read(TEXT("Quality"), -1, -1, 3);
    const int32 Legacy = Read(TEXT("FrameLimit"), -1, -1, UE_ARRAY_COUNT(DeckUI::Limits) - 1);
    FrameLimit = Read(TEXT("FrameCap"), Legacy < 0 ? -1 : DeckUI::Limits[Legacy], -1, 1000);
    if (FrameLimit != -1 && !ValidCap(FrameLimit))
    {
        FrameLimit = -1;
        bReadFailed = true;
    }
    WindowType = Read(TEXT("WindowType"), -1, -1, 1);
    WindowPreset = Read(TEXT("WindowPreset"), -1, -1, WindowSizes - 1);
    VSyncChoice = Read(TEXT("VSync"), -1, -1, 1);
    RenderIndex = Read(TEXT("RenderIndex"), -1, -1, RenderScales - 1);
    ShadowLevel = Read(TEXT("Shadows"), -1, -1, 3);
    PostLevel = Read(TEXT("Post"), -1, -1, 3);
    FXLevel = Read(TEXT("Effects"), -1, -1, 3);
    HudIndex = Read(TEXT("HudIndex"), 2, 0, 4);
    ApplyVideo();
}

void FFlightDeck::Save()
{
    if (Path.IsEmpty()) return;
    FConfigFile File;
    for (int32 I = 0; I < Keys.Num(); ++I)
        File.SetString(TEXT("Controls"), *DeckUI::Defaults()[I].Key.ToString(), *Keys[I].ToString());
    for (int32 I = 0; I < 10; ++I)
        File.SetInt64(TEXT("Cockpit"), *FString::Printf(TEXT("Slot%d"),I), Slots[I]);
    File.SetBool(TEXT("Cockpit"), TEXT("Vertical"), bVertical);
    File.SetBool(TEXT("Cockpit"), TEXT("Custom"), bCustom);
    File.SetInt64(TEXT("Cockpit"), TEXT("LayoutVersion"), DeckUI::LayoutVersion);
    File.SetBool(TEXT("Cockpit"), TEXT("CentreFPS"), bCentreFPS);
    File.SetBool(TEXT("Cockpit"), TEXT("FreeMove"), !bSnap);
    for (int32 I = 0; I < InstrumentCount; ++I)
    {
        File.SetInt64(TEXT("Cockpit"), *FString::Printf(TEXT("X%d"),I), int32(Offset[I].X));
        File.SetInt64(TEXT("Cockpit"), *FString::Printf(TEXT("Y%d"),I), int32(Offset[I].Y));
        File.SetBool(TEXT("Cockpit"), *FString::Printf(TEXT("Hide%d"),I), Hidden[I]);
        File.SetBool(TEXT("Cockpit"), *FString::Printf(TEXT("Override%d"),I), Explicit[I]);
        File.SetInt64(TEXT("Cockpit"), *FString::Printf(TEXT("Zoom%d"),I), Percent[I]);
        File.SetInt64(TEXT("Cockpit"), *FString::Printf(TEXT("Across%d"),I), Ratio[I].X);
        File.SetInt64(TEXT("Cockpit"), *FString::Printf(TEXT("Down%d"),I), Ratio[I].Y);
    }
    File.SetInt64(TEXT("Cockpit"), TEXT("Quality"), Quality);
    File.SetInt64(TEXT("Cockpit"), TEXT("FrameCap"), FrameLimit);
    File.SetInt64(TEXT("Cockpit"), TEXT("WindowType"), WindowType);
    File.SetInt64(TEXT("Cockpit"), TEXT("WindowPreset"), WindowPreset);
    File.SetInt64(TEXT("Cockpit"), TEXT("VSync"), VSyncChoice);
    File.SetInt64(TEXT("Cockpit"), TEXT("RenderIndex"), RenderIndex);
    File.SetInt64(TEXT("Cockpit"), TEXT("Shadows"), ShadowLevel);
    File.SetInt64(TEXT("Cockpit"), TEXT("Post"), PostLevel);
    File.SetInt64(TEXT("Cockpit"), TEXT("Effects"), FXLevel);
    File.SetInt64(TEXT("Cockpit"), TEXT("HudIndex"), HudIndex);
    FString Contents;
    File.WriteToString(Contents);
    auto& Files = IFileManager::Get();
    const FString Folder = FPaths::GetPath(Path);
    const FString Pending = FPaths::CreateTempFilename(*Folder, TEXT("Cockpit"), TEXT(".tmp"));
    bSaveFailed = !Files.MakeDirectory(*Folder, true) ||
        !FFileHelper::SaveStringToFile(Contents, *Pending) ||
        !Files.Move(*Path, *Pending, true, false, false, true);
    if (bSaveFailed) Files.Delete(*Pending, false, false, true);
    else bReadFailed = false;
}

FVector2D FFlightDeck::Position(EInstrument Id, FVector2D Anchor, FVector2D Size, double W, double H) const
{
    if (Id == Performance && bCentreFPS) Anchor.X = .5 * (W - Size.X);
    using DorbitFlight::Instruments::position;
    return {position(Anchor.X, Offset[Id].X, Ratio[Id].X, Size.X, W),
            position(Anchor.Y, Offset[Id].Y, Ratio[Id].Y, Size.Y, H)};
}

namespace DeckUI
{
FVector2D LayoutOrigin(double W, double H) { return {(W-1776.)*.5,(H-958.)*.5}; }
FBox2D LayoutRow(FVector2D Origin, int32 I)
{
    const FVector2D P = Origin + FVector2D(36,168+69*I);
    return {P,P+FVector2D(392,63)};
}
double PreviewScale(double W, double H) { return FMath::Min(1280./W,720./H); }
FVector2D PreviewOrigin(double W, double H)
{
    return LayoutOrigin(W,H)+FVector2D(1100,526)-FVector2D(W,H)*(.5*PreviewScale(W,H));
}
FVector2D Extent(D::EInstrument Id, bool bVertical)
{
    const FVector2D Sizes[] = {{454,288},{368,137},{352,256},bVertical ? FVector2D(80,1000) : FVector2D(860,94),
        {108,28},{1040,68},{32,32},{500,120},{520,370}};
    static_assert(UE_ARRAY_COUNT(Sizes) == D::InstrumentCount);
    return Sizes[Id];
}
}

float FFlightDeck::BarFactor() const
{
    // Keep room for ten slots and the opposite-edge picker at 16:9.
    return FMath::Min(bVertical ? 1.f : 1.26f,DefaultBarFactor()*Percent[Bar]*.01f);
}

float FFlightDeck::Factor(EInstrument Id) const
{
    if (Id == Bar) return BarFactor()/HudFactor();
    const auto Size = DeckUI::Extent(Id,bVertical);
    return float(DorbitFlight::Instruments::scale(Percent[Id],Size.X,Size.Y,1920./HudFactor(),1080./HudFactor()));
}

bool FFlightDeck::ShouldShow(EInstrument Id, int32 Story, bool bLocked) const
{
    if (Hidden[Id]) return false;
    if (Explicit[Id]) return true;
    if (Id == Target) return bLocked || Story >= DorbitFlight::Campaign::index("first_contact");
    if (Id == Radar || Id == Tips || Id == Destination)
        return Story >= DorbitFlight::Campaign::index("survey_run");
    return true;
}

void FFlightDeck::Toggle(EInstrument Id)
{
    Hidden[Id] = ShouldShow(Id,Introduction);
    Explicit[Id] = true;
}

FBox2D FFlightDeck::LayoutBounds(EInstrument Id, double W, double H) const
{
    const float Multiple = Factor(Id);
    const double Unit = HudFactor()*Multiple;
    const bool bVerticalBar = bVertical && !Hidden[Bar];
    const double Inset = bVerticalBar ? 92. : 0.;
    const FFlightLayout Hud{float(W/HudFactor()), float(H/HudFactor()), float(54+Inset), HudFactor() > 1.f};
    const bool bCompact = Id == Tips && Hud.CompactHints(bVerticalBar);
    const auto Size = bCompact ? Hud.HintSize() : DeckUI::Extent(Id,bVertical);
    W /= Unit;
    H /= Unit;
    const FFlightLayout Layout{float(W), float(H), Hud.Left, Hud.Enlarged};
    const FVector2D Anchors[] = {{32+Inset,H-304},{W-414,Layout.TargetBase()-125},{W-382,34},
        bVertical ? FVector2D(12,(H-Size.Y)*.5) : FVector2D((W-Size.X)*.5,H-188),
        {W-162,Hud.Enlarged ? 8. : H-54},bCompact ? Hud.HintOrigin(Multiple) : FVector2D(W*.5-520+Inset,H-82),
        {W*.5-16,H*.5-16},{W*.5-250,96},{34+Inset,26}};
    static_assert(UE_ARRAY_COUNT(Anchors) == InstrumentCount);
    const auto Corner = Id == Reticle ? Anchors[Id] : Position(Id,Anchors[Id],Size,W,H);
    return {Corner*Unit,(Corner+Size)*Unit};
}

void FFlightDeck::MovePanel(EInstrument Id, FVector2D Corner, double W, double H)
{
    if (Id == Reticle) return;
    const double Unit = HudFactor()*Factor(Id);
    const auto Size = LayoutBounds(Id,W,H).GetSize()/Unit;
    using DorbitFlight::Instruments::fraction;
    Ratio[Id] = FIntPoint(fraction(Corner.X/Unit,Size.X,W/Unit,bSnap,Unit),
        fraction(Corner.Y/Unit,Size.Y,H/Unit,bSnap,Unit));
    Offset[Id] = FVector2D::ZeroVector;
    Explicit[Id] = true;
}

void FFlightDeck::Resize(EInstrument Id, int32 Value)
{
    const int32 Limit = Id == Bar ? (bVertical ? 100 : 126) : 300;
    Percent[Id] = FMath::Clamp(Value,80,Limit);
    Explicit[Id] = true;
}

bool FFlightDeck::LayoutPointer(FVector2D Mouse, double W, double H, bool bPressed, bool bDown, bool bReleased)
{
    const auto Origin = DeckUI::LayoutOrigin(W,H);
    const double Unit = DeckUI::PreviewScale(W,H);
    const auto At = (Mouse-DeckUI::PreviewOrigin(W,H))/Unit;
    if (bPressed)
    {
        Nudges = FVector2D::ZeroVector;
        for (int32 I = 0; I <= InstrumentCount; ++I)
        {
            const auto Cell = DeckUI::LayoutRow(Origin,I);
            if (!Cell.IsInside(Mouse)) continue;
            if (I == InstrumentCount) bSnap = !bSnap;
            else
            {
                Row = I;
                if (Mouse.X > Cell.Max.X-112.) Toggle(EInstrument(I));
            }
            return true;
        }
        // The selected item is painted last and has first refusal on a drag.
        for (int32 I = InstrumentCount; I >= 0; --I)
        {
            const auto Id = EInstrument(I == InstrumentCount ? Row : I);
            const auto Area = LayoutBounds(Id,W,H);
            const bool bCorner = FMath::Abs(Area.Max.X-At.X)*Unit < 13. && FMath::Abs(Area.Max.Y-At.Y)*Unit < 13.;
            if (!bCorner && !Area.IsInside(At)) continue;
            Row = Id;
            Drag.Item = Id;
            Drag.Start = At;
            Drag.Corner = Area.Min;
            Drag.Extent = Area.GetSize();
            Drag.bResize = bCorner;
            Drag.InitialPercent = Percent[Id];
            return true;
        }
        return true;
    }
    if (Drag.Item == INDEX_NONE) return false;
    const auto Id = EInstrument(Drag.Item);
    const auto Delta = At-Drag.Start;
    if (Delta.SizeSquared() > 4.) Drag.bMoving = true;
    if (Drag.bMoving)
    {
        if (Drag.bResize)
        {
            const double Change = FVector2D::DotProduct(Delta,Drag.Extent) / Drag.Extent.SizeSquared();
            Resize(Id,FMath::RoundToInt(Drag.InitialPercent*(1.+Change)));
            MovePanel(Id,Drag.Corner,W,H);
        }
        else MovePanel(Id,Drag.Corner+Delta,W,H);
    }
    if (bReleased || !bDown) Drag = {};
    return true;
}

FFlightDeck::FSlots FFlightDeck::VisibleSlots(const DorbitFlight::EncounterView& View, uint32 Pulse,
    uint32 Kite, bool bCampaign) const
{
    // Match the introductory bar. Editing, moving or rotating it exposes the full loadout.
    const bool bIntro = bCampaign && !bOpen && !bPicker && !bCustom && !bVertical && !Explicit[Bar] && Offset[Bar].IsZero() &&
        View.campaign.state.step < DorbitFlight::Campaign::index("dead_air");
    FSlots Shown;
    for (int32 I = 0; I < 10; ++I)
    {
        const int32 A = Slots[I];
        if (!A && !bOpen && !bPicker) continue;
        if (bIntro)
        {
            if (A >= Pulse1 && A <= Pulse4 && uint32(A - Pulse1) != Pulse &&
                !(A == Pulse1 ? View.rounds > 0 : View.pulse[A - Pulse2] > 0)) continue;
            if (A >= Kite1 && A <= Kite4 && uint32(A - Kite1) != Kite && !View.rockets[A - Kite1]) continue;
            if ((A == RookS || A == RookH || A == Launcher || A == Unload) && !View.capacity) continue;
        }
        Shown.Add(I);
    }
    return Shown;
}

FBox2D FFlightDeck::BarBounds(double W, double H, int32 Count) const
{
    const double Span = Count * (bOpen ? DeckUI::Pitch : DeckUI::FlightPitch(bVertical));
    const FVector2D Size = bVertical ? FVector2D(bOpen ? DeckUI::Tile : DeckUI::FlightWidth, Span) :
        FVector2D(Span, bOpen ? DeckUI::Tile : DeckUI::FlightHeight);
    const FVector2D Anchor = bVertical ? FVector2D(bOpen ? 32. : 12., (H - Span) * .5) :
        FVector2D((W - Span) * .5, H - (bOpen ? 224. : 188.));
    auto Corner = Position(Bar, Anchor, Size, W, H);
    if (bOpen)
    {
        // A custom HUD position can run behind the editor. Keep the preview
        // on the nearer edge without changing the saved in-flight position.
        const auto Panel = DeckUI::Panel(W, H, bVertical).ExpandBy(DeckUI::PreviewGap);
        const FBox2D Preview(Corner, Corner + Size);
        if (Panel.Intersect(Preview))
        {
            if (bVertical) Corner.X = Preview.GetCenter().X < Panel.GetCenter().X ? Panel.Min.X - Size.X : Panel.Max.X;
            else Corner.Y = Preview.GetCenter().Y < Panel.GetCenter().Y ? Panel.Min.Y - Size.Y : Panel.Max.Y;
        }
    }
    return {Corner, Corner + Size};
}

int32 FFlightDeck::HitSlot(const FSlots& Shown, FVector2D Mouse, double W, double H) const
{
    const int32 Tile = DeckUI::TileAt(BarBounds(W, H, Shown.Num()), Mouse, bVertical, bOpen);
    return Shown.IsValidIndex(Tile) ? Shown[Tile] : INDEX_NONE;
}

FFlightDeck::EShortcut FFlightDeck::NoAmmo(int32 Item)
{
    Alert = Item >= Pulse1 && Item <= Kite4 ?
        FString::Printf(TEXT("No %s ammunition"), DeckUI::Names[Item]) : FString(TEXT("No launcher fitted"));
    AlertUntil = FPlatformTime::Seconds() + 3.;
    return Empty;
}

FFlightDeck::EShortcut FFlightDeck::Shortcut(int32 Index, const FSlots& Shown)
{
    if (!Shown.Contains(Index) && Slots[Index] != Empty) return NoAmmo(Slots[Index]);
    return EShortcut(Slots[Index]);
}

bool FFlightDeck::BarHit(const FSlots& Shown, FVector2D Mouse, double W, double H) const
{
    return bPicker || HitSlot(Shown, Mouse, W, H) != INDEX_NONE ||
        DeckUI::Plus(BarBounds(W, H, Shown.Num()), bVertical, W).IsInside(Mouse);
}

FFlightDeck::EShortcut FFlightDeck::Choose(int32 Item)
{
    const int32 Slot = Assign;
    ClosePicker();
    if (Slot == INDEX_NONE) return EShortcut(Item);
    Slots[Slot] = Item;
    bCustom = true;
    Save();
    return Empty;
}

FFlightDeck::EShortcut FFlightDeck::Pressed(APlayerController& PC, const FSlots& Shown,
    bool bShowBar, bool& bClicked)
{
    bClicked = false;
    if (bShowBar && !Hidden[Bar] && PC.WasInputKeyJustPressed(EKeys::LeftMouseButton))
    {
        FVector2D Mouse;
        int32 W, H;
        PC.GetViewportSize(W,H);
        const double Scale = FMath::Min(W / 1920., H / 1080.) * BarFactor();
        if (Scale > 0 && PC.GetMousePosition(Mouse.X, Mouse.Y))
        {
            Mouse /= Scale;
            const auto BarBox = BarBounds(W / Scale, H / Scale, Shown.Num());
            const int32 I = HitSlot(Shown, Mouse, W / Scale, H / Scale);
            if (bPicker)
            {
                bClicked = true;
                if (I != INDEX_NONE)
                {
                    Assign = Assign == I ? INDEX_NONE : I;
                    return Empty;
                }
                const auto Popup = DeckUI::Popup(BarBox, bVertical, W / Scale, H / Scale);
                for (int32 A = 0; A < ShortcutCount; ++A)
                    if (DeckUI::LiveTile(Popup, A).IsInside(Mouse)) return Choose(A);
                ClosePicker();
                return Empty;
            }
            if (DeckUI::Plus(BarBox, bVertical, W / Scale).IsInside(Mouse))
            {
                bClicked = bPicker = true;
                Assign = INDEX_NONE;
                return Empty;
            }
            if (I != INDEX_NONE)
            {
                bClicked = true;
                return EShortcut(Slots[I]);
            }
        }
    }
    for (int32 I = 0; I < 10; ++I)
        if (PC.WasInputKeyJustPressed(SlotKey(I))) return Shortcut(I, Shown);
    return Empty;
}

void FFlightDeck::ResetPage()
{
    Drag = {};
    const FFlightDeck Defaults;
    if (Page == Bindings) Keys = Defaults.Keys;
    if (Page == Shortcuts)
    {
        for (int32 I = 0; I < 10; ++I) Slots[I] = Defaults.Slots[I];
        bVertical = bCustom = false;
    }
    if (Page == Instruments)
    {
        bCentreFPS = false;
        bSnap = true;
        Nudges = FVector2D::ZeroVector;
        for (int32 I = 0; I < InstrumentCount; ++I)
        {
            Offset[I] = FVector2D::ZeroVector;
            Hidden[I] = Explicit[I] = false;
            Ratio[I] = FIntPoint(-1,-1);
            Percent[I] = 100;
        }
    }
    if (Page == Video)
    {
        // A System sentinel would retain the last values Unreal saved on exit.
        Quality = ShadowLevel = PostLevel = FXLevel = 2;
        FrameLimit = VSyncChoice = 0;
        RenderIndex = RenderScales - 1;
        HudIndex = 2;
    }
}

bool FFlightDeck::Pointer(FVector2D Mouse, double W, double H, bool bPressed, bool bDown, bool bReleased)
{
    if (!bOpen || bListening) return false;
    const FVector2D Origin = Page == Instruments ? DeckUI::LayoutOrigin(W,H) : DeckUI::Panel(W, H, bVertical).Min;
    if (bPressed)
    {
        Drag = {};
        for (int32 I = 0; I < Pages; ++I)
        {
            if (!DeckUI::Tab(Origin, I).IsInside(Mouse)) continue;
            Page = I;
            Row = 0;
            Note.Empty();
            return true;
        }
    }
    if (Page == Instruments) return LayoutPointer(Mouse,W,H,bPressed,bDown,bReleased);
    if (Page != Shortcuts) return false;
    const int32 Slot = DeckUI::TileAt(BarBounds(W, H, UE_ARRAY_COUNT(Slots)), Mouse, bVertical, true);
    if (bPressed)
    {
        if (DeckUI::Rotate(Origin).IsInside(Mouse))
        {
            bVertical = !bVertical;
            bCustom = true;
            Row = 10;
            return true;
        }
        if (Slot != INDEX_NONE)
        {
            Row = Slot;
            Drag = {Slots[Slot], Slot, Mouse};
        }
        else
        {
            for (int32 A = 0; A < ShortcutCount; ++A)
                if (DeckUI::Picker(Origin, A).IsInside(Mouse)) Drag = {A, INDEX_NONE, Mouse};
        }
    }
    if (Drag.Item == INDEX_NONE) return false;
    Drag.bMoving |= (Mouse - Drag.Start).SizeSquared() >= 36.;
    if (bReleased)
    {
        // Only a release inside a real tile commits a drop. Reordering swaps
        // action IDs, leaving the keys and the player's HUD placement alone.
        if (Slot != INDEX_NONE && Slot != Drag.Slot)
        {
            if (Drag.Slot == INDEX_NONE) Slots[Slot] = Drag.Item;
            else Swap(Slots[Slot], Slots[Drag.Slot]);
            Row = Slot;
            bCustom = true;
        }
        else if (!Drag.bMoving && Drag.Slot == INDEX_NONE && Row < 10 &&
            DeckUI::Picker(Origin, Drag.Item).IsInside(Mouse))
        {
            Slots[Row] = Drag.Item;
            bCustom = true;
        }
    }
    if (!bDown || bReleased) Drag = {};
    return true;
}

bool FFlightDeck::Poll(APlayerController& PC, const FFlightGamepad& Pad, float Seconds)
{
    using G = DorbitFlight::Gamepad;
    const auto Tap = [&](FKey K){ return PC.WasInputKeyJustPressed(K) || (bOpen && Pad.Navigate(K)); };
    if (bReleasing)
    {
        bReleasing = Pad.AnyHeld() || PC.IsInputKeyDown(EKeys::Escape) || PC.IsInputKeyDown(EKeys::F5) ||
            PC.IsInputKeyDown(EKeys::LeftMouseButton);
        for (const FKey& K : Keys) bReleasing |= PC.IsInputKeyDown(K);
        return true;
    }
    if (!bOpen)
    {
        if (!Tap(EKeys::F5)) return false;
        bTypingCap = false;
        bOpen = true;
        Drag = {};
        Note.Empty();
        return true;
    }
    if (EditLimit(PC, Pad)) return true;
    if (bListening)
    {
        if (Tap(EKeys::Escape) || Pad.Pressed) { bListening = false; Note.Empty(); return true; }
        TArray<FKey> All;
        EKeys::GetAllKeys(All);
        for (const auto& K : All)
        {
            if (!Tap(K) || K == EKeys::AnyKey || K.IsAxis1D() || K.IsAxis2D() || K.IsAxis3D()) continue;
            if (Bind(Row, K))
            {
                bListening = false;
                Note.Empty();
            }
            else Note = TEXT("Reserved key. Choose another or press Esc.");
            break;
        }
        return true;
    }
    if (Tap(EKeys::Escape) || Tap(EKeys::F5))
    {
        Drag = {};
        bOpen = false;
        bReleasing = true;
        Save();
        ApplyVideo();
        return true;
    }
    if (Tap(EKeys::Tab) || Pad.Tap(G::LB) || Pad.Tap(G::RB) || Pad.Tap(G::LT) || Pad.Tap(G::RT))
    {
        Drag = {};
        Page = (Page + Pages + (Pad.Tap(G::LB) || Pad.Tap(G::LT) ? -1 : 1)) % Pages;
        Row = 0;
        Note.Empty();
        return true;
    }
    if (Tap(EKeys::Home) || (Pad.Tap(G::Y) && Page != Bindings)) { ResetPage(); return true; }
    const FKey Button = EKeys::LeftMouseButton;
    if (Tap(Button) || Drag.Item != INDEX_NONE)
    {
        int32 W, H;
        PC.GetViewportSize(W, H);
        const double Scale = FMath::Min(W / 1920., H / 1080.);
        FVector2D Mouse;
        if (Scale <= 0. || !PC.GetMousePosition(Mouse.X, Mouse.Y)) Drag = {};
        else if (Pointer(Mouse / Scale, W / Scale, H / Scale, Tap(Button), PC.IsInputKeyDown(Button),
            PC.WasInputKeyJustReleased(Button))) return true;
    }
    if (Page == Instruments)
    {
        const bool bShift = PC.IsInputKeyDown(EKeys::LeftShift) || PC.IsInputKeyDown(EKeys::RightShift);
        const int32 DX = int32(PC.WasInputKeyJustPressed(EKeys::Right)) - int32(PC.WasInputKeyJustPressed(EKeys::Left));
        const int32 DY = int32(PC.WasInputKeyJustPressed(EKeys::Down)) - int32(PC.WasInputKeyJustPressed(EKeys::Up));
        const int32 Select = (bShift ? 0 : DY) + int32(Pad.Tap(G::Down)) - int32(Pad.Tap(G::Up));
        if (Select) Nudges = FVector2D::ZeroVector;
        Row = (Row + InstrumentCount + Select) % InstrumentCount;
        const auto Id = EInstrument(Row);
        if (Tap(EKeys::SpaceBar) || Pad.Tap(G::X)) bSnap = !bSnap;
        if (PC.WasInputKeyJustPressed(EKeys::Enter) || Pad.Tap(G::A)) Toggle(Id);
        const int32 ResizeBy = (bShift ? 0 : DX) + int32(Pad.Tap(G::Right)) - int32(Pad.Tap(G::Left)) - Pad.ScrollY;
        if (ResizeBy) Resize(Id,Percent[Id]+ResizeBy*10);
        if (bShift) Nudges += FVector2D(DX,DY)*16.;
        if (Pad.bActive) Nudges += FVector2D(Pad.Move.X,-Pad.Move.Y)*(480.*FMath::Min(Seconds,.1f));
        const double Step = bSnap ? 16. : 3.;
        const FVector2D Delta(FMath::TruncToDouble(Nudges.X/Step)*Step,FMath::TruncToDouble(Nudges.Y/Step)*Step);
        if (!Delta.IsZero())
        {
            Nudges -= Delta;
            int32 Width, Height;
            PC.GetViewportSize(Width,Height);
            const double Unit = FMath::Min(Width/1920.,Height/1080.);
            if (Unit > 0.) MovePanel(Id,LayoutBounds(Id,Width/Unit,Height/Unit).Min + Delta,Width/Unit,Height/Unit);
        }
        return true;
    }
    const int32 Count = DeckUI::Count(Page);
    const int32 X = int32(Tap(EKeys::Right)) - int32(Tap(EKeys::Left));
    const int32 Y = int32(Tap(EKeys::Down)) - int32(Tap(EKeys::Up));
    const bool bEnter = Tap(EKeys::Enter);
    Row = (Row + Count + Y) % Count;
    if (Page == Bindings && bEnter && !Pad.bActive) bListening = true;
    if (Page == Shortcuts)
    {
        if (Pad.Tap(G::X) && Row < 10) { Slots[Row] = 0; bCustom = true; return true; }
        if (X || bEnter || Tap(EKeys::Delete)) bCustom = true;
        if (Row == 10)
        {
            if (X || bEnter) bVertical = !bVertical;
        }
        else if (Tap(EKeys::Delete)) Slots[Row] = 0;
        else Slots[Row] = (Slots[Row] + ShortcutCount + X + int32(bEnter)) % ShortcutCount;
    }
    if (Page == Video && (X || bEnter)) AdjustVideo(bEnter ? 1 : X, bEnter);
    return true;
}

void AFlightHUD::DrawDeck(const AFlightPilot& Pilot, float Scale)
{
    using D = FFlightDeck;
    const auto& Deck = Pilot.Deck;
    const float W = Canvas->SizeX / Scale, H = Canvas->SizeY / Scale;
    const FLinearColor Ink(.003f,.012f,.026f,.95f), Edge(.045f,.17f,.22f,.95f), Blue(.21f,.87f,.98f);
    const FLinearColor White(.89f,.96f,1.f), Faint(.52f,.68f,.78f), Amber(1.f,.56f,.16f);
    const auto Box = [&](float X,float Y,float Width,float Height,FLinearColor Color)
    {
        DrawRect(Color,X*Scale,Y*Scale,Width*Scale,Height*Scale);
    };
    const auto Label = [&](const FString& Text, float X, float Y, FLinearColor Color, float Align = 0.f, float Size = 1.f)
    {
        float Width, Height;
        Canvas->TextSize(KeyFont,Text,Width,Height);
        FCanvasTextItem Item(FVector2D((X-Align*Size*Width)*Scale,(Y-.5f*Size*Height)*Scale),
            FText::FromString(Text), KeyFont, Color);
        Item.Scale = FVector2D(Scale*Size);
        Canvas->DrawItem(Item);
    };
    if (Deck.bOpen && Deck.Page == D::Instruments)
    {
        const auto Corner = DeckUI::LayoutOrigin(W,H);
        const auto Stage = DeckUI::PreviewOrigin(W,H);
        const double Unit = DeckUI::PreviewScale(W,H);
        Box(Corner.X,Corner.Y,1776,958,Ink);
        Box(Corner.X,Corner.Y,1776,3,Blue);
        Label(TEXT("COCKPIT"),Corner.X+36,Corner.Y+46,White,0,1.7f);
        Label(Pilot.Menu.Pad.bActive ? TEXT("B    Save and close") : TEXT("F5   Save and close"),
            Corner.X+1740,Corner.Y+46,Faint,1);
        for (int32 I = 0; I < D::Pages; ++I)
        {
            const auto Tab = DeckUI::Tab(Corner,I);
            Box(Tab.Min.X,Tab.Min.Y,Tab.GetSize().X,Tab.GetSize().Y,I==Deck.Page ? Edge : Ink);
            Label(DeckUI::Titles[I],Tab.GetCenter().X,Tab.GetCenter().Y,I==Deck.Page ? Blue : Faint,.5f);
        }
        Label(Pilot.Menu.Pad.bActive ? TEXT("D-pad    Select       LS    Move       RS    Size       A    Visibility       X    Snap       Y    Reset") :
            TEXT("Drag to move    /    Drag a corner to resize    /    Click visibility to show a panel early"),
            Corner.X+1740,Corner.Y+109,Blue,1);
        Box(Stage.X,Stage.Y,W*Unit,H*Unit,FLinearColor(.008f,.026f,.042f));
        for (int32 I = 0; I < D::InstrumentCount; ++I)
        {
            const auto Id = D::EInstrument(I);
            const auto Cell = DeckUI::LayoutRow(Corner,I);
            const auto Color = I==Deck.Row ? Blue : Faint;
            const bool bOn = Deck.ShouldShow(Id,Deck.Introduction);
            Box(Cell.Min.X,Cell.Min.Y,392,63,I==Deck.Row ? Edge : Ink);
            Label(DeckUI::Instruments[I],Cell.Min.X+14,Cell.Min.Y+20,Color);
            const float Ratio = Id == D::Bar ? Deck.BarFactor()/Deck.DefaultBarFactor() : Deck.Factor(Id);
            Label(FString::Printf(TEXT("%.0f%%   /   %s"),Ratio*100,Id==D::Reticle ? TEXT("Centred") :
                Deck.Explicit[I] ? TEXT("Custom") : TEXT("Default")),Cell.Min.X+14,Cell.Min.Y+44,Faint,0,.9f);
            Box(Cell.Max.X-112,Cell.Min.Y+8,104,47,bOn ? Edge : Ink);
            Label(bOn ? TEXT("On") : Deck.Hidden[I] ? TEXT("Off") : TEXT("Later"),Cell.Max.X-60,Cell.Min.Y+32,bOn ? Blue : Amber,.5f);
        }
        const auto Snap = DeckUI::LayoutRow(Corner,D::InstrumentCount);
        Box(Snap.Min.X,Snap.Min.Y,392,63,Edge);
        Label(Deck.bSnap ? TEXT("Snap to grid    /    On") : TEXT("Snap to grid    /    Off"),Snap.Min.X+14,Snap.Min.Y+32,White);
        for (int32 I = 0; I <= D::InstrumentCount; ++I)
        {
            if (I == Deck.Row) continue;
            const auto Id = D::EInstrument(I == D::InstrumentCount ? Deck.Row : I);
            const auto Area = Deck.LayoutBounds(Id,W,H);
            const auto P = Stage+Area.Min*Unit;
            const auto Size = Area.GetSize()*Unit;
            const auto Color = Id == Deck.Row ? Amber : Deck.ShouldShow(Id,Deck.Introduction) ? Blue : Faint;
            Box(P.X,P.Y,Size.X,Size.Y,Color.CopyWithNewOpacity(Id == Deck.Row ? .24f : .10f));
            Box(P.X,P.Y,Size.X,2,Color);
            Box(P.X,P.Y,2,Size.Y,Color);
            Box(P.X+Size.X-2,P.Y,2,Size.Y,Color);
            Box(P.X,P.Y+Size.Y-2,Size.X,2,Color);
            if (Size.X > 120.) Label(DeckUI::Instruments[Id],P.X+Size.X*.5,P.Y+Size.Y*.5,White,.5f,.9f);
            if (Id == Deck.Row) Box(P.X+Size.X-9,P.Y+Size.Y-9,14,14,Amber);
        }
        Label(Pilot.Menu.Pad.bActive ? TEXT("LB / RB    Page      /      Reticle stays on the nose") :
            TEXT("Tab   Page        Up / Down   Select        Shift + arrows   Move        Left / Right   Size        Enter   Visibility        Space   Snap        Home   Reset"),
            Corner.X+36,Corner.Y+921,Faint);
        return;
    }
    if (Deck.Hidden[D::Bar] && !Deck.bOpen) return;
    const auto Shown = Pilot.FlightSlots();
    const auto Origin = Deck.BarBounds(W, H, Shown.Num()).Min;
    const auto& Fight = Pilot.Combat.View;
    const auto Amount = [](uint32 Count)
    {
        if (Count >= 1000000) return FString::Printf(TEXT("%.1fM"), Count / 1000000.);
        return FText::AsNumber(Count).ToString();
    };
    const auto* PC = GetOwningPlayerController();
    FVector2D Mouse(-1., -1.);
    if (!Pilot.Menu.Pad.bActive && PC && PC->GetMousePosition(Mouse.X, Mouse.Y)) Mouse /= Scale;
    else Mouse = FVector2D(-1., -1.);
    const int32 Hover = Deck.HitSlot(Shown, Mouse, W, H);
    const auto SlotLabel = [&](int32 I) { return Pilot.Menu.Pad.bActive ?
        Pilot.Menu.Pad.Label(DorbitFlight::Gamepad::Slot1 + I) : DeckUI::ShortKey(Deck.SlotKey(I)); };
    // The flight bar, picker and drag preview use the same live inventory.
    const auto DrawTile = [&](int32 I, int32 A, float X, float Y, bool bFocus)
    {
        const bool bPulse = A >= D::Pulse1 && A <= D::Pulse4;
        const bool bKite = A >= D::Kite1 && A <= D::Kite4;
        const bool bRook = A == D::RookS || A == D::RookH;
        bool bActive = (bPulse && int32(Pilot.Pulse) == A - D::Pulse1) ||
            (bKite && int32(Pilot.Kite) == A - D::Kite1) ||
            (A == D::RookS && Pilot.Rook == 4) || (A == D::RookH && Pilot.Rook == 5);
        FString Detail;
        bool bLow = false;
        if (bPulse)
        {
            const uint32 Rounds = A == D::Pulse1 ? uint32(Fight.rounds) : Fight.pulse[A - D::Pulse2];
            Detail = Amount(Rounds);
            bLow = Rounds < uint32(FMath::Max(1, Fight.lasers));
        }
        else if (bKite || bRook)
        {
            const uint32 Type = bKite ? A - D::Kite1 : 4 + A - D::RookS;
            const uint32 Held = Fight.rockets[Type];
            const uint32 Free = Held - (Type == Fight.launcherType ? FMath::Min(Fight.loaded, Held) : 0u);
            Detail = Amount(Free);
            bLow = !Free;
        }
        else if (A == D::Single)
        {
            bLow = !Fight.rockets[Pilot.Kite];
            Detail = Fight.singleCooldown ? FString::Printf(TEXT("%.1f s"), Fight.singleCooldown / 60.) :
                FString(bLow ? TEXT("Empty") : TEXT("Ready"));
        }
        else if (A == D::Launcher || A == D::Unload)
        {
            bLow = !Fight.capacity;
            if (bLow) Detail = TEXT("No rack");
            else if (Fight.launcherCooldown) Detail = FString::Printf(TEXT("%.1f s"), Fight.launcherCooldown / 60.);
            else if (Fight.loading) Detail = TEXT("Loading");
            else Detail = FString::Printf(TEXT("%u / %u"), Fight.loaded, Fight.capacity);
        }
        else if (A == D::Repair) Detail = Fight.repairing ? TEXT("Active") : TEXT("Repair");
        else if (A == D::Quartermaster || A == D::Regulator)
        {
            const auto& Fit = Fight.utilities.hulls[Fight.yard.active];
            const DorbitFlight::ServiceControls::Automation Switch(Fit,A == D::Quartermaster,Pilot.Action);
            bActive = Switch.enabled;
            bLow = !Switch.order;
            Detail = Switch.pending ? TEXT("Pending") : bLow ? TEXT("Not fitted") : bActive ? TEXT("On") : TEXT("Off");
        }
        else if (A == D::Watchdog)
        {
            bLow = !Fight.kit.controller;
            Detail = bLow ? TEXT("No kit") : Fight.kit.enabled ? TEXT("On") : TEXT("Off");
        }
        if (I == INDEX_NONE)
        {
            const FLinearColor Surface(.012f, .046f, .072f, .99f);
            Box(X,Y,146,DeckUI::Tile,bFocus ? Edge : Surface);
            Box(X,Y,146,3,bFocus ? Amber : bActive ? Blue : Edge);
            Label(A == D::Empty ? TEXT("Clear slot") : DeckUI::Names[A], X+73, Y+24, bFocus ? Amber : White, .5f, .8f);
            if (A == D::Empty) Detail = TEXT("Remove action");
            Label(Detail, X+73, Y+47, bLow ? Amber : bActive ? Blue : Faint, .5f,.9f);
            return;
        }
        if (!Deck.bOpen)
        {
            const FLinearColor Highlight(1.f,.31f,.012f);
            const auto Border = bFocus ? Blue : bActive ? Highlight : FLinearColor(.13f,.19f,.24f);
            const auto Fill = bActive ? FLinearColor(.069f,.022f,.002f,.87f) : FLinearColor(.001f,.004f,.009f,.84f);
            constexpr float Width = DeckUI::FlightWidth, Height = DeckUI::FlightHeight;
            const auto Line = [&](float X1, float Y1, float X2, float Y2, FLinearColor Tint, float Weight)
            {
                DrawLine((X+X1)*Scale, (Y+Y1)*Scale, (X+X2)*Scale, (Y+Y2)*Scale, Tint, FMath::Max(1.f,Weight*Scale));
            };
            const float Weight = bFocus || bActive ? 2.5f : 1.f;
            Box(X,Y+9,Width,Height-18,Fill);
            Box(X+9,Y,Width-9,9,Fill);
            Box(X,Y+Height-9,Width-9,9,Fill);
            Line(0,9,9,0,Border,Weight);
            Line(9,0,Width,0,Border,Weight);
            Line(Width,0,Width,Height-9,Border,Weight);
            Line(Width,Height-9,Width-9,Height,Border,Weight);
            Line(Width-9,Height,0,Height,Border,Weight);
            Line(0,Height,0,9,Border,Weight);
            const FString Title = SlotLabel(I) + TEXT("  ") +
                (A == D::Single ? TEXT("Rocket") : DeckUI::Names[A]);
            float Run, FontHeight;
            Canvas->TextSize(KeyFont,Title,Run,FontHeight);
            Label(Title,X+40,Y+13,White,.5f,FMath::Min(.88f,72.f/Run));
            const auto Tint = bLow ? FLinearColor(.53f,.55f,.57f,.44f) : White;
            if (A == D::Single || bPulse || bKite || bRook)
            {
                const int32 Index = (A == D::Single ? D::Kite1 + int32(Pilot.Kite) : A) - D::Pulse1;
                if (auto* Icon = AmmoIcons[Index].Get())
                    DrawTexture(Icon, (X+15)*Scale, (Y+22)*Scale, 50*Scale, 50*Scale, 0,0,1,1,Tint);
            }
            else if (A == D::Quartermaster || A == D::Regulator)
            {
                const float Slider = bActive ? 52.f : 28.f;
                Line(26,47,54,47,Tint,3);
                Line(Slider,36,Slider,58,bActive ? Highlight : Tint,8);
            }
            else if (A == D::Repair || A == D::Watchdog)
            {
                Line(40,32,40,62,Tint,7);
                Line(25,47,55,47,Tint,7);
            }
            else if (A == D::Empty) Label(TEXT("+"), X + 40, Y + 47, Faint, .5f, 1.4f);
            else
            {
                Line(20,49,20,63,Tint,2);
                Line(20,63,60,63,Tint,2);
                Line(60,63,60,49,Tint,2);
                for (int32 J = A == D::Launcher ? -1 : 0; J <= (A == D::Launcher ? 1 : 0); ++J)
                {
                    const float Shaft = 40 + J * 12;
                    Line(Shaft,30,Shaft,54,Tint,2);
                    Line(Shaft,30,Shaft-5,38,Tint,2);
                    Line(Shaft,30,Shaft+5,38,Tint,2);
                }
            }
            Label(Detail,X+40,Y+82,bLow ? FLinearColor(.87f,.39f,.35f) : White,.5f,.88f);
            return;
        }
        Box(X,Y,DeckUI::Tile,DeckUI::Tile,bFocus || bActive ? Edge : Ink);
        Box(X,Y,DeckUI::Tile,3,bFocus ? Amber : bActive ? Blue : Edge);
        Label(SlotLabel(I), X+34, Y+14, bFocus ? Amber : Blue, .5f, .8f);
        static constexpr const TCHAR* Short[] = {TEXT("-"),TEXT("Pulse I"),TEXT("Pulse II"),TEXT("Pulse III"),TEXT("Pulse IV"),
            TEXT("Kite I"),TEXT("Kite II"),TEXT("Kite III"),TEXT("Kite IV"),TEXT("Rook S"),TEXT("Rook H"),
            TEXT("Fire"),TEXT("Rack"),TEXT("Unload"),TEXT("Hull"),TEXT("Guard"),TEXT("Ammo"),TEXT("Boost")};
        static_assert(UE_ARRAY_COUNT(Short) == D::ShortcutCount);
        Label(Short[A], X+34, Y+34, bActive ? Blue : White, .5f, .81f);
        Label(Detail, X+34, Y+54, bLow ? Amber : Faint, .5f, .78f);
    };
    for (int32 Tile = 0; Tile < Shown.Num(); ++Tile)
    {
        const int32 I = Shown[Tile];
        const float Pitch = Deck.bOpen ? DeckUI::Pitch : DeckUI::FlightPitch(Deck.bVertical);
        const float AtX = Origin.X + (Deck.bVertical ? 0.f : Pitch * Tile);
        const float AtY = Origin.Y + (Deck.bVertical ? Pitch * Tile : 0.f);
        const bool bFocus = Deck.bOpen ? Deck.Page == D::Shortcuts &&
            (Hover == I || (!Deck.Drag.bMoving && Deck.Row == I)) : Hover == I || Deck.Assign == I;
        DrawTile(I, Deck.Slots[I], AtX, AtY, bFocus);
    }
    if (!Deck.bOpen)
    {
        const auto BarBox = Deck.BarBounds(W, H, Shown.Num());
        const auto Plus = DeckUI::Plus(BarBox, Deck.bVertical, W);
        Box(Plus.Min.X,Plus.Min.Y,42,42,Plus.IsInside(Mouse) ? Edge : Ink);
        Label(Deck.bPicker ? TEXT("x") : TEXT("+"),Plus.GetCenter().X,Plus.GetCenter().Y,Blue,.5f,1.35f);
        if (!Deck.bPicker) return;
        const auto Popup = DeckUI::Popup(BarBox, Deck.bVertical, W, H);
        Box(Popup.X,Popup.Y,772,360,Ink);
        Box(Popup.X,Popup.Y,772,3,Blue);
        Label(Deck.Assign == INDEX_NONE ? FString(TEXT("Click an action to use it now, or select a slot to assign.")) :
            FString::Printf(TEXT("Assign to slot %02d    /    Click that slot again to cancel"),Deck.Assign + 1),
            Popup.X+16,Popup.Y+28,White);
        for (int32 A = 0; A < D::ShortcutCount; ++A)
        {
            if (A == D::Empty && Deck.Assign == INDEX_NONE) continue;
            const auto Cell = DeckUI::LiveTile(Popup, A);
            DrawTile(INDEX_NONE, A, Cell.Min.X, Cell.Min.Y, Cell.IsInside(Mouse));
        }
        return;
    }
    const auto Panel = DeckUI::Panel(W, H, Deck.bVertical);
    const float X = Panel.Min.X, Y = Panel.Min.Y;
    Box(X,Y,Panel.GetSize().X,Panel.GetSize().Y,Ink);
    Box(X,Y,Panel.GetSize().X,3,Blue);
    Label(TEXT("COCKPIT"),X+36,Y+46,White,0,1.7f);
    Label(Pilot.Menu.Pad.bActive ? TEXT("B    Save and close") : TEXT("F5   Save and close"),X+784,Y+46,Faint,1);
    for (int32 I = 0; I < D::Pages; ++I)
    {
        const auto Tab = DeckUI::Tab(Panel.Min, I);
        Box(Tab.Min.X,Tab.Min.Y,Tab.GetSize().X,Tab.GetSize().Y,I==Deck.Page ? Edge : FLinearColor(.01f,.038f,.058f));
        Label(DeckUI::Titles[I],Tab.GetCenter().X,Tab.GetCenter().Y,I==Deck.Page ? Blue : Faint,.5f);
    }
    if (Deck.Page == D::Shortcuts)
    {
        Label(Pilot.Menu.Pad.bActive ? TEXT("Up / Down    Slot      Left / Right    Assign      X    Clear") : TEXT("Drag an action to a slot or drag between slots to swap."), X+36, Y+157, White);
        for (int32 A = 0; A < D::ShortcutCount; ++A)
        {
            const auto Tile = DeckUI::Picker(Panel.Min, A);
            DrawTile(INDEX_NONE, A, Tile.Min.X, Tile.Min.Y, Tile.IsInside(Mouse));
        }
        const auto Rotate = DeckUI::Rotate(Panel.Min);
        const bool bRotate = Deck.Row == 10 || Rotate.IsInside(Mouse);
        Box(Rotate.Min.X, Rotate.Min.Y, Rotate.GetSize().X, Rotate.GetSize().Y, bRotate ? Edge : Ink);
        Label(Deck.bVertical ? TEXT("Vertical    /    Rotate") : TEXT("Horizontal    /    Rotate"),
            Rotate.GetCenter().X, Rotate.GetCenter().Y, bRotate ? Amber : Blue, .5f);
        if (Deck.Row < 10)
            Label(FString::Printf(TEXT("Slot %02d    /    %s    /    %s"), Deck.Row+1,
                *SlotLabel(Deck.Row), DeckUI::Names[Deck.Slots[Deck.Row]]), X+36, Y+509, Amber);
        else Label(TEXT("Enter to rotate the bar"), X+36, Y+509, Amber);
    }
    const int32 Count = DeckUI::Count(Deck.Page);
    if (Deck.Page != D::Shortcuts)
    {
        const int32 Start = FMath::Clamp(Deck.Row - 4,0,FMath::Max(0,Count-9));
        for (int32 I = Start; I < FMath::Min(Start+9,Count); ++I)
        {
            const float Top = Y+148+44*(I-Start);
            FString Name, Value;
            if (Deck.Page == D::Bindings)
            {
                Name = DeckUI::Defaults()[I].Name;
                Value = Deck.bListening && Deck.Row == I ? TEXT("Press a key") : Deck.Keys[I].GetDisplayName().ToString();
            }
            if (Deck.Page == D::Video) Deck.DescribeVideo(I, Name, Value);
            if (Deck.Row == I) { Box(X+36,Top,744,41,Edge); Box(X+36,Top,3,41,Blue); }
            Label(Name,X+54,Top+20,Deck.Row == I ? White : Faint);
            Label(Value,X+758,Top+20,Deck.Row == I ? Blue : White,1);
        }
    }
    const TCHAR* Help[] = {TEXT("Enter to bind a key or mouse button. Existing bindings swap."),
        TEXT("Click a slot, then an action.    Left / Right   Change     Delete   Clear"),
        TEXT("Shift + arrows to move. Enter to hide or show."),
        TEXT("Left / Right to adjust. Graphics change when you close.")};
    FString Guidance = Help[Deck.Page];
    if (Pilot.Menu.Pad.bActive)
    {
        const TCHAR* PadHelp[] = {TEXT("Keyboard bindings   /   Start then X for controller settings"),
            TEXT("LB / RB   Page      Y   Restore quickslots      A   Cycle or rotate"),
            TEXT("D-pad   Select     LS   Move     A   Hide or show     Y   Reset"),
            TEXT("Left / Right   Change     Y   Reset     B   Apply and close")};
        Guidance = PadHelp[Deck.Page];
    }
    if (Deck.Page == D::Video && Deck.Row == D::CapRow)
        Guidance = Deck.bTypingCap ? TEXT("0 or 30-1000 FPS    Enter   Accept    Esc   Cancel    Backspace   Delete") :
            Pilot.Menu.Pad.bActive ? TEXT("Left / Right or A   Presets    0   Unlimited") :
            TEXT("Type 0 or 30-1000 FPS. Arrows or Enter cycle presets. Zero is unlimited.");
    if (Deck.Page == D::Video && Deck.Row == D::SizeRow)
        Guidance = TEXT("Choosing a resolution returns to windowed mode. Fullscreen uses the desktop.");
    if (Deck.bListening) Guidance = TEXT("Press a key to assign it. Escape cancels without changing the binding.");
    if (Deck.Drag.bMoving)
        Guidance = Hover == INDEX_NONE ? TEXT("Release over a slot to place it. Release elsewhere to cancel.") :
            FString::Printf(TEXT("Release over slot %02d to %s"), Hover + 1,
                Deck.Drag.Slot == INDEX_NONE ? TEXT("assign this action") : TEXT("swap actions"));
    if (Deck.bReadFailed) Guidance = TEXT("Invalid settings were reset. Review the keys and save with F5.");
    if (Deck.bSaveFailed) Guidance = TEXT("Last save failed. Check access to Cockpit.ini and press F5 to retry.");
    if (!Deck.Note.IsEmpty()) Guidance = Deck.Note;
    Label(Guidance,X+36,Y+565,!Deck.Note.IsEmpty() || Deck.bSaveFailed || Deck.bReadFailed ? Amber : Blue);
    Box(X+36,Y+597,744,1,Edge);
    Label(Deck.Page == D::Video ? (Pilot.Menu.Pad.bActive ?
        TEXT("Y   Reset graphics and HUD size, keep window mode and resolution") :
        TEXT("Home   Reset graphics and HUD size, keep window mode and resolution")) :
        TEXT("Tab   Next page       Up / Down   Select       Home   Reset page"),X+36,Y+624,Faint);
    Label(FString::Printf(TEXT("%d / %d"),Deck.Row+1,Count),X+780,Y+624,White,1);
    if (Deck.Drag.bMoving)
    {
        const double Width = Deck.Drag.Slot == INDEX_NONE ? 146. : DeckUI::Tile;
        const double AtX = Mouse.X + Width + 24. <= W ? Mouse.X + 16. : Mouse.X - Width - 16.;
        DrawTile(Deck.Drag.Slot, Deck.Drag.Item, AtX, FMath::Clamp(Mouse.Y - 34., 8., H - 76.), true);
    }
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeckTest, "Dorbit.Flight.Cockpit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FDeckTest::RunTest(const FString& Parameters)
{
    using D = FFlightDeck;
    D Deck;
    const int32 Pick = Deck.Keys.Find(EKeys::LeftMouseButton);
    const int32 Boost = Deck.Keys.Find(EKeys::LeftShift);
    TestFalse(TEXT("Pointer cannot become thrust"), Deck.Bind(0, EKeys::LeftMouseButton));
    TestFalse(TEXT("Nor via an indirect swap"), Deck.Bind(Pick, EKeys::W));
    TestFalse(TEXT("Shift stays a modifier"), Deck.Bind(Boost, EKeys::W));
    TestTrue(TEXT("A spare key can target"), Deck.Bind(Pick, EKeys::MiddleMouseButton));
    TestTrue(TEXT("A spare key can boost"), Deck.Bind(Boost, EKeys::ThumbMouseButton2));
    TestTrue(TEXT("Bindings resolve"), Deck.Key(EKeys::LeftShift) == EKeys::ThumbMouseButton2 &&
        Deck.Key(EKeys::LeftMouseButton) == EKeys::MiddleMouseButton);
    Deck.ResetPage();
    TestTrue(TEXT("Swap two bindings"), Deck.Bind(0,EKeys::S));
    TestTrue(TEXT("Swapping preserves reverse"), Deck.Key(EKeys::S) == EKeys::W);
    TestFalse(TEXT("Menus retain reserved keys"), Deck.Bind(0,EKeys::F7));
    TestTrue(TEXT("Side button"), Deck.Bind(0,EKeys::ThumbMouseButton));
    Deck.Page = D::Bindings;
    Deck.ResetPage();
    TestTrue(TEXT("Reset restores thrust"), Deck.Key(EKeys::W) == EKeys::W);
    Deck.Slots[0] = D::Repair;
    Deck.Page = D::Shortcuts;
    Deck.ResetPage();
    TestEqual(TEXT("First Pulse slot"), Deck.Slots[0], int32(D::Pulse1));
    TestEqual(TEXT("Empty tenth slot"), Deck.Slots[9], int32(D::Empty));
    const int32 FirstSlot = Deck.Keys.Num() - 10;
    TestTrue(TEXT("Swap slot and flight input"), Deck.Bind(FirstSlot, EKeys::H));
    TestTrue(TEXT("Slot shortcut follows the key"), Deck.SlotKey(0) == EKeys::H && Deck.Key(EKeys::H) == EKeys::One);
    const int32 Fire = DeckUI::Defaults().IndexOfByPredicate([](const auto& Entry) { return Entry.Key == EKeys::SpaceBar; });
    TestTrue(TEXT("A second conflict swaps instead of duplicating"), Deck.Bind(Fire, EKeys::H) &&
        Deck.SlotKey(0) == EKeys::SpaceBar && Deck.Caption(EKeys::SpaceBar) == TEXT("H"));
    TestFalse(TEXT("Map retains its key"), Deck.Bind(FirstSlot, EKeys::F4));
    TestFalse(TEXT("Out-of-range binding"), Deck.Bind(Deck.Keys.Num(), EKeys::A));

    // Exercise the same hit boxes and pointer transitions as the F5 editor.
    Deck.bOpen = true;
    Deck.Page = D::Bindings;
    const auto Panel = DeckUI::Panel(1920,1080,false);
    const auto Press = [&](FVector2D At) { Deck.Pointer(At,1920,1080,true,true,false); };
    const auto Release = [&](FVector2D At) { Deck.Pointer(At,1920,1080,false,false,true); };
    const auto Click = [&](FVector2D At) { Press(At); Release(At); };
    Click(DeckUI::Tab(Panel.Min, D::Shortcuts).GetCenter());
    TestEqual(TEXT("Mouse opens the picker"), Deck.Page, int32(D::Shortcuts));
    const auto First = Deck.BarBounds(1920,1080,10).Min + FVector2D(34.);
    const auto Last = First + FVector2D(9 * DeckUI::Pitch, 0);
    const auto Action = DeckUI::Picker(Panel.Min, D::Pulse1).GetCenter();
    Press(Action);
    Deck.Pointer(Last,1920,1080,false,true,false);
    TestTrue(TEXT("Drag carries a preview until release"), Deck.Drag.bMoving && Deck.Slots[9] == D::Empty);
    Release(Last);
    TestTrue(TEXT("Duplicate item from palette"), Deck.Slots[9] == D::Pulse1 && Deck.Slots[0] == D::Pulse1);
    Click(Last);
    Click(DeckUI::Picker(Panel.Min, D::Quartermaster).GetCenter());
    TestEqual(TEXT("Assign Quartermaster"), Deck.Slots[9], int32(D::Quartermaster));
    Press(DeckUI::Picker(Panel.Min, D::Regulator).GetCenter());
    Release(Last);
    TestEqual(TEXT("Drag Regulator"), Deck.Slots[9], int32(D::Regulator));
    Click(Last);
    Click(DeckUI::Picker(Panel.Min, D::Repair).GetCenter());
    TestEqual(TEXT("Click slot then action"), Deck.Slots[9], int32(D::Repair));
    Press(Last);
    Release(First);
    TestTrue(TEXT("Swap preserves rebound keys"), Deck.Slots[0] == D::Repair && Deck.Slots[9] == D::Pulse1 &&
        Deck.SlotKey(0) == EKeys::SpaceBar && Deck.SlotKey(9) == EKeys::Zero);
    Press(Action);
    Release(First + FVector2D(36.,0.));
    TestTrue(TEXT("Drop in gutter cancels"), Deck.Slots[0] == D::Repair && Deck.Drag.Item == INDEX_NONE);
    Click(DeckUI::Rotate(Panel.Min).GetCenter());
    TestTrue(TEXT("Rotate shortcut bar"), Deck.bVertical);
    const auto Vertical = Deck.BarBounds(1920,1080,10);
    Press(DeckUI::Picker(DeckUI::Panel(1920,1080,true).Min, D::Empty).GetCenter());
    Release(Vertical.Min + FVector2D(34.));
    TestEqual(TEXT("Clear a vertical slot"), Deck.Slots[0], int32(D::Empty));
    Press(Vertical.Min + FVector2D(34.));
    Deck.ResetPage();
    TestTrue(TEXT("Reset cancels pending drops"), Deck.Drag.Item == INDEX_NONE && !Deck.bCustom);
    Deck.bOpen = false;

    FSentinelCombat Combat;
    uint32 Pulse = 0, Kite = 0;
    Combat.SelectAmmo(D::Pulse3, 0, Pulse, Kite);
    TestTrue(TEXT("No target only selects ammo"), Pulse == 2 && !Combat.bAuto);
    auto& Alien = Combat.View.contacts[0];
    Combat.Selected = Alien.id = Alien.life = 1;
    Alien.hull = 100.f;
    Combat.SelectAmmo(D::Pulse1, 0, Pulse, Kite);
    TestTrue(TEXT("Laser ammo with a lock starts fire"), !Pulse && Combat.bAuto);
    Combat.SelectAmmo(D::Pulse2, 0, Pulse, Kite);
    TestTrue(TEXT("Changing tier keeps lasers firing"), Pulse == 1 && Combat.bAuto);
    D Live;
    Live.bPicker = true;
    TestTrue(TEXT("Picker includes the empty tenth slot"),
        Live.Slots[9] == D::Empty && Live.VisibleSlots(Combat.View,Pulse,Kite,true).Num() == 10);
    Live.Assign = 9;
    Combat.SelectAmmo(Live.Choose(D::Pulse4),0,Pulse,Kite);
    TestTrue(TEXT("Live assignment neither fires nor changes the selected tier"),
        !Live.bPicker && Live.Slots[9] == D::Pulse4 && Pulse == 1 && Combat.bAuto);
    TestEqual(TEXT("All ten occupied slots remain visible after assignment"),
        Live.VisibleSlots(Combat.View,Pulse,Kite,true).Num(),10);
    Live.bPicker = true;
    Combat.SelectAmmo(Live.Choose(D::Pulse3),0,Pulse,Kite);
    TestTrue(TEXT("Direct use switches live fire without editing"),
        !Live.bPicker && Live.Slots[9] == D::Pulse4 && Pulse == 2 && Combat.bAuto);
    TestTrue(TEXT("Kite selection requests one shot"), Combat.SelectAmmo(D::Kite3, 0, Pulse, Kite) && Kite == 2);
    TestFalse(TEXT("Launcher ammo cannot fire a single"), Combat.SelectAmmo(D::RookH, 0, Pulse, Kite));
    Alien.respawn = 1;
    Combat.SelectAmmo(D::Pulse4, 0, Pulse, Kite);
    TestTrue(TEXT("Retired contact cannot start fire"), Pulse == 3 && !Combat.bAuto);
    TestFalse(TEXT("Retired contact cannot launch a Kite"), Combat.SelectAmmo(D::Kite1, 0, Pulse, Kite));
    Combat.Selected = 999;
    Combat.SelectAmmo(D::Pulse1, 0, Pulse, Kite);
    TestFalse(TEXT("Stale contact index"), Combat.bAuto);

    const auto Shown = Deck.VisibleSlots(Combat.View, 0, 0, true);
    TestTrue(TEXT("Tutorial keeps occupied or selected ammo and single fire"),
        Shown.Contains(0) && !Shown.Contains(1) && Shown.Contains(4) && Shown.Contains(6) && !Shown.Contains(7));
    TestTrue(TEXT("A hidden Pulse II shortcut explains the empty magazine"),
        Deck.Shortcut(1,Shown) == D::Empty && Deck.Alert.Contains(TEXT("Pulse II")) && Deck.AlertUntil > 0.);
    const auto Bounds = Deck.BarBounds(1920,1080,Shown.Num());
    TestEqual(TEXT("Compact second tile still uses the fifth slot"),
        Deck.HitSlot(Shown, Bounds.Min + FVector2D(DeckUI::FlightPitch(false) + 8, 8), 1920, 1080), 4);
    TestEqual(TEXT("Flight gutter is not clickable"),
        Deck.HitSlot(Shown, Bounds.Min + FVector2D(DeckUI::FlightWidth + 2, 8), 1920, 1080), INDEX_NONE);
    Deck.bVertical = true;
    const auto Column = Deck.BarBounds(1920,1080,Shown.Num());
    TestEqual(TEXT("Vertical pitch follows the tall cards"),
        Deck.HitSlot(Shown, Column.Min + FVector2D(40, DeckUI::FlightPitch(true) + 88), 1920, 1080), 4);
    Deck.bVertical = false;
    Deck.Hidden[D::Bar] = true;
    TestTrue(TEXT("Hidden bar retains keyboard actions"), Deck.VisibleSlots(Combat.View, 0, 0, true) == Shown);
    Deck.bOpen = true;
    TestFalse(TEXT("Cockpit leaves quickslot keys visible"),
        DeckUI::Panel(1920,1080,false).Intersect(Deck.BarBounds(1920,1080,10)));
    Deck.Offset[D::Bar] = FVector2D(0,-360);
    TestFalse(TEXT("Custom horizontal preview clears the panel"),
        DeckUI::Panel(1920,1080,false).Intersect(Deck.BarBounds(1920,1080,10)));
    Deck.bOpen = false;
    TestEqual(TEXT("Closing restores the in-flight bar"), Deck.BarBounds(1920,1080,10).Min.Y, 532.);
    Deck.bVertical = true;
    Deck.bOpen = true;
    Deck.Offset[D::Bar] = FVector2D(900,0);
    TestFalse(TEXT("Custom vertical preview clears the panel"),
        DeckUI::Panel(1920,1080,true).Intersect(Deck.BarBounds(1920,1080,10)));
    Deck.bOpen = false;
    Deck.Offset[D::Bar] = FVector2D(1920,1080);
    TestTrue(TEXT("Keep the vertical strip on screen"),
        Deck.BarBounds(1920,1080,10).Max.Equals(FVector2D(1908,1068)));

    // Exercise the same on-disk format without reading or applying the user's graphics preferences.
    const FString Root = FPaths::AutomationTransientDir() / FGuid::NewGuid().ToString();
    const FString MenuFile = Root / TEXT("Flight.ini");
    Deck.Path = Root / TEXT("Cockpit.ini");
    Deck.Slots[9] = D::Repair;
    Deck.bSnap = false;
    Deck.Resize(D::Radar,120);
    Deck.MovePanel(D::Radar,{131,137},1920,1080);
    Deck.Save();
    TestFalse(TEXT("Save private cockpit fixture"), Deck.bSaveFailed);
    D Restored;
    Restored.Load(MenuFile);
    TestTrue(TEXT("Restore swapped controls, shortcuts and layout"), !Restored.bReadFailed &&
        Restored.Keys == Deck.Keys && Restored.Slots[9] == D::Repair && Restored.Hidden[D::Bar] &&
        Restored.bVertical && Restored.Offset[D::Bar].Equals(Deck.Offset[D::Bar]));
    TestTrue(TEXT("Moved and resized panels retain opt-in across a reload"),
        !Restored.bSnap && Restored.ShouldShow(D::Radar,0) && Restored.Percent[D::Radar] == 120 &&
        Restored.Ratio[D::Radar] == Deck.Ratio[D::Radar]);
    Restored.Page = D::Instruments;
    Restored.ResetPage();
    TestTrue(TEXT("Reset restores story gates and default placement"), Restored.bSnap &&
        Restored.Percent[D::Radar] == 100 && Restored.Ratio[D::Radar].X == -1 &&
        !Restored.ShouldShow(D::Radar,0) && !Restored.ShouldShow(D::Destination,0) && !Restored.ShouldShow(D::Tips,0) &&
        Restored.ShouldShow(D::Target,0,true) && Restored.ShouldShow(D::Radar,DorbitFlight::Campaign::index("survey_run")));
    Restored.Toggle(D::Radar);
    TestTrue(TEXT("Early show overrides introduction"), Restored.ShouldShow(D::Radar,0));
    Restored.Toggle(D::Radar);
    TestFalse(TEXT("Hide overrides progression"), Restored.ShouldShow(D::Radar,DorbitFlight::Campaign::Count));
    Restored.Resize(D::Reticle,170);
    Restored.MovePanel(D::Reticle,{64,64},1920,1080);
    TestTrue(TEXT("Sight stays on the nose"),Restored.LayoutBounds(D::Reticle,1920,1080).GetCenter().Equals({960,540}));
    TestTrue(TEXT("Write legacy frame preset"), FFileHelper::SaveStringToFile(
        TEXT("[Cockpit]\nFrameLimit=4\n"), *Deck.Path));
    Restored.Load(MenuFile);
    TestTrue(TEXT("Old presets retain their cap"), !Restored.bReadFailed && Restored.FrameLimit == 120);
    Restored.Page = D::Video;
    Restored.Row = D::CapRow;
    Restored.AdjustVideo(1, false);
    TestEqual(TEXT("Next preset after 120"), Restored.FrameLimit, 144);
    Restored.AdjustVideo(-1, false);
    TestEqual(TEXT("Previous preset from 144"), Restored.FrameLimit, 120);
    for (const int32 Start : {-1, 0})
    {
        Restored.FrameLimit = Start;
        Restored.AdjustVideo(1, false);
        TestEqual(TEXT("First positive cap is playable"), Restored.FrameLimit, 30);
    }
    TestTrue(TEXT("Typed cap limits"), !D::ValidCap(1) && !D::ValidCap(29) && D::ValidCap(30) &&
        D::ValidCap(0) && D::ValidCap(121) && D::ValidCap(1000) && !D::ValidCap(1001));
    Restored.FrameLimit = 121;
    Restored.Row = D::SizeRow;
    Restored.AdjustVideo(1, false);
    Restored.Row = D::HUDRow;
    Restored.AdjustVideo(1, false);
    Restored.VSyncChoice = 1;
    Restored.RenderIndex = 2;
    Restored.Save();
    Restored.Load(MenuFile);
    TestTrue(TEXT("Custom cap and graphics round trip without applying a fixture"),
        !Restored.bReadFailed && Restored.FrameLimit == 121 && Restored.WindowType == 0 &&
        Restored.WindowPreset == 0 && Restored.VSyncChoice == 1 && Restored.RenderIndex == 2 &&
        FMath::IsNearlyEqual(Restored.HudFactor(), 1.15f));
    for (int32 Index = 0; Index < 5; ++Index)
    {
        D LayoutDeck;
        LayoutDeck.HudIndex = Index;
        const float Zoom = LayoutDeck.HudFactor();
        const FFlightLayout Layout{1920.f / Zoom, 1080.f / Zoom, 54.f, Zoom > 1.f};
        const float TextZoom = 1.6f / FMath::Max(1.f, Zoom);
        const float RadioEnd = Layout.CommsTop(TextZoom) + 56 + 96 * TextZoom;
        const float Ratio = Zoom / LayoutDeck.BarFactor();
        const auto Bar = LayoutDeck.BarBounds(Layout.W * Ratio, Layout.H * Ratio, 10);
        const auto Strip = Layout.HintOrigin(), End = Strip + Layout.HintSize();
        TestTrue(TEXT("Two hint rows fit below ten slots, between dial and target"),
            Strip.Y > Bar.Max.Y / Ratio && Strip.X > 486 && End.X < Layout.W - 414 && End.Y <= Layout.H - 11);
        TestTrue(TEXT("Full hints at Auto or smaller fit below the bar"), Layout.Enlarged ||
            (Layout.H - 82 > Bar.Max.Y / Ratio && Layout.W * .5 - 470 > 486));
        TestTrue(TEXT("Full bar and lesson clear the gauge"), Bar.Min.X / Ratio > 486 &&
            Layout.W * .5f - 330 * Layout.LessonScale() > 486);
        TestTrue(TEXT("Four large radio lines clear the sight and dial"),
            Layout.Left + Layout.CommsWidth(TextZoom) + 22 < Layout.W * .5f - 16 &&
            RadioEnd < Layout.H - 304);
        TestTrue(TEXT("Ammo and target do not overlap"), Layout.RightRow(635) < Layout.TargetBase() - 125);
        TestTrue(TEXT("Room for three hunts"), Layout.Enlarged ?
            Layout.HuntRow() + 58 < Bar.Min.Y / Ratio :
            RadioEnd + 10 < Layout.HuntRow() && Layout.HuntRow() + 58 < Layout.H - 304);
    }
    Restored.Page = D::Video;
    Restored.ResetPage();
    Restored.Save();
    Restored.Load(MenuFile);
    TestTrue(TEXT("Graphics reset persists and preserves window choices"), !Restored.bReadFailed &&
        Restored.WindowPreset == 0 && Restored.WindowType == 0 && Restored.FrameLimit == 0 &&
        Restored.Quality == 2 && Restored.VSyncChoice == 0 && Restored.RenderIndex == 3 &&
        Restored.ShadowLevel == 2 && Restored.PostLevel == 2 && Restored.FXLevel == 2 &&
        Restored.HudFactor() == 1.f);
    TestTrue(TEXT("Write unsafe old cap"), FFileHelper::SaveStringToFile(TEXT("[Cockpit]\nFrameCap=1\n"), *Deck.Path));
    Restored.Load(MenuFile);
    TestTrue(TEXT("Unsafe saved cap ignored"), Restored.bReadFailed && Restored.FrameLimit == -1);
    TestTrue(TEXT("Write invalid video fields"), FFileHelper::SaveStringToFile(
        TEXT("[Cockpit]\nFrameCap=1001\nWindowPreset=-2\nRenderIndex=4\nHudIndex=5\n"), *Deck.Path));
    Restored.Load(MenuFile);
    TestTrue(TEXT("Invalid video fields do not change defaults"), Restored.bReadFailed &&
        Restored.FrameLimit == -1 && Restored.WindowPreset == -1 && Restored.RenderIndex == -1 && Restored.HudFactor() == 1.f);
    TestTrue(TEXT("Write unversioned cockpit"), FFileHelper::SaveStringToFile(
        TEXT("[Cockpit]\nX0=64\nY0=-256\nX2=-112\nY2=-304\nX3=64\nY3=-96\nHide2=True\n"), *Deck.Path));
    Restored.Load(MenuFile);
    const auto CheckMigration = [&]()
    {
        TestTrue(TEXT("Keep the old gauge position"), !Restored.bReadFailed &&
            Restored.Position(D::Speed, {32,776}, {454,288}, 1920,1080).Equals({118,658}));
        TestTrue(TEXT("Keep hidden radar position relative to the right edge"), Restored.Hidden[D::Radar] &&
            FFlightChart().Radar(Restored, 2560,1080).Min.Equals({2098,184}));
        TestTrue(TEXT("Keep nine occupied slots at the old top left"),
            Restored.BarBounds(1920,1080,9).Min.Equals({700,760}));
        TestTrue(TEXT("Unmoved instruments take the new defaults"),
            Restored.Offset[D::Performance].IsZero() && Restored.Offset[D::Tips].IsZero());
    };
    CheckMigration();
    Restored.Save();
    TestFalse(TEXT("Save migrated cockpit"), Restored.bSaveFailed);
    Restored.Load(MenuFile);
    CheckMigration();
    TestTrue(TEXT("Write vertical legacy cockpit"), FFileHelper::SaveStringToFile(
        TEXT("[Cockpit]\nVertical=True\nX3=48\nY3=-96\nX2=1920\nY2=1080\nY4=-80\nY5=-96\n"), *Deck.Path));
    Restored.Load(MenuFile);
    TestTrue(TEXT("Vertical bar migration uses occupied slots and vertical pitch"),
        Restored.bVertical && Restored.BarBounds(1920,1080,9).Min.Equals({80,120}));
    TestTrue(TEXT("Large legacy displacements stay in bounds"),
        FFlightChart().Radar(Restored,1920,1080).Max.Equals({1908,1068}));
    TestTrue(TEXT("Keep the old frame rate and primary hint line"),
        Restored.Position(D::Performance,{1758,1026},{108,28},1920,1080).Equals({906,946}) &&
        Restored.Position(D::Tips,{598,998},{908,68},1920,1080).Equals({506,896}));
    Restored.Save();
    Restored.Load(MenuFile);
    TestTrue(TEXT("Keep a moved frame rate centred at ultrawide resolution"),
        Restored.Position(D::Performance,{2398,1026},{108,28},2560,1080).Equals({1226,946}));
    Restored.Page = D::Instruments;
    Restored.ResetPage();
    Restored.Save();
    Restored.Load(MenuFile);
    TestTrue(TEXT("Reset restores current anchors after another load"),
        !Restored.bReadFailed && !Restored.bCentreFPS && FFlightChart().Radar(Restored,1920,1080).Min.Equals({1538,34}) &&
        Restored.BarBounds(1920,1080,9).Min.Equals({12,90}) && Restored.Offset[D::Speed].IsZero());
    TestTrue(TEXT("Write unsupported layout version"), FFileHelper::SaveStringToFile(
        TEXT("[Cockpit]\nLayoutVersion=999\nX2=16\nSlot9=1\n"), *Deck.Path));
    Restored.Load(MenuFile);
    TestTrue(TEXT("An unknown layout skips offsets and keeps unrelated settings"),
        Restored.bReadFailed && Restored.Offset[D::Radar].IsZero() && Restored.Slots[9] == D::Pulse1);
    TestTrue(TEXT("Write malformed settings fixture"), FFileHelper::SaveStringToFile(
        TEXT("[Controls]\nW=S\nS=S\n[Cockpit]\nSlot0=999\nX0=20000\nHide0=maybe\nFrameLimit=9\n"), *Deck.Path));
    Restored.Load(MenuFile);
    TestTrue(TEXT("Bad input cannot steal a key or escape the layout"), Restored.bReadFailed &&
        Restored.Key(EKeys::W) == EKeys::W && Restored.Slots[0] == D::Pulse1 && Restored.Offset[0].IsZero() &&
        !Restored.Hidden[0] && Restored.FrameLimit == -1);
    TestTrue(TEXT("Remove private cockpit fixture"), IFileManager::Get().Delete(*Deck.Path));
    TestTrue(TEXT("Remove empty fixture directory"), IFileManager::Get().DeleteDirectory(*Root, true, false));
    Deck.Load(FString());
    TestTrue(TEXT("Automation ignores local files"), Deck.Path.IsEmpty() && !Deck.bVertical);
    return true;
}
#endif
