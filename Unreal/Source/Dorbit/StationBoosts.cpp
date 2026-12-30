#include "StationPage.h"

namespace Station
{
void boostsControls(LayoutMap M)
{
    for (int I=0;I<4;++I) M.select(I,{312.+392*I,287,381,159});
    M.quantity(0,1456,501);
    for (int I=0;I<4;++I) M.order(6+I,{1555,606.+I*103,281,67});
}
}

void AFlightHUD::DrawBoosts(AFlightPilot& P,FStationKit& K)
{
    using namespace DorbitFlight;
    using namespace FoundryBalance;
    FStationPage D(P,K);
    D.hold();
    const auto& V=P.Combat.View;
    constexpr int Resources[]={Emberglass,Jadesteel,Sunsteel,Violetite};
    const int Ore=Resources[P.BoostIndex];
    const uint32 Amount=P.BoostAmount;
    for (int I=0;I<4;++I)
    {
        const auto B=D.row(I);
        K.Tile(B,I==int(P.BoostIndex));
        K.Ore(Resources[I],{B.x+14,B.y+16,126,126});
        K.Text(K.OreName(Resources[I]),B.x+159,B.y+54,K.OreColor(Resources[I]),29,0,0,206,true);
        K.Text(K.Number(V.hold[Resources[I]])+TEXT(" held"),B.x+159,B.y+103,K.Ink,23);
    }
    K.Glass({312,468,555,552});
    K.Section(TEXT("RESOURCE BOOST"),340,508,834);
    K.Ore(Ore,{427,542,316,316});
    K.Text(K.OreName(Ore),587,881,K.OreColor(Ore),37,.5,0,480,true);
    const bool Enough=Amount<=V.hold[Ore];
    K.Text(Enough ? TEXT("After applying   ")+K.Number(V.hold[Ore]-Amount)+TEXT(" in hold") :
        TEXT("Need ")+K.Number(Amount-V.hold[Ore])+TEXT(" more"),587,943,Enough ? K.Gain : K.Loss,24,.5);
    K.Glass({890,468,982,552});
    K.Section(TEXT("BOOST RESERVES"),924,523,1234);
    D.quantity(0,Amount);
    const TCHAR* Groups[]={TEXT("Lasers"),TEXT("Rockets"),TEXT("Shields"),TEXT("Engines")};
    const TCHAR* Icons[]={TEXT("damage"),TEXT("hunter"),TEXT("shield"),TEXT("speed")};
    bool Primary=true;
    for (int I=0;I<4;++I)
    {
        const auto& Current=V.boosts.groups[I];
        const uint32 Percent=boostPercent(I,Ore);
        const bool Replace=Current.remaining && Current.resource!=uint32(Ore);
        const uint64 Total=(Replace ? 0 : Current.remaining)+uint64(Amount)*boostUnits(I);
        const auto Duration=[&](uint64 N){ return I<2 ? K.Number(N)+TEXT(" shots") : D.time(int(N)); };
        const auto B=D.order(6+I);
        K.Box({924,B.y-20,913,1},K.LineColor);
        K.Image(Icons[I],{924,B.y+15,35,35},K.Muted);
        K.Text(Groups[I],978,B.y+18,K.Ink,24,0,0,229,true);
        K.Text(Current.remaining ? K.OreName(Current.resource)+TEXT("   +")+K.Number(boostPercent(I,Current.resource))+TEXT("%   ")+
            Duration(Current.remaining) : FString(TEXT("No reserve")),978,B.y+51,K.Muted,19,0,0,295);
        const FString Reason=!Percent ? TEXT("Incompatible ore") : Total>ProfileLimit ? TEXT("Reserve limit reached") :
            !Enough ? TEXT("Not enough ore") : TEXT("");
        K.Text(Reason.IsEmpty() ? TEXT("+")+K.Number(Percent)+TEXT("%    ")+Duration(Total) : Reason,1524,B.y+20,
            Reason.IsEmpty() ? K.Gain : K.Muted,22,1,0,246,true);
        if (Percent && Replace) K.Text(TEXT("Replaces current reserve"),1524,B.y+52,K.Loss,19,1,0,240);
        D.action(6+I,Replace ? TEXT("Replace") : TEXT("Apply"),K.Number(I+1),Primary && Percent,Reason.IsEmpty());
        if (Percent) Primary=false;
    }
    D.footer(TEXT("Shift + number    Replace reserve       Timers run while online, including at the station."));
}
