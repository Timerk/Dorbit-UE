#include "StationPage.h"

void Station::robotControls(LayoutMap M)
{
    for (int I=0;I<3;++I) M.add(Pick+I,{337,413.+I*107,356,90});
    M.order(0,{337,764,171,48});
    M.order(1,{522,764,171,48});
    M.quantity(2,1431,693);
    M.order(8,{1187,895,302,70});
    M.order(9,{1508,895,302,70});
    M.order(10,{1476,1023,220,48});
}

void AFlightHUD::DrawRobots(AFlightPilot& P,FStationKit& K)
{
    using namespace DorbitFlight;
    using Bots=CollectorRobots;
    FStationPage D(P,K);
    D.industry(true);
    const auto& V=P.Combat.View;
    const auto& Lab=V.foundry;
    const auto Rates=Lab.rates();
    const int Selected=P.CollectorIndex;
    const auto& Fleet=Lab.robots[Selected];
    for (int I=0;I<3;++I)
    {
        const auto B=D.C.find(Station::Pick+I);
        const auto& Group=Lab.robots[I];
        K.Line(B.x+B.w,B.y+45,872,477+I*94,Selected==I ? K.Amber : K.Muted);
        K.Box({869,474.+I*94,6,6},K.Amber);
        K.Tile(B,I==Selected);
        K.Ore(I,{B.x+10,B.y+14,60,60});
        K.Text(K.OreName(I)+TEXT(" Collector"),B.x+82,B.y+27,K.OreColor(I),25,0,0,267,true);
        K.Text(K.Number(Group.count)+TEXT(" / 12 active     +")+K.Number(Group.bonusPercent())+TEXT("%"),B.x+82,B.y+61,K.Ink,21);
    }
    D.action(0,TEXT("Previous"));
    D.action(1,TEXT("Next"));
    K.Plate({1156,293,688,698},K.Hex(0x0c1217,.98f),K.LineColor);
    K.Text(K.OreName(Selected)+TEXT(" Collector"),1187,337,K.Ink,37,0,0,432,true);
    K.Text(K.Number(Rates[FoundryBalance::CinderCollector+Selected]/10.)+TEXT(" / h"),1810,337,K.Amber,27,1,0,176,true);
    K.Section(TEXT("PRODUCTIVITY"),1187,389,1490);
    K.Text(K.Number(Fleet.count)+TEXT(" / 12 active     +")+K.Number(Fleet.bonusPercent())+TEXT("%"),1810,389,K.Gain,23,1);
    for (int I=0;I<12;++I)
        K.Box({1187.+I*52,415,48,7},I<Fleet.count ? K.Gain : K.LineColor);
    K.Text(Fleet.count ? TEXT("Next expiry    ")+D.time(Fleet.expires(0)-Lab.lastUtc) :
        FString(TEXT("No robots active. Buy a batch to raise output.")),1187,449,K.Muted,21);
    D.quantity(2,P.RobotCount,TEXT("Quantity"),100,TEXT("12"));
    K.Text(TEXT("48 hours per robot. Advanced robots leave the queue first."),1187,765,K.Muted,21,0,0,617);
    for (int I=0;I<2;++I)
    {
        const auto B=D.order(8+I);
        const auto X=B.x+B.w*.5;
        K.Plate({B.x,477,B.w,199},K.Field,K.LineColor);
        K.Picture(I ? TEXT("robot-advanced") : TEXT("robot-standard"),{X-76,483,152,152});
        K.Text(I ? TEXT("Advanced   +4%") : TEXT("Standard   +1%"),X,650,K.Ink,23,.5,0,275,true);
        const uint64 Price=uint64(P.RobotCount)*(I ? Bots::AdvancedPrice : Bots::CreditPrice);
        const uint32 Queue=I ? Fleet.advanced : Fleet.credit;
        const FString Reason=!Lab.level[FoundryBalance::CinderCollector+Selected] ? TEXT("Build the collector first") :
            Queue>Bots::QueueLimit-P.RobotCount ? TEXT("Queue full") : Price>V.credits ? TEXT("Need ")+K.Credits(Price-V.credits) : FString();
        K.Text(K.Number(Queue)+TEXT(" queued"),X,810,K.Muted,21,.5);
        K.Text(Reason.IsEmpty() ? K.Credits(Price) : Reason,X,853,Reason.IsEmpty() ? K.Amber : K.Loss,26,.5,0,B.w,true);
        D.action(8+I,I ? TEXT("Advanced") : TEXT("Standard"),I ? TEXT("2") : TEXT("1"),I==1,Reason.IsEmpty());
    }
    K.Text(TEXT("Up / Down    Collector       Left / Right    Quantity       Shift    100       Home    1       End    12"),312,1049,K.Muted,20);
    D.action(10,TEXT("Station"),TEXT("7"));
}
