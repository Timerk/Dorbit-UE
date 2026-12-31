#include "StationPage.h"
#include "InputCoreTypes.h"

namespace Station
{
void servicesControls(LayoutMap M)
{
    M.order(0,{1120,386,330,62});
    M.order(1,{1494,386,352,62});
    M.order(2,{1494,657,352,60});
    M.order(3,{1120,657,330,60});
    M.order(4,{1120,931,330,58});
    M.order(5,{1464,931,382,58});
    const bool Docked=M.index(UI::Kind::Command,7)<0;
    if (!Docked) M.order(6,{338,840,708,58});
    M.order(Docked ? 6 : 7,{338,915,708,75});
}
}

void AFlightHUD::DrawServices(AFlightPilot& P,FStationKit& K)
{
    using namespace DorbitFlight;
    FStationPage D(P,K);
    const auto& V=P.Combat.View;
    const bool Docked=P.Drive.Ship.docked!=0;
    K.Title(TEXT("OUTPOST 01"),TEXT("Berth services"));
    K.Glass({312,225,760,793});
    K.Picture(TEXT("station"),{314,228,756,425});
    K.Section(TEXT("FLIGHT DECK"),338,697,1046);
    K.Text(Docked ? TEXT("Docked") : TEXT("In flight"),338,749,K.Ink,34,0,1,440,true);
    K.Text(K.Number(V.pilotHull)+TEXT(" HP"),1046,749,K.Ready,26,1);
    K.Text(TEXT("Dock or fit within 120 m at 8 m/s or less, 5 s after a hit."),338,800,K.Muted,22);
    if (!Docked) D.action(6,TEXT("Repair hull"),P.Deck.Caption(EKeys::R));
    else K.Text(P.Link ? TEXT("F8    Trade with a pilot") : TEXT("Offline guest"),338,862,K.Muted,22);
    D.action(Docked ? 6 : 7,Docked ? TEXT("Launch") : TEXT("Dock"),TEXT("Enter"),true);

    const double X[]={1094,1470,1094,1470};
    const double Y[]={225,225,494,494};
    const bool Sell=V.sale && V.sale<=ProfileLimit-V.credits;
    const bool Fit=V.lasers<int(ShipCatalog[V.yard.active].lasers) && V.stored;
    const bool Ammo=V.rounds<=int(ProfileLimit-PulseBatch);
    const FString Captions[]={TEXT("Cargo"),TEXT("Tern I"),TEXT("Pulse I"),TEXT("Laser slot")};
    const FString Descriptions[]={K.Credits(V.sale),K.Credits(TernPrice),K.Credits(PulsePrice),K.Number(V.stored)+TEXT(" stored")};
    for (int I=0;I<4;++I)
    {
        const double A=X[I], B=Y[I];
        K.Glass({A,B,I%2 ? 402. : 368.,250});
        K.Text(Captions[I],A+26,B+53,K.Ink,29,0,0,187,true);
        K.Text(Descriptions[I],A+26,B+102,K.Muted,22,0,0,187);
        if (!I)
        {
            int Ore=0;
            for (int J=1;J<8;++J) if (V.hold[J]>V.hold[Ore]) Ore=J;
            K.Ore(Ore,{A+210,B+13,135,135});
        }
        else if (I==2) K.Picture(TEXT("x1"),{A+219,B+21,118,118});
        else K.Gear(0,true,{A+228,B+8,144,144});
    }
    D.action(0,!V.sale ? TEXT("Empty hold") : Sell ? TEXT("Sell all cargo") : TEXT("Wallet full"),TEXT("1"),false,Sell);
    D.action(1,V.credits>=TernPrice ? TEXT("Buy Tern I") : TEXT("Insufficient credits"),TEXT("2"),false,V.credits>=TernPrice);
    D.action(2,Fit ? TEXT("Fit Tern I") : !V.stored ? TEXT("No Tern I stored") : TEXT("All slots full"),TEXT("3"),false,Fit);
    D.action(3,!Ammo ? TEXT("Magazine full") : V.credits<PulsePrice ? TEXT("Insufficient credits") :
        TEXT("Buy 100 rounds"),TEXT("4"),false,Ammo && V.credits>=PulsePrice);
    K.Glass({1094,764,778,254});
    const auto& Offer=Hunts::Offers[1];
    const auto* Run=Hunts::find(V,Offer.species);
    const bool Free=Hunts::count(V)<Hunts::Limit;
    Subject(K,1,1212,846,175);
    K.Text(TEXT("Sentinel hunt"),1333,810,K.Ink,28,0,0,276,true);
    K.Text(FString::Printf(TEXT("%u / %u kills"),Run ? Run->progress : 0u,Run ? Run->required : Offer.required),
        1846,810,K.Muted,22,1);
    K.Text(FString::Printf(TEXT("+%s     +%u RP"),*K.Credits(Run ? Run->reward : Offer.reward),
        Run ? Run->research : Offer.research),1333,860,K.Ready,22);
    D.action(4,Run ? TEXT("Hunt active") : Free ? TEXT("Accept hunt") : TEXT("Hunt board full"),TEXT("5"),false,!Run && Free);
    D.action(5,!Run ? TEXT("No active Sentinel hunt") : Run->ready() ? TEXT("Forfeit reward") : TEXT("Abandon hunt"),
        TEXT("6"),false,Run!=nullptr);
    D.footer(TEXT("7    Shipyard       8    Hunts       9    Gates       0    Engineering       Tab    Armory"));
}
