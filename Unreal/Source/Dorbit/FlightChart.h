#pragma once

#include "CoreMinimal.h"
#include "FlightTracking.h"
#include "FlightDeck.h"
#include "Engine/Texture2D.h"
#include "UObject/StrongObjectPtr.h"

struct FChartPin
{
    DorbitFlight::Navigation::Key Key;
    FVector Point = FVector::ZeroVector;
    FString Label;
    bool bManual = false;
    bool bStation = false;
    double Range = 2000.;
    bool bMoving = false;
};

struct FFlightChart
{
    using FKeyId = DorbitFlight::Navigation::Key;
    static constexpr int32 Dynamic = 10003;
    static constexpr int32 Ranges[] = {250, 500, 1000, 2400, 8000};
    static constexpr int32 Rows = 15;
    TStrongObjectPtr<UTexture2D> Plates[8];
    bool bOpen = false, bNetwork = false, bRevealed = false, bRelease = false, bChord = false;
    bool bPressed = false, bRotating = false, bJournal = false;
    int32 Ledger = 0, Record = 4;
    int32 RangeIndex = 1;
    double Yaw = 0., Tilt = 0., Zoom = 1., FrameZoom = 1.;
    FVector FrameCentre = FVector::ZeroVector;
    FVector2D Pan = FVector2D::ZeroVector, Anchor = FVector2D::ZeroVector;
    FVector2D Hover = FVector2D::ZeroVector;
    FBox2D Radar(const FFlightDeck& Deck, double Width, double Height) const
    {
        const FVector2D Size(352., 256.);
        const auto Corner = Deck.Position(FFlightDeck::Radar, {Width - 382., 34.}, Size, Width, Height);
        return {Corner, Corner + Size};
    }

    FChartPin Selection{};
    FKeyId Focus, Pressed;
    TArray<FChartPin> Pins;
    // Hit the exact marker or row the pilot saw, even if the contact roster changes.
    struct FHit { FBox2D Box; FKeyId Key; };
    struct FStem { FVector2D Foot, Tip; FKeyId Key; };
    TArray<FStem> Stems;
    TArray<FHit> Hits;
    FKeyId Hit(const FVector2D& Mouse) const
    {
        for (const auto& Item : Hits)
            if (Item.Box.IsInside(Mouse)) return Item.Key;
        for (const auto& Item : Stems)
        {
            const auto Axis = Item.Tip - Item.Foot;
            const double T = FVector2D::DotProduct(Mouse - Item.Foot, Axis) / FMath::Max(1., Axis.SizeSquared());
            if (FVector2D::Distance(Mouse, Item.Foot + Axis * FMath::Clamp(T, 0., 1.)) <= 5.) return Item.Key;
        }
        return {};
    }
    int32 Index(FKeyId Id) const
    {
        return Pins.IndexOfByPredicate([&](const FChartPin& Pin) { return Pin.Key == Id; });
    }
    void Close()
    {
        bOpen = bPressed = bRotating = bNetwork = bJournal = false;
        Hits.Reset();
        Stems.Reset();
    }
    void Reset() { *this = {}; }
};
