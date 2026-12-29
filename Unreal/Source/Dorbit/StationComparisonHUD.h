#pragma once

#include "CoreMinimal.h"
#include "StationComparison.h"
#include "StationRules.h"

namespace DorbitFlight::Comparison
{
template<class Text>
void DrawStats(const ShipStats& Before, const ShipStats& After, float X, float Y,
    UFont* Regular, UFont* Bold, const Text& Label)
{
    const FLinearColor White(.87f,.95f,1.f), Muted(.56f,.72f,.81f);
    const FLinearColor Ice(.20f,.81f,.96f), Amber(1.f,.54f,.17f);
    Label(TEXT("Specification"),X,Y,Muted,Bold);
    Label(TEXT("Active"),X+325,Y,White,Bold,1.f);
    Label(TEXT("Preview"),X+480,Y,Ice,Bold,1.f);
    Label(TEXT("Change"),X+630,Y,Muted,Bold,1.f);
    const auto Row = [&](const TCHAR* Name, double A, double B)
    {
        Y += 26;
        const double Delta = B-A;
        const bool bSame = FMath::Abs(Delta) < .005;
        Label(Name,X,Y,White,Regular);
        Label(FString::Printf(TEXT("%.2f"),A),X+325,Y,White,Regular,1.f);
        Label(FString::Printf(TEXT("%.2f"),B),X+480,Y,Ice,Regular,1.f);
        Label(bSame ? FString(TEXT("-")) : FString::Printf(TEXT("%+.2f"),Delta),
            X+630,Y,bSame ? Muted : Delta > 0 ? Ice : Amber,Regular,1.f);
    };
    Row(TEXT("Hull capacity"),Before.hull,After.hull);
    Row(TEXT("Cargo capacity"),Before.hold,After.hold);
    Row(TEXT("Pulse I vs aliens"),Before.damage,After.damage);
    const auto& A = Before.generators;
    const auto& B = After.generators;
    Row(TEXT("Speed (m/s)"),A.speed,B.speed);
    Row(TEXT("Boost (m/s)"),A.boost,B.boost);
    Row(TEXT("Shield"),A.shield,B.shield);
    Row(TEXT("Absorption (%)"),100.*A.absorption,100.*B.absorption);
    Row(TEXT("Recovery /s"),A.regenPerSecond(),B.regenPerSecond());
}

template<class Text>
void DrawProposal(const StationProfile& Inventory, bool bLaser, unsigned Model, unsigned Slot,
    unsigned Quantity, float X, UFont* Regular, UFont* Bold, const Text& Label)
{
    const FLinearColor White(.87f,.95f,1.f), Muted(.56f,.72f,.81f);
    const FLinearColor Ice(.20f,.81f,.96f), Amber(1.f,.54f,.17f);
    const auto Change = propose(Inventory,bLaser,Model,Slot,Quantity);
    const unsigned Id = Engineering::modelId(bLaser,bLaser ? Model+1 : Model);
    const unsigned Grade = Change.grade;
    Label(FString::Printf(TEXT("SLOT %u    /    %s    /    %u owned    /    %u stored"),Slot+1,
        UTF8_TO_TCHAR(Engineering::name(Id)),Change.owned,Change.stored),X,560,Ice,Bold);
    if (Grade)
        Label(FString::Printf(TEXT("Highest stored copy    /    %s +%u"),
            UTF8_TO_TCHAR(Engineering::path(Id,Grade > Engineering::MaxLevel)),Engineering::level(Grade)),
            X,597,White,Regular);
    else Label(Change.stored ? TEXT("Highest stored copy    /    Factory model") :
        TEXT("Factory estimate only. No copy in storage."),X,597,Change.stored ? White : Amber,Regular);
    Label(Change.occupied ? TEXT("Replacement preview. Store the current item before fitting.") :
        Change.stored ? TEXT("Empty slot. Fit uses one stored copy.") : TEXT("Empty slot. Select a stored copy to fit."),
        X,634,Change.occupied ? Amber : White,Regular);
    Label(TEXT("Both columns include active resource boosts and research."),X,671,Muted,Regular);
    Label(TEXT("Buying adds to storage. It never replaces fitted gear."),X,708,Muted,Regular);
    DrawStats(Change.before,Change.after,X+635,560,Regular,Bold,Label);
}
}
