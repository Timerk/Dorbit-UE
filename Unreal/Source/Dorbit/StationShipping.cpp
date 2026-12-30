#include "StationPage.h"

namespace Station
{
void shippingControls(LayoutMap M)
{
    for (int I=0;I<8;++I) M.select(I,{1103,411.+I*54,723,51});
    M.quantity(0,1448,873);
    M.order(6,{1495,937,331,68});
    M.order(7,{1103,937,300,68});
    M.order(8,{661,460,341,64});
}

}

void AFlightHUD::DrawShipping(AFlightPilot& P,FStationKit& K)
{
    using namespace DorbitFlight;
    FStationPage D(P,K);
    D.industry(true);
    const auto& V=P.Combat.View;
    const auto& Lab=V.foundry;
    const auto& Job=V.shipment;
    const bool Transit=Job.sequence!=0;
    const bool Powered=Lab.power().admitted[FoundryBalance::Transport];
    const uint32 Used=uint32(cargoUnits(P.Manifest));
    const auto Limit=shipHold(V);
    const auto Free=Limit-FMath::Min(Limit,uint32(V.cargo));
    const bool Paid=V.credits>=Shipment::Fee;
    const int Ore=P.ResourceIndex;
    K.Plate({1064,289,800,730},K.Header,K.LineColor);
    K.Text(TEXT("Delivery manifest"),1103,330,K.Ink,34,0,0,368,true);
    K.Text(K.Number(Used)+TEXT(" / ")+K.Number(Free)+TEXT(" free units"),1826,330,K.Ink,24,1,0,328);
    K.Meter({1103,357,723,6},Used,Free,K.Amber);
    const TCHAR* Head[]={TEXT("Stock"),TEXT("Send"),TEXT("In transit"),TEXT("In hold")};
    for (int I=0;I<4;++I) K.Text(Head[I],1426.+I*128,388,K.Muted,20,1);
    bool Enough=true;
    for (int I=0;I<8;++I)
    {
        const auto B=D.row(I);
        K.Tile(B,Ore==I);
        K.Ore(I,{B.x+7,B.y+4,42,42});
        K.Text(K.OreName(I),B.x+57,B.y+25,K.OreColor(I),22,0,0,138,true);
        const uint32 Values[]={Lab.stock[I],P.Manifest[I],Job.manifest[I],V.hold[I]};
        Enough&=P.Manifest[I]<=Lab.stock[I];
        for (int J=0;J<4;++J)
            K.Text(K.Number(Values[J]),1426.+J*128,B.y+25,J==1 ? P.Manifest[I]>Lab.stock[I] ? K.Loss : K.Amber :
                Values[J] ? K.Ink : K.Muted,22,1,0,117,J==1);
    }
    D.quantity(0,P.Manifest[Ore],K.OreName(Ore));
    K.Line(705,545,705,884,K.Muted);
    K.Box({701,881,8,8},K.Amber);
    K.Plate({316,301,713,244},K.Header,K.LineColor);
    K.Section(Transit ? TEXT("IN TRANSIT") : TEXT("TRANSPORT"),342,338,1000);
    K.Text(TEXT("Foundry    >    ")+FString(UTF8_TO_TCHAR(ShipCatalog[Transit ? V.yard.recipient : V.yard.active].name)),
        341,382,K.Ink,32,0,0,407,true);
    K.Text(V.premium ? TEXT("Premium") : Powered ? TEXT("Online") : TEXT("No power"),997,383,Powered ? K.Gain : K.Loss,21,1);
    const FString Eta=Transit ? TEXT("Arrival in ")+D.time(Job.arrival-Lab.lastUtc) :
        Used ? TEXT("Travel time   ")+D.time(Shipment::duration(Used,V.premium!=0)) : TEXT("Select ore and set a quantity");
    K.Text(Eta,341,424,K.Muted,22,0,0,650);
    K.Text(Transit ? K.Credits(Shipment::Fee) : TEXT("No active delivery"),341,490,Transit ? K.Amber : K.Muted,23);
    D.action(8,Transit && !Paid ? TEXT("Insufficient credits") : TEXT("Finish delivery"),TEXT("Shift 3"),false,Transit && Paid);
    const FString Reason=Transit ? TEXT("Delivery in progress") : !Powered ? TEXT("Power Transport first") :
        !Free ? TEXT("Cargo hold full") : !Used ? TEXT("Add ore to send") : !Enough ? TEXT("Insufficient stock") :
        Used>Free ? TEXT("Not enough space") : TEXT("");
    K.Text(Reason.IsEmpty() ? TEXT("Standard delivery is free") : Reason,1826,857,Reason.IsEmpty() ? K.Gain : K.Loss,20,1,0,716);
    D.action(7,(Paid ? TEXT("Express    ") : TEXT("Need    "))+K.Credits(Shipment::Fee),TEXT("Shift 2"),false,Reason.IsEmpty() && Paid);
    D.action(6,TEXT("Send"),TEXT("1"),true,Reason.IsEmpty());
    D.footer(TEXT("Up / Down    Resource       Left / Right    Amount       Shift    10       Home    Clear all       End    Fill"));
}
