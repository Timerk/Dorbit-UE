#include "StationPage.h"

namespace Station
{
// The pin, caption and associated module all use the same normalized frame
// as SkylabPreview. Fit the full height and feather the two edges into space.
struct Anchor { double x,y,cx,cy; int side; };
static constexpr Anchor Pins[]={
    {.50,.75,.595,.943,1},{.31,.135,.205,.128,-1},{.32,.69,.205,.685,-1},{.20,.84,.26,.943,1},
    {.33,.275,.205,.275,-1},{.33,.405,.205,.405,-1},{.33,.535,.205,.535,-1},
    {.635,.30,.777,.205,1},{.635,.43,.777,.322,1},{.635,.57,.777,.438,1},
    {.78,.565,.777,.705,1},{.665,.72,.777,.82,1}
};
static constexpr Rect Regions[]={
    {.415,.63,.155,.26},{.23,.07,.53,.14},{.25,.61,.15,.20},{.12,.76,.13,.15},
    {.29,.21,.12,.11},{.29,.34,.12,.11},{.29,.47,.12,.115},
    {.57,.23,.125,.12},{.57,.365,.125,.11},{.57,.49,.125,.12},{.725,.49,.105,.15},{.60,.64,.13,.125}
};
static constexpr Rect Painting{447,277,1290,726};
static Rect caption(int I)
{
    const auto& A=Pins[I];
    return {Painting.x+A.cx*Painting.w+(A.side<0 ? -272. : 0.),Painting.y+A.cy*Painting.h-32,272,64};
}
void foundryControls(LayoutMap M)
{
    const bool Detail=M.state.details;
    for (int I : {1,4,5,6,2,3,0,7,8,9,10,11})
    {
        if (Detail && caption(I).x>=1100) continue;
        M.select(I,caption(I));
        const auto B=Regions[I];
        M.controls.targets[M.controls.count-1].subject={Painting.x+B.x*Painting.w,Painting.y+B.y*Painting.h,
            B.w*Painting.w,B.h*Painting.h};
    }
    if (Detail)
    {
        M.add(CloseModule,{1698,310,134,48});
        M.order(3,{1220,680,612,54});
        M.order(M.state.building ? 4 : 1,{1220,752,612,58});
        M.order(M.state.building ? 2 : 0,{1220,892,612,74});
    }
    M.order(5,{1150,1017,226,48});
    M.order(6,{1386,1017,194,48});
    M.add(Refresh,{1590,1017,139,48});
}
}

void FStationPage::industry(bool WithStation)
{
    const auto& Lab=P.Combat.View.foundry;
    const auto Caps=Lab.capacities();
    K.Text(TEXT("FOUNDRY"),1870,132,K.Ink,35,1,6,420,true);
    for (int I=0;I<8;++I)
    {
        const double X=293.+I*200;
        K.Glass({X,170,195,103});
        K.Ore(I,{X+6,176,44,44});
        K.Text(K.OreName(I),X+52,198,K.OreColor(I),23,0,0,134,true);
        K.Text(K.Number(Lab.stock[I])+TEXT(" / ")+K.Number(Caps[I]),X+11,233,K.Ink,20,0,0,174);
        K.Meter({X+11,254,171,7},Lab.stock[I],Caps[I],K.OreColor(I));
    }
    if (!WithStation) return;
    const auto R=Station::Painting;
    K.Box({264,277,1656,726},K.Hex(0x07121e));
    K.Picture(TEXT("station"),R);
    for (int J=0;J<40;++J)
    {
        const auto Tint=K.Hex(0x07121e,1.-J/40.);
        K.Box({R.x+J*5,R.y,5,R.h},Tint);
        K.Box({R.x+R.w-5-J*5,R.y,5,R.h},Tint);
    }
}

void AFlightHUD::DrawFoundry(AFlightPilot& P,FStationKit& K)
{
    using namespace DorbitFlight;
    using namespace FoundryBalance;
    FStationPage D(P,K);
    const auto& V=P.Combat.View;
    const auto& Lab=V.foundry;
    const auto Caps=Lab.capacities();
    const auto Grid=Lab.power();
    const auto Pick=P.ModuleIndex;
    auto& Fx=P.Console;
    if (Fx.refreshForecast)
    {
        ForecastSource=Lab;
        bForecastReady=Forecast.calculate(Lab);
        Fx.refreshForecast=false;
    }
    D.industry(true);
    const auto R=Station::Painting;
    for (int I=0;I<12;++I)
    {
        const auto B=D.row(I);
        if (!B.w) continue;
        const auto& A=Station::Pins[I];
        const double X=R.x+A.x*R.w, Y=R.y+A.y*R.h, End=B.x+(A.side<0 ? B.w : 0.);
        const auto Ink=Fx.details && Pick==uint32(I) ? K.Amber : K.Hex(0x7291a5,.78f);
        K.Line(X,Y,End-20*A.side,B.y+32,Ink);
        K.Line(End-20*A.side,B.y+32,End,B.y+32,Ink);
        K.Box({X-2,Y-2,5,5},K.Amber);
        K.Plate(B,K.Hex(0x09131a,.96f),Ink,9);
        const int Ore=FoundryForecast::resource(I);
        const bool Plant=I>=CinderCollector && I!=Catalyst;
        K.Text(UTF8_TO_TCHAR(FoundryModuleNames[I]),B.x+14,B.y+18,Plant && I>=EmberRefinery ? K.OreColor(Ore) : K.Ink,22,0,0,243,true);
        K.Text(TEXT("Lv ")+K.Number(Lab.level[I])+TEXT("    ")+K.Number(demand(I,Lab.level[I]))+TEXT(" P"),B.x+14,B.y+45,K.Muted,19);
        bool Blocked=!Grid.admitted[I] || (Plant && Lab.stock[Ore]>=Caps[Ore]);
        if (Plant)
            for (int J=0;J<8;++J)
                if (Lab.stock[J]<FoundryForecast::Recipes[Ore][J] && !(J==Chalksalt && Grid.admitted[Catalyst])) Blocked=true;
        const bool Idle=!Lab.enabled[I] || (I==Transport && !V.shipment.sequence);
        const FString Status=Lab.finish[I] ? TEXT("BUILD ")+D.time(Lab.finish[I]-Lab.lastUtc) :
            !Lab.level[I] ? TEXT("UNBUILT") : Idle ? TEXT("IDLE") : Blocked ? TEXT("BLOCKED") :
            I==Transport ? TEXT("IN FLIGHT") : TEXT("RUNNING");
        K.Text(Status,B.x+B.w-14,B.y+45,Lab.finish[I] ? K.Amber : Idle ? K.Muted : Blocked ? K.Loss : K.Gain,19,1,1.4,140,true);
    }
    if (Fx.details)
    {
        const auto Cost=Lab.cost(Pick);
        const bool Job=Lab.finish[Pick]!=0;
        const uint32 Seconds=Job ? Lab.finish[Pick]-Lab.lastUtc : Cost.seconds;
        const uint32 Price=Job ? Lab.rushCost(Pick) : Cost.credits;
        const uint32 Level=Lab.level[Pick];
        K.Plate({1184,288,684,705},K.Header,K.LineColor);
        K.Text(UTF8_TO_TCHAR(FoundryModuleNames[Pick]),1220,334,K.Amber,36,0,0,450,true);
        K.Button(D.C.find(Station::CloseModule),TEXT("Close"));
        K.Section(Job ? TEXT("CONSTRUCTION") : TEXT("MODULE UPGRADE"),1220,391,1832);
        K.Stat(TEXT("Level"),K.Number(Level)+(Cost.seconds ? TEXT("   >   ")+K.Number(Level+1) : FString()),1220,437,1832);
        const auto Power=[&](uint32 At){ return Pick==Solar ? Levels[At].solarCapacity : demand(Pick,At); };
        K.Stat(Pick==Solar ? TEXT("Power supplied") : TEXT("Power required"),K.Number(Power(Level))+
            (Cost.seconds ? TEXT("   >   ")+K.Number(Power(Level+1)) : FString()),1220,486,1832);
        K.Stat(Job ? TEXT("Remaining") : TEXT("Construction time"),Cost.seconds ? D.time(Seconds) : FString(TEXT("Fixed")),1220,535,1832);
        bool Ore=true;
        if (Job)
        {
            K.Meter({1220,584,612,10},Cost.seconds-Seconds,Cost.seconds,K.Amber);
            K.Text(TEXT("Cancelling forfeits all credits and ore paid."),1220,630,K.Loss,22);
        }
        else if (Cost.seconds)
            for (int I=0;I<3;++I)
            {
                const double X=1220.+I*204;
                K.Ore(I,{X,590,54,54});
                const bool Enough=Lab.stock[I]>=Cost.ore;
                Ore&=Enough;
                K.Text(K.OreName(I),X+60,599,K.OreColor(I),20);
                K.Text(K.Number(Lab.stock[I])+TEXT(" / ")+K.Number(Cost.ore),X+60,627,Enough ? K.Ink : K.Loss,20,0,0,138);
            }
        const bool Fixed=Pick==Basic || !Level;
        D.action(3,Fixed ? TEXT("Power fixed") : Lab.enabled[Pick] ? TEXT("Power off") : TEXT("Power on"),TEXT("4"),false,!Fixed);
        const FString Reason=Job ? TEXT("") : Pick==Transport ? TEXT("Transport has a fixed level") :
            !Cost.seconds ? TEXT("Maximum level") : Pick!=Basic && Level>=Lab.level[Basic] ? TEXT("Upgrade Basic first") :
            !Ore ? TEXT("Collect the missing raw ore") : TEXT("");
        const bool Ready=Reason.IsEmpty() && V.credits>=Price;
        if (Job) D.action(4,TEXT("Cancel upgrade"),TEXT("5"));
        else D.action(1,Reason.IsEmpty() ? (V.credits<Price*2 ? TEXT("Instant needs ") : TEXT("Instant   "))+K.Credits(Price*2) : Reason,
            TEXT("2"),false,Reason.IsEmpty() && V.credits>=Price*2);
        K.Text(!Reason.IsEmpty() ? Reason : Ready ? K.Credits(Price)+TEXT("    /    After   ")+K.Credits(V.credits-Price) :
            TEXT("Need ")+K.Credits(Price-V.credits),1220,854,Ready ? K.Amber : K.Loss,25,0,0,610,true);
        D.action(Job ? 2 : 0,Job ? TEXT("Finish now") : TEXT("Upgrade"),Job ? TEXT("3") : TEXT("1"),true,Ready);
    }
    K.Text(TEXT("POWER  ")+K.Number(Grid.used)+TEXT(" / ")+K.Number(Grid.capacity),296,1041,K.Amber,23,0,1,306,true);
    const int Product=FoundryForecast::resource(Pick);
    K.Text(Fx.now-Fx.refreshed<3. && bForecastReady ?
        K.OreName(Product)+TEXT(" in 24 h    ")+K.Number(Forecast.rows[Product].hourly.back()) :
        TEXT("Ore settles each minute.   Up / Down    Select module"),621,1041,K.Muted,20,0,0,509);
    D.action(5,TEXT("24h forecast"),TEXT("6"));
    D.action(6,TEXT("Robots"),TEXT("7"));
    K.Button(D.C.find(Station::Refresh),TEXT("Refresh"));
}
