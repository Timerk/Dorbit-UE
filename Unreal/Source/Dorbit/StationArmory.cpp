#include "StationPage.h"

namespace Station
{
void armoryControls(LayoutMap M)
{
    for (int I=0;I<12;++I) M.add(Pick+I,{337.+204*(I%4),284.+175*(I/4),194,164});
    for (int I=0;I<3;++I) M.order(6+I,{337.+272*I,813,262,48});
    for (int I=0;I<3;++I) M.order(14+I,{337.+272*I,938,262,56});
    const int I=M.state.item;
    const bool Rack=I>=8 && I<10;
    if (!Rack) M.quantity(0,1456,772);
    M.order(I<4 ? 9 : I<8 ? 10 : Rack ? 12+I-8 : 11,{1208,914,628,78});
}
}

void AFlightHUD::DrawArmory(AFlightPilot& P,FStationKit& K)
{
    using namespace DorbitFlight;
    FStationPage D(P,K);
    const auto& V=P.Combat.View;
    ShipStock Stock;
    Stock.load(ownerProfile(V));
    const TCHAR* Art[]={TEXT("x1"),TEXT("x2"),TEXT("x3"),TEXT("x4"),
        TEXT("r-310"),TEXT("plt-2026"),TEXT("plt-2021"),TEXT("plt-3030"),
        TEXT("hst-1"),TEXT("hst-2"),TEXT("eco-10"),TEXT("hstrm-01")};
    const TCHAR* Names[]={TEXT("Pulse I"),TEXT("Pulse II"),TEXT("Pulse III"),TEXT("Pulse IV"),
        TEXT("Kite I"),TEXT("Kite II"),TEXT("Kite III"),TEXT("Kite IV"),
        TEXT("Rook I"),TEXT("Rook II"),TEXT("Rook S"),TEXT("Rook H")};
    const auto Rocket=[](int I) { return I<8 ? I-4 : I-6; };
    const auto Price=[&](int I)->uint32
    {
        if (I<4) return I==3 ? 0u : I ? Armory::BatchPrices[I-1] : PulsePrice;
        if (I==8 || I==9) return Armory::RackPrices[I-8];
        return RocketCatalog[Rocket(I)].price;
    };
    const auto Held=[&](int I)->uint32
    {
        if (I<4) return I ? V.pulse[I-1] : uint32(V.rounds);
        if (I==8 || I==9) return V.racks[I-8];
        return V.rockets[Rocket(I)];
    };
    const int J=P.Console.ammo;
    const bool Rack=J==8 || J==9;
    K.Title(TEXT("SHIP"),TEXT("ARMORY"));
    K.Glass({312,225,850,795});
    K.Section(TEXT("AMMUNITION & LAUNCHERS"),337,254,835);
    K.Text(TEXT("Ammunition priced per 100"),1140,254,K.Muted,20,1);
    for (int I=0;I<12;++I)
    {
        const auto B=D.C.find(Station::Pick+I);
        K.Tile(B,I==J);
        K.Text(Names[I],B.x+13,B.y+22,K.Ink,23,0,0,113,true);
        if (I==8 || I==9) K.Text(TEXT("Rack"),B.x+179,B.y+22,K.Muted,19,1);
        K.Picture(Art[I],{B.x+47,B.y+34,99,99});
        K.Text(I==3 ? FString(TEXT("Reward only")) : K.Credits(Price(I)),B.x+13,B.y+146,
            Price(I)>V.credits || I==3 ? K.Muted : K.Amber,20);
    }
    D.action(6,Names[P.Pulse],TEXT("T"));
    D.action(7,Names[P.Kite+4],TEXT("K"));
    D.action(8,Names[P.Rook+6],TEXT("O"));
    const bool Fitted=V.capacity!=0;
    K.Section(TEXT("LAUNCHER"),337,901,568);
    K.Text(Fitted ? FString(Names[V.capacity==3 ? 8 : 9])+TEXT(" fitted   /   ")+K.Number(V.loaded)+TEXT(" loaded   /   Store before fitting") :
        FString(TEXT("Empty slot   /   Fit a stored launcher")),1137,901,K.Ink,21,1);
    for (int I=0;I<2;++I)
        D.action(14+I,FString(I ? TEXT("Fit II") : TEXT("Fit I"))+TEXT("   /   ")+K.Number(Stock.racks[I])+TEXT(" stored"),K.Number(I+6),false,!Fitted && Stock.racks[I]);
    D.action(16,Fitted ? TEXT("Store rack") : TEXT("No rack fitted"),TEXT("8"),false,Fitted);
    K.Glass({1178,225,694,795});
    K.Section(J<4 ? TEXT("LASER AMMUNITION") : J<8 ? TEXT("ROCKET") :
        Rack ? TEXT("LAUNCHER") : TEXT("LAUNCHER AMMUNITION"),1208,254,1836);
    K.Picture(Art[J],{1338,271,365,365});
    K.Text(Names[J],1523,659,K.Ink,39,.5,1,490,true);
    FString Stats;
    if (J<4) Stats=TEXT("Laser damage   x")+K.Number(J+1);
    else if (Rack) Stats=K.Number(J==8 ? 3 : 5)+TEXT(" rounds   /   ")+K.Number(Stock.racks[J-8])+TEXT(" stored");
    else
    {
        const auto& R=RocketCatalog[Rocket(J)];
        Stats=K.Number(R.damage)+TEXT(" damage   /   ")+K.Number(R.range/100)+TEXT(" m   /   ")+K.Number(R.accuracy*100)+TEXT("% accuracy");
        if (J>=10) Stats+=TEXT("   /   ")+K.Number(Held(J)-(int(V.launcherType)==Rocket(J) ? V.loaded : 0))+TEXT(" free");
    }
    K.Text(Stats,1523,705,K.Muted,21,.5,0,622);
    K.Box({1208,741,628,1},K.LineColor);
    if (!Rack) D.quantity(0,P.Batches,TEXT("Batches"),100);
    else K.Stat(TEXT("Single launcher"),Held(J) ? TEXT("Shift + number to buy another") : TEXT("1 rack"),1208,793,1836);
    const uint64 Total=uint64(Price(J))*(Rack ? 1 : P.Batches);
    const FString Reason=J==3 ? TEXT("Reward only") : Total>V.credits ? K.Credits(Total-V.credits)+TEXT(" short") :
        !Rack && Held(J)>ProfileLimit-P.Batches*PulseBatch ? TEXT("Ammunition limit") : FString();
    K.Stat(K.Number(Held(J))+TEXT(" owned"),Reason.IsEmpty() ? TEXT("After   ")+K.Credits(V.credits-Total) : Reason,
        1208,864,1836,Reason.IsEmpty() ? K.Ink : K.Loss);
    const int Order=J<4 ? 9 : J<8 ? 10 : Rack ? 12+J-8 : 11;
    D.action(Order,J==3 ? FString(TEXT("Unavailable")) : TEXT("Buy ")+(Rack ? FString(TEXT("rack")) : K.Number(P.Batches*PulseBatch))+
        TEXT("   /   ")+K.Credits(Total),K.Number(Order-8),true,Reason.IsEmpty());
    D.footer(TEXT("Arrows    Batches      Home / End    Reset / Maximum      T / K / O    Cycle ammunition      U    Unload"));
}
