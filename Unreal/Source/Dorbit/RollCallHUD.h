#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "FlightAutopilot.h"
#include "RollCallGuide.h"

// Use the flight HUD's measured text, lines and bearings in 1080p design pixels.
namespace DorbitFlight::RollCall
{
inline const FLinearColor Tint(.17f, 1.f, .73f);
inline const FLinearColor Paper(.87f, .95f, 1.f);
inline const FLinearColor Dim(.56f, .72f, .81f);

template<class Text, class Paragraph>
void DrawBoard(const State& Data, const Board& Menu, float X, UFont* Regular, UFont* Bold,
    const Text& Label, const Paragraph& Lines)
{
    const int32 Id = Menu.selected;
    const auto& Entry = Jobs[Id];
    const int32 Ending = Data.endings[Id];
    const bool bReady = Data.ready(Id), bTracked = Data.tracked == Id;
    Label(TEXT("ROLL CALL    /    Up and Down to select    /    PgUp to close"), X, 166, Tint, Bold);
    for (int32 I = 0; I < Count; ++I)
    {
        const float Row = 211.f + I * 36.f;
        const auto Color = I == Id ? Tint : Dim;
        Label(FString::Printf(TEXT("%s   %s"), I == Id ? TEXT(">") : TEXT(" "), UTF8_TO_TCHAR(Jobs[I].title)),
            X, Row, Color, Bold);
        Label(UTF8_TO_TCHAR(SectorRoutes::find(I)->name), X + 260, Row, Color, Regular);
        Label(FString::Printf(TEXT("%d / %d    %s%s"), int32(Data.steps[I]), Length[I], UTF8_TO_TCHAR(status(Data, I)),
            Data.ready(I) && Data.tracked == I ? TEXT("  /  tracking") : TEXT("")), X + 480, Row, Color, Regular);
    }
    Label(FString::Printf(TEXT("%s    /    %s"), UTF8_TO_TCHAR(Entry.type), UTF8_TO_TCHAR(Entry.contact)),
        X, 342, Tint, Bold);
    const char* Message = Ending ? Entry.after[Ending - 1] : bReady ? Entry.decision : Entry.brief;
    float Row = Lines(UTF8_TO_TCHAR(Message), X, 382, 730, Paper);
    if (!bReady)
    {
        Row = Lines(UTF8_TO_TCHAR(Entry.task), X, Row + 12, 730, Tint);
        Row = Lines(UTF8_TO_TCHAR(Entry.tip), X, Row + 6, 730, Dim);
    }
    for (int32 Choice = 1; Choice <= 2; ++Choice)
    {
        if (Ending && Ending != Choice) continue;
        const auto Pay = reward(Id, Choice);
        const FString Prefix = Ending ? FString(TEXT("Paid")) : !bReady ? FString(TEXT("At debrief")) :
            FString::Printf(TEXT("%d%s"), Choice, Menu.armed == Choice ? TEXT("  CONFIRM") : TEXT(""));
        Label(FString::Printf(TEXT("%s    %s    /    %u CR and %u RP"), *Prefix,
            UTF8_TO_TCHAR(Entry.choices[Choice - 1]), Pay.credits, Pay.points), X, Row += 32, bReady ? Tint : Dim, Bold);
    }
    if (!Ending)
    {
        Label(bTracked ? TEXT("3    Pause and keep progress") : Data.tracked < 0 ?
            TEXT("3    Track job") : TEXT("3    Switch jobs and keep progress"), X, Row += 46, Paper, Bold);
        if (bReady) Lines(TEXT("Return to Outpost 01 within 120 m at 8 m/s or less, 5 s after a hit. Press the same choice twice to make it permanent."),
            X, Row + 38, 730, Dim);
    }
    const float LogX = X + 800;
    Label(TEXT("RECOVERED TRANSMISSIONS"), LogX, 166, Tint, Bold);
    Row = 211;
    for (int32 I = 0; I < Data.steps[Id]; ++I)
        Row = Lines(UTF8_TO_TCHAR(Entry.log[I]), LogX, Row, 538, Paper) + 14;
    if (!Data.steps[Id]) Lines(TEXT("No recordings yet. Complete a flight step to recover the first message."), LogX, Row, 538, Dim);
    if (Ending)
    {
        const auto End = epilogue(Data);
        Lines(End.empty() ? TEXT("Resolve all three cases to read the last entry.") : UTF8_TO_TCHAR(End.c_str()),
            LogX, Row + 26, 538, Tint);
    }
}

template<class Text, class Paragraph, class Bar>
void DrawGuide(const View& Owner, const Guide& Info, const Ship& Pilot, float X, bool bPlotting,
    double& LastPulse, UFont* Bold, const Text& Label, const Paragraph& Lines, const Bar& Meter)
{
    const int32 Id = Owner.state.tracked, Step = Owner.state.steps[Id];
    const auto& Live = Owner.activity;
    Label(FString::Printf(TEXT("PgUp    /    %s    /    %d of %d"), UTF8_TO_TCHAR(Jobs[Id].title), Step, Length[Id]),
        X, 103, Tint, Bold);
    float Row = Lines(UTF8_TO_TCHAR(Info.objective.c_str()), X, 135, 472, Paper);
    Row = Lines(UTF8_TO_TCHAR(Info.hint.c_str()), X, Row + 4, 472, Dim) + 8;
    if (Info.marker)
    {
        const double Range = FMath::Sqrt((Info.position - Pilot.position()).squared()) * .01;
        Label(FString::Printf(TEXT("%s   %.0f m%s"), UTF8_TO_TCHAR(Info.marker), Range,
            bPlotting ? TEXT("   /   PgDn cancel") : Info.plot && !Pilot.docked ? TEXT("   /   PgDn plot") : TEXT("")),
            X, Row, Tint, Bold);
        Row += 26;
    }
    if (Live.hold) Meter(X, Row, 460, float(Live.hold) / duration(Id, Step), Tint);
    if (Info.pulse > 0.)
    {
        const double Now = FPlatformTime::Seconds();
        if (Now - LastPulse >= Info.pulse) LastPulse = Now;
        Meter(X, Row, 460, float(1. - (Now - LastPulse) / Info.pulse), Tint);
    }
    if (Step) Lines(UTF8_TO_TCHAR(Jobs[Id].log[Step - 1]), X, Row + 26, 472, Tint);
}

template<class Text, class Line, class Arrow>
void DrawSites(const State& Data, const Guide& Info, const Ship& Pilot, APlayerController& PC, float Scale, float W, float H,
    UFont* Bold, const Text& Label, const Line& Stroke, const Arrow& Bearing)
{
    const auto Project = [&](Vector Point, FVector2D& Pixel)
    {
        if (!PC.ProjectWorldLocationToScreen(FVector(Point.x, Point.y, Point.z), Pixel, true)) return false;
        Pixel /= Scale;
        return Pixel.X > 42 && Pixel.X < W - 42 && Pixel.Y > 68 && Pixel.Y < H - 184;
    };
    const auto Mark = [&](Vector Point, const char* Name, float Inset)
    {
        FVector2D At;
        if (!Project(Point, At))
        {
            Bearing(FVector(Point.x, Point.y, Point.z), Tint, Inset);
            return;
        }
        for (int32 Sign : {-1, 1})
        {
            Stroke(At + FVector2D(Sign * 13, -9), At + FVector2D(Sign * 13, 9), Tint, 2.f);
            Stroke(At + FVector2D(Sign * 13, -9), At + FVector2D(Sign * 7, -9), Tint, 2.f);
            Stroke(At + FVector2D(Sign * 13, 9), At + FVector2D(Sign * 7, 9), Tint, 2.f);
        }
        Label(FString::Printf(TEXT("%s   %.0f m"), UTF8_TO_TCHAR(Name),
            FMath::Sqrt((Point - Pilot.position()).squared()) * .01), At.X, At.Y + 28, Tint, Bold, .5f);
    };
    if (Pilot.map == Bells && Data.endings[Bells])
    {
        // A private memorial. The open channel leaves a light for each miner.
        for (int32 I = 0; I < 3; ++I)
        {
            const auto Base = Towers[I] - Vector{0,0,3600};
            FVector2D At;
            if (Project(Base, At))
                Label(Data.endings[Bells] == 1 ? TEXT("Present") : TEXT("Silent"), At.X, At.Y, Dim, Bold, .5f);
            if (I == 2 || Data.endings[Bells] != 1) continue;
            for (int32 J = 1; J <= 11; ++J)
                if (Project(Base + (Towers[I + 1] - Towers[I]) * (J / 12.), At))
                    Stroke(At - FVector2D(0, 4), At + FVector2D(0, 4), Tint, 2.f);
        }
    }
    const int32 Id = Data.tracked;
    if (Id < 0) return;
    if (Info.marker) Mark(Info.position, Info.marker, 54);
    if (Data.destination() != int32(Pilot.map) || Data.ready(Id)) return;
    const int32 Step = Data.steps[Id];
    if (Id == Bells)
    {
        for (int32 I = 0; I < 3; ++I) Mark(Towers[I], Notes[I], 54.f + I * 16.f);
    }
    else if (Id == Run)
    {
        for (int32 I = Step; I < Length[Run]; ++I)
        {
            const auto Normal = ringNormal(I), Axis = FlightPath::perpendicular(Normal);
            const auto Other = FlightPath::cross(Normal, Axis);
            FVector2D Last = FVector2D::ZeroVector;
            bool bVisible = false;
            for (int32 J = 0; J <= 32; ++J)
            {
                const double Angle = J * UE_PI / 16.;
                const auto Radial = Axis * FMath::Cos(Angle) + Other * FMath::Sin(Angle);
                FVector2D At;
                const bool bNext = Project(Rings[I] + Radial * RingRadius, At);
                if (bVisible && bNext) Stroke(Last, At, I == Step ? Tint : Dim, I == Step ? 3.f : 1.f);
                if (bNext) Last = At;
                bVisible = bNext;
            }
        }
    }
}
}
