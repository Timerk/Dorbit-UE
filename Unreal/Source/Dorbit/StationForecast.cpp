#include "StationPage.h"

namespace Station
{
void forecastControls(LayoutMap M)
{
    for (int I=0;I<8;++I) M.add(Pick+I,{310,329.+81*I,427,74});
    for (int I=0;I<=24;++I) M.add(Hour+I,{866.+39*I,452,39,242});
    M.order(0,{309,986,204,39});
    M.order(1,{528,986,207,39});
    M.order(2,{1387,334,207,45});
    M.order(3,{1602,334,232,45});
    M.order(4,{1472,1028,235,44});
}
}

void AFlightHUD::DrawForecast(AFlightPilot& P,FStationKit& K)
{
    using namespace DorbitFlight;
    FStationPage D(P,K);
    D.industry(false);
    const auto& Lab=P.Combat.View.foundry;
    if (!bForecastReady || FMemory::Memcmp(&Lab,&ForecastSource,sizeof(Lab)))
    {
        ForecastSource=Lab;
        bForecastReady=Forecast.calculate(Lab);
    }
    const int Ore=P.ForecastOre, Hour=P.ForecastHour;
    K.Section(TEXT("NEXT 24 HOURS"),310,302,738);
    K.Glass({760,287,1112,729});
    const auto Plot=[&](int I,double X,double Y,double W,double H,bool Detail)
    {
        const auto& Values=Forecast.rows[I].hourly;
        const uint32 Peak=FMath::Max(1u,*std::max_element(Values.begin(),Values.end()));
        const uint32 Limit=Forecast.finalCapacity[I];
        uint32 Unit=1;
        while (Peak>40*Unit) Unit*=10;
        const uint32 Step=Peak<=4*Unit ? Unit : Peak<=8*Unit ? 2*Unit :
            Peak<=10*Unit && Unit>=10 ? 5*Unit/2 : Peak<=20*Unit ? 5*Unit : 10*Unit;
        const double Axis=Peak==Limit ? double(Limit) : 4.*Step;
        const auto Tint=K.OreColor(I);
        const auto Height=[&](int T){ return Y+H-H*Values[T]/Axis; };
        if (Detail)
        {
            // Violetite starts at 25 units. Divide such capacities into
            // fifths so the scale never suggests fractional ore.
            const int Intervals=Peak==Limit && Limit%4 ? 5 : 4;
            for (int J=0;J<=Intervals;++J)
            {
                const double Top=Y+H*J/Intervals;
                K.Line(X,Top,X+W,Top,K.LineColor);
                K.Text(K.Number(Axis*(Intervals-J)/Intervals),X-17,Top,K.Muted,19,1,0,85);
            }
            for (int J=0;J<=24;J+=4)
            {
                const double At=X+W*J/24.;
                K.Line(At,Y,At,Y+H,K.LineColor);
                K.Text(J ? TEXT("+")+K.Number(J)+TEXT("h") : FString(TEXT("Now")),At,Y+H+24,K.Muted,19,.5);
            }
        }
        for (int J=0;J<=24;++J)
        {
            const double At=X+W*J/24.;
            if (Detail) K.Box({At-10,Height(J),20,Y+H-Height(J)},Tint.CopyWithNewOpacity(.1f));
            if (J) K.Line(At-W/24.,Height(J-1),At,Height(J),Tint,Detail ? 3. : 2.);
            if (Detail && J==Hour)
            {
                K.Line(At,Y,At,Y+H,K.Amber,2);
                K.Box({At-6,Height(J)-6,12,12},K.Amber);
            }
        }
    };
    bool Producing=false;
    for (int I=0;I<8;++I)
    {
        const auto B=D.C.find(Station::Pick+I);
        const auto& Row=Forecast.rows[I];
        Producing|=Row.made!=0;
        K.Tile(B,I==Ore);
        K.Ore(I,{B.x+9,B.y+8,58,58});
        K.Text(K.OreName(I),B.x+79,B.y+22,K.OreColor(I),23,0,0,148,true);
        K.Text(K.Number(Row.hourly[0])+TEXT("   >   ")+K.Number(Row.hourly.back()),B.x+79,B.y+51,K.Muted,20,0,0,200);
        Plot(I,B.x+291,B.y+17,113,36,false);
    }
    D.action(0,TEXT("Previous ore"));
    D.action(1,TEXT("Next ore"));
    D.action(2,TEXT("Previous hour"));
    D.action(3,TEXT("Next hour"));
    D.action(4,TEXT("Station"),TEXT("6"));
    const auto& Row=Forecast.rows[Ore];
    K.Ore(Ore,{786,303,95,95});
    K.Text(K.OreName(Ore),894,328,K.Ink,38,0,0,414,true);
    K.Text(TEXT("+")+K.Number(Hour)+TEXT("h     ")+K.Number(Row.hourly[Hour])+TEXT(" in storage"),895,371,K.OreColor(Ore),24);
    if (bForecastReady && Producing) Plot(Ore,885,456,936,225,true);
    else
    {
        K.Ore(Ore,{1264,445,132,132});
        K.Text(TEXT("No production forecast"),1330,604,K.Ink,33,.5,0,906,true);
        K.Text(TEXT("Turn on collectors and check available power and storage."),1330,649,K.Muted,23,.5);
    }
    const TCHAR* Head[]={TEXT("PRODUCED"),TEXT("USED"),TEXT("NET CHANGE"),TEXT("CAPACITY")};
    const int64 Change=int64(Row.hourly.back())-Row.hourly[0];
    const FString Values[]={K.Number(Row.made),K.Number(Row.used),(Change>0 ? TEXT("+") : TEXT(""))+K.Number(Change),K.Number(Forecast.finalCapacity[Ore])};
    for (int I=0;I<4;++I)
    {
        const double X=796.+265*I;
        K.Text(Head[I],X,759,K.Muted,19,0,2);
        K.Text(Values[I],X,794,I==2 && Change ? Change>0 ? K.Gain : K.Loss : K.Ink,29,0,0,245,true);
    }
    K.Text(TEXT("First full   ")+D.time(Row.full)+TEXT("        Below batch   ")+D.time(Row.low)+TEXT("        Empty   ")+D.time(Row.empty),
        796,844,K.Muted,21,0,0,1028);
    TArray<FString> Inputs, Outputs;
    for (int J=0;J<8;++J)
    {
        if (const auto Count=Forecast.Recipes[Ore][J]) Inputs.Add(K.Number(Count)+TEXT(" ")+(J==5 ? FString(TEXT("catalyst")) : K.OreName(J)));
        if (Forecast.Recipes[J][Ore]) Outputs.Add(K.OreName(J));
    }
    FString Recipe=Inputs.Num() ? TEXT("Uses   ")+FString::Join(Inputs,TEXT(" + ")) : FString(TEXT("No ore inputs"));
    if (Outputs.Num()) Recipe+=TEXT("      Feeds   ")+FString::Join(Outputs,TEXT(" and "));
    if (Ore==5 || Ore==6) Recipe+=TEXT("      Catalyst    ")+K.Number(Forecast.virtualUsed)+TEXT(" virtual, ")+K.Number(Forecast.rows[5].used)+TEXT(" stored");
    K.Text(Recipe,796,891,K.Ink,22,0,0,1032);
    K.Section(TEXT("OUTLOOK"),796,931,1830);
    const auto Advice=Forecast.advice(Lab,Ore);
    K.Text(UTF8_TO_TCHAR(Advice.c_str()),796,969,K.Ink,23,0,0,1032,true);
    K.Text(TEXT("Up / Down    Resource       Left / Right    Hour       Select any point on the chart"),311,1056,K.Muted,20);
}
