#include "FlightDeck.h"

#include "FlightPilot.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "GameFramework/GameUserSettings.h"
#include "Engine/Font.h"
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
        // Keep the ten slot bindings together, in bar order. Keys belong to positions.
        {EKeys::One,TEXT("Quickslot 1")}, {EKeys::Two,TEXT("Quickslot 2")}, {EKeys::Three,TEXT("Quickslot 3")},
        {EKeys::Four,TEXT("Quickslot 4")}, {EKeys::Five,TEXT("Quickslot 5")}, {EKeys::Six,TEXT("Quickslot 6")},
        {EKeys::Seven,TEXT("Quickslot 7")}, {EKeys::Eight,TEXT("Quickslot 8")}, {EKeys::Nine,TEXT("Quickslot 9")},
        {EKeys::Zero,TEXT("Quickslot 10")}
    };
    return List;
}
constexpr const TCHAR* Titles[] = {TEXT("Controls"), TEXT("Quickslots"), TEXT("HUD layout"), TEXT("Graphics")};
constexpr const TCHAR* Instruments[] = {TEXT("Speed and boost"), TEXT("Target"), TEXT("Radar"),
    TEXT("Quickslots"), TEXT("Frame rate"), TEXT("Key hints")};
constexpr const TCHAR* Names[] = {TEXT("Empty"), TEXT("Pulse I"), TEXT("Pulse II"), TEXT("Pulse III"), TEXT("Pulse IV"),
    TEXT("Kite I"), TEXT("Kite II"), TEXT("Kite III"), TEXT("Kite IV"), TEXT("Rook S"), TEXT("Rook H"),
    TEXT("Fire Kite"), TEXT("Launcher"), TEXT("Unload"), TEXT("Repair"), TEXT("Watchdog")};
constexpr const TCHAR* Levels[] = {TEXT("System"), TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Epic")};
constexpr int32 Limits[] = {0, 30, 60, 90, 120, 144};
static_assert(UE_ARRAY_COUNT(Names) == D::ShortcutCount && UE_ARRAY_COUNT(Instruments) == D::InstrumentCount);

bool Allowed(FKey Key)
{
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
    return Page == D::Bindings ? Defaults().Num() : Page == D::Shortcuts ? 11 : Page == D::Instruments ? int32(D::InstrumentCount) : 2;
}
constexpr float Pitch = 72.f, Tile = 68.f;
constexpr double PreviewGap = 24.;
FBox2D Panel(double W, double H, bool bVertical)
{
    const FVector2D Size(820., 660.);
    // Reserve room below the editor for the horizontal quickslot preview.
    const FVector2D Corner((W - Size.X) * .5, (H - Size.Y - (bVertical ? 0. : Tile + PreviewGap)) * .5);
    return {Corner, Corner + Size};
}

FString ShortKey(FKey Key)
{
    if (Key == EKeys::SpaceBar) return TEXT("Space");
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
    for (auto& PositionOffset : Offset) PositionOffset = FVector2D::ZeroVector;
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
    if (!Keys.IsValidIndex(Index) || !DeckUI::Allowed(NewKey)) return false;
    const int32 Other = Keys.Find(NewKey);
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
        if (!DeckUI::Allowed(Binding) || Restored.Contains(Binding))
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
    Quality = Read(TEXT("Quality"), -1, -1, 3);
    FrameLimit = Read(TEXT("FrameLimit"), -1, -1, UE_ARRAY_COUNT(DeckUI::Limits) - 1);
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
    for (int32 I = 0; I < InstrumentCount; ++I)
    {
        File.SetInt64(TEXT("Cockpit"), *FString::Printf(TEXT("X%d"),I), int32(Offset[I].X));
        File.SetInt64(TEXT("Cockpit"), *FString::Printf(TEXT("Y%d"),I), int32(Offset[I].Y));
        File.SetBool(TEXT("Cockpit"), *FString::Printf(TEXT("Hide%d"),I), Hidden[I]);
    }
    File.SetInt64(TEXT("Cockpit"), TEXT("Quality"), Quality);
    File.SetInt64(TEXT("Cockpit"), TEXT("FrameLimit"), FrameLimit);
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
    const FVector2D P = Anchor + Offset[Id];
    return {FMath::Clamp(P.X, 12., W - Size.X - 12.), FMath::Clamp(P.Y, 12., H - Size.Y - 12.)};
}

FFlightDeck::FSlots FFlightDeck::VisibleSlots(const DorbitFlight::EncounterView& View, uint32 Pulse,
    uint32 Kite, bool bCampaign) const
{
    // Match the introductory bar. Editing, moving or rotating it exposes the full loadout.
    const bool bIntro = bCampaign && !bOpen && !bCustom && !bVertical && Offset[Bar].IsZero() &&
        View.campaign.state.step < DorbitFlight::Campaign::index("dead_air");
    FSlots Shown;
    for (int32 I = 0; I < 10; ++I)
    {
        const int32 A = Slots[I];
        if (!A && !bOpen) continue;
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
    const double Span = Count * DeckUI::Pitch;
    const FVector2D Size = bVertical ? FVector2D(DeckUI::Tile, Span) : FVector2D(Span, DeckUI::Tile);
    // Keep the centreline clear for the waypoint, guidance status and first-flight lesson.
    const FVector2D Anchor = bVertical ? FVector2D(32., (H - Span) * .5) : FVector2D((W - Span) * .5, H - 224.);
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
    const auto P = Mouse - BarBounds(W, H, Shown.Num()).Min;
    const double Along = bVertical ? P.Y : P.X, Across = bVertical ? P.X : P.Y;
    if (Along < 0 || Along >= Shown.Num() * DeckUI::Pitch || Across < 0 || Across >= DeckUI::Tile) return INDEX_NONE;
    return Shown[int32(Along / DeckUI::Pitch)];
}

FFlightDeck::EShortcut FFlightDeck::Pressed(APlayerController& PC, const FSlots& Shown,
    bool bShowBar, bool& bClicked) const
{
    bClicked = false;
    if (bShowBar && !Hidden[Bar] && PC.WasInputKeyJustPressed(EKeys::LeftMouseButton))
    {
        FVector2D Mouse;
        int32 W, H;
        PC.GetViewportSize(W,H);
        const double Scale = FMath::Min(W / 1920., H / 1080.);
        if (Scale > 0 && PC.GetMousePosition(Mouse.X, Mouse.Y))
        {
            const int32 I = HitSlot(Shown, Mouse / Scale, W / Scale, H / Scale);
            if (I != INDEX_NONE)
            {
                bClicked = true;
                return EShortcut(Slots[I]);
            }
        }
    }
    for (int32 I : Shown)
        if (PC.WasInputKeyJustPressed(SlotKey(I))) return EShortcut(Slots[I]);
    return Empty;
}

void FFlightDeck::ApplyVideo() const
{
    if (!GEngine || Path.IsEmpty() || (FrameLimit < 0 && Quality < 0)) return;
    if (auto* Settings = GEngine->GetGameUserSettings())
    {
        if (Quality >= 0) Settings->SetOverallScalabilityLevel(Quality);
        if (FrameLimit >= 0) Settings->SetFrameRateLimit(float(DeckUI::Limits[FrameLimit]));
        Settings->ApplyNonResolutionSettings();
    }
}

void FFlightDeck::ResetPage()
{
    const FFlightDeck Defaults;
    if (Page == Bindings) Keys = Defaults.Keys;
    if (Page == Shortcuts)
    {
        for (int32 I = 0; I < 10; ++I) Slots[I] = Defaults.Slots[I];
        bVertical = bCustom = false;
    }
    if (Page == Instruments)
        for (int32 I = 0; I < InstrumentCount; ++I)
        {
            Offset[I] = FVector2D::ZeroVector;
            Hidden[I] = false;
        }
    if (Page == Video)
    {
        Quality = 2;
        FrameLimit = 0;
    }
}

bool FFlightDeck::Poll(APlayerController& PC)
{
    const auto Tap = [&](FKey K){ return PC.WasInputKeyJustPressed(K); };
    if (bReleasing)
    {
        bReleasing = PC.IsInputKeyDown(EKeys::Escape) || PC.IsInputKeyDown(EKeys::F5);
        for (const FKey& K : Keys) bReleasing |= PC.IsInputKeyDown(K);
        return true;
    }
    if (!bOpen)
    {
        if (!Tap(EKeys::F5)) return false;
        bOpen = true;
        Note.Empty();
        return true;
    }
    if (bListening)
    {
        if (Tap(EKeys::Escape)) { bListening = false; Note.Empty(); return true; }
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
        bOpen = false;
        bReleasing = true;
        Save();
        ApplyVideo();
        return true;
    }
    if (Tap(EKeys::Tab))
    {
        Page = (Page + 1) % Pages;
        Row = 0;
        Note.Empty();
        return true;
    }
    if (Tap(EKeys::Home)) { ResetPage(); return true; }
    const int32 Count = DeckUI::Count(Page);
    const int32 X = int32(Tap(EKeys::Right)) - int32(Tap(EKeys::Left));
    const int32 Y = int32(Tap(EKeys::Down)) - int32(Tap(EKeys::Up));
    const bool bEnter = Tap(EKeys::Enter);
    if (Page == Instruments && (PC.IsInputKeyDown(EKeys::LeftShift) || PC.IsInputKeyDown(EKeys::RightShift)))
    {
        auto& P = Offset[Row];
        P.X = FMath::Clamp(P.X + 16 * X, -1920., 1920.);
        P.Y = FMath::Clamp(P.Y + 16 * Y, -1080., 1080.);
        return true;
    }
    Row = (Row + Count + Y) % Count;
    if (Page == Bindings && bEnter) bListening = true;
    if (Page == Instruments && bEnter) Hidden[Row] = !Hidden[Row];
    if (Page == Shortcuts)
    {
        if (X || bEnter || Tap(EKeys::Delete)) bCustom = true;
        if (Row == 10)
        {
            if (X || bEnter) bVertical = !bVertical;
        }
        else if (Tap(EKeys::Delete)) Slots[Row] = 0;
        else Slots[Row] = (Slots[Row] + ShortcutCount + X + int32(bEnter)) % ShortcutCount;
    }
    if (Page == Video && (X || bEnter))
    {
        if (Row == 0) Quality = (Quality + 4 + X + int32(bEnter)) % 4;
        else FrameLimit = (FrameLimit + 6 + X + int32(bEnter)) % 6;
    }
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
    if (!Deck.Hidden[D::Bar] || Deck.bOpen)
    {
        const auto Shown = Pilot.FlightSlots();
        const auto Origin = Deck.BarBounds(W, H, Shown.Num()).Min;
        const auto& Fight = Pilot.Combat.View;
        const auto Amount = [](uint32 Count)
        {
            if (Count >= 1000000) return FString::Printf(TEXT("%.1fM"), Count / 1000000.);
            return Count >= 1000 ? FString::Printf(TEXT("%.1fk"), Count / 1000.) : LexToString(Count);
        };
        const auto* PC = GetOwningPlayerController();
        FVector2D Mouse;
        const int32 Hover = PC && !Deck.bOpen && PC->GetMousePosition(Mouse.X, Mouse.Y) ?
            Deck.HitSlot(Shown, Mouse / Scale, W, H) : INDEX_NONE;
        for (int32 Tile = 0; Tile < Shown.Num(); ++Tile)
        {
            const int32 I = Shown[Tile], A = Deck.Slots[I];
            const float X = Origin.X + (Deck.bVertical ? 0.f : DeckUI::Pitch * Tile);
            const float Y = Origin.Y + (Deck.bVertical ? DeckUI::Pitch * Tile : 0.f);
            const bool bPulse = A >= D::Pulse1 && A <= D::Pulse4;
            const bool bKite = A >= D::Kite1 && A <= D::Kite4;
            const bool bRook = A == D::RookS || A == D::RookH;
            const bool bActive = (bPulse && int32(Pilot.Pulse) == A - D::Pulse1) ||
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
            else if (A == D::Watchdog)
            {
                bLow = !Fight.kit.controller;
                Detail = bLow ? TEXT("No kit") : Fight.kit.enabled ? TEXT("On") : TEXT("Off");
            }
            const bool bFocus = Hover == I || (Deck.bOpen && Deck.Page == D::Shortcuts && Deck.Row == I);
            Box(X,Y,DeckUI::Tile,DeckUI::Tile,bFocus || bActive ? Edge : Ink);
            Box(X,Y,DeckUI::Tile,3,bFocus ? Amber : bActive ? Blue : Edge);
            Label(DeckUI::ShortKey(Deck.SlotKey(I)), X+34, Y+14, bFocus ? Amber : Blue, .5f, .8f);
            static constexpr const TCHAR* Short[] = {TEXT("-"),TEXT("Pulse I"),TEXT("Pulse II"),TEXT("Pulse III"),TEXT("Pulse IV"),
                TEXT("Kite I"),TEXT("Kite II"),TEXT("Kite III"),TEXT("Kite IV"),TEXT("Rook S"),TEXT("Rook H"),
                TEXT("Fire"),TEXT("Rack"),TEXT("Unload"),TEXT("Hull"),TEXT("Guard")};
            static_assert(UE_ARRAY_COUNT(Short) == D::ShortcutCount);
            Label(Short[A], X+34, Y+34, bActive ? Blue : White, .5f, .81f);
            Label(Detail, X+34, Y+54, bLow ? Amber : Faint, .5f, .78f);
        }
    }
    if (!Deck.bOpen) return;
    const auto Panel = DeckUI::Panel(W, H, Deck.bVertical);
    const float X = Panel.Min.X, Y = Panel.Min.Y;
    Box(X,Y,Panel.GetSize().X,Panel.GetSize().Y,Ink);
    Box(X,Y,Panel.GetSize().X,3,Blue);
    Label(TEXT("COCKPIT"),X+36,Y+46,White,0,1.7f);
    Label(TEXT("F5   Save and close"),X+784,Y+46,Faint,1);
    for (int32 I = 0; I < D::Pages; ++I)
    {
        const float At = X + 36 + 187*I;
        Box(At,Y+88,183,42,I==Deck.Page ? Edge : FLinearColor(.01f,.038f,.058f));
        Label(DeckUI::Titles[I],At+91,Y+109,I==Deck.Page ? Blue : Faint,.5f);
    }
    const int32 Count = DeckUI::Count(Deck.Page);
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
        if (Deck.Page == D::Shortcuts)
        {
            Name = I == 10 ? FString(TEXT("Orientation")) :
                FString::Printf(TEXT("Slot %02d    /    %s"), I+1, *DeckUI::ShortKey(Deck.SlotKey(I)));
            Value = I == 10 ? (Deck.bVertical ? TEXT("Vertical") : TEXT("Horizontal")) : DeckUI::Names[Deck.Slots[I]];
        }
        if (Deck.Page == D::Instruments)
        {
            Name = DeckUI::Instruments[I];
            Value = Deck.Hidden[I] ? TEXT("Hidden") : FString::Printf(TEXT("%+d,  %+d"),int32(Deck.Offset[I].X),int32(Deck.Offset[I].Y));
        }
        if (Deck.Page == D::Video)
        {
            Name = I ? TEXT("Frame limit") : TEXT("Graphics quality");
            Value = I ? (Deck.FrameLimit > 0 ? FString::Printf(TEXT("%d FPS"), DeckUI::Limits[Deck.FrameLimit]) :
                FString(Deck.FrameLimit == 0 ? TEXT("Unlimited") : TEXT("System"))) :
                FString(DeckUI::Levels[Deck.Quality+1]);
        }
        if (Deck.Row == I) { Box(X+36,Top,744,41,Edge); Box(X+36,Top,3,41,Blue); }
        Label(Name,X+54,Top+20,Deck.Row == I ? White : Faint);
        Label(Value,X+758,Top+20,Deck.Row == I ? Blue : White,1);
    }
    const TCHAR* Help[] = {TEXT("Enter to bind a key or mouse button. Existing bindings swap."),
        TEXT("Left / Right to choose an action. Delete to clear a slot."),
        TEXT("Shift + arrows to move. Enter to hide or show."),
        TEXT("Left / Right to adjust. Graphics change when you close.")};
    FString Guidance = Help[Deck.Page];
    if (Deck.bListening) Guidance = TEXT("Press a key to assign it. Escape cancels without changing the binding.");
    if (Deck.Page == D::Shortcuts && Deck.Row < 10)
    {
        const int32 A = Deck.Slots[Deck.Row];
        if (A >= D::Pulse1 && A <= D::Pulse4)
            Guidance = TEXT("Left / Right   Change     Delete   Clear     Pulse starts fire with a live lock.");
        else if (A >= D::Kite1 && A <= D::Kite4)
            Guidance = TEXT("Left / Right   Change     Delete   Clear     Kite fires once with a live lock.");
    }
    if (Deck.bReadFailed) Guidance = TEXT("Invalid settings were reset. Review the keys and save with F5.");
    if (Deck.bSaveFailed) Guidance = TEXT("Last save failed. Check access to Cockpit.ini and press F5 to retry.");
    if (!Deck.Note.IsEmpty()) Guidance = Deck.Note;
    Label(Guidance,X+36,Y+565,!Deck.Note.IsEmpty() || Deck.bSaveFailed || Deck.bReadFailed ? Amber : Blue);
    Box(X+36,Y+597,744,1,Edge);
    Label(TEXT("Tab   Next page       Up / Down   Select       Home   Reset page"),X+36,Y+624,Faint);
    Label(FString::Printf(TEXT("%d / %d"),Deck.Row+1,Count),X+780,Y+624,White,1);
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
    const auto Bounds = Deck.BarBounds(1920,1080,Shown.Num());
    TestEqual(TEXT("Compact second tile still uses the fifth slot"),
        Deck.HitSlot(Shown, Bounds.Min + FVector2D(DeckUI::Pitch + 8, 8), 1920, 1080), 4);
    Deck.Hidden[D::Bar] = true;
    TestTrue(TEXT("Hidden bar retains keyboard actions"), Deck.VisibleSlots(Combat.View, 0, 0, true) == Shown);
    Deck.bOpen = true;
    TestFalse(TEXT("Cockpit leaves quickslot keys visible"),
        DeckUI::Panel(1920,1080,false).Intersect(Deck.BarBounds(1920,1080,10)));
    Deck.Offset[D::Bar] = FVector2D(0,-360);
    TestFalse(TEXT("Custom horizontal preview clears the panel"),
        DeckUI::Panel(1920,1080,false).Intersect(Deck.BarBounds(1920,1080,10)));
    Deck.bOpen = false;
    TestEqual(TEXT("Closing restores the in-flight bar"), Deck.BarBounds(1920,1080,10).Min.Y, 496.);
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
    Deck.Save();
    TestFalse(TEXT("Save private cockpit fixture"), Deck.bSaveFailed);
    D Restored;
    Restored.Load(MenuFile);
    TestTrue(TEXT("Restore swapped controls, shortcuts and layout"), !Restored.bReadFailed &&
        Restored.Keys == Deck.Keys && Restored.Slots[9] == D::Repair && Restored.Hidden[D::Bar] &&
        Restored.bVertical && Restored.Offset[D::Bar].Equals(Deck.Offset[D::Bar]));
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
