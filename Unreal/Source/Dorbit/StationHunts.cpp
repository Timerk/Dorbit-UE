#include "StationPage.h"

namespace Station
{
void huntsControls(LayoutMap M)
{
    for (int I=0;I<DorbitFlight::Hunts::Count;++I)
        M.select(I,{312.+363*(I/6),225.+111*(I%6),353,102});
    M.order(0,{312,914,716,82});
    M.order(1,{1484,246,364,68});
    M.order(2,{1080,931,768,60});
}
}

void AFlightHUD::DrawHunts(AFlightPilot& P,FStationKit& K)
{
    namespace H=DorbitFlight::Hunts;
    FStationPage D(P,K);
    const auto& V=P.Combat.View;
    const int Active=H::count(V), Id=P.HuntBoard.selected;
    K.Title(TEXT("OPERATIONS"),TEXT("Hunts"));
    K.Text(FString::Printf(TEXT("%d / %d ACTIVE     +     %s RP"),Active,H::Limit,*K.Number(V.points)),
        1872,181,K.Muted,22,1,2);
    for (int I=0;I<H::Count;++I)
    {
        const auto R=D.row(I);
        const auto& O=H::Offers[I];
        const auto* Run=H::find(V,O.species);
        K.Tile(R,Id==I);
        Subject(K,I,R.x+59,R.y+51,112);
        K.Text(UTF8_TO_TCHAR(O.target().model),R.x+116,R.y+30,Id==I ? K.Amber : K.Ink,26,0,0,148,true);
        K.Text(TEXT("M")+K.Number(DorbitFlight::Expedition::index(O.map)+1),R.x+332,R.y+30,K.Muted,19,1);
        K.Text(K.Credits(Run ? Run->reward : O.reward),R.x+116,R.y+67,K.Muted,21);
        K.Text(Run ? FString::Printf(TEXT("%u / %u"),Run->progress,Run->required) :
            K.Number(O.required)+(O.required==1 ? TEXT(" kill") : TEXT(" kills")),R.x+332,R.y+67,Run ? K.Ready : K.Muted,20,1);
        if (Run) K.Meter({R.x+116,R.y+86,216,3},Run->progress,Run->required,K.Ready);
    }
    D.action(0,Active ? TEXT("Next active hunt") : TEXT("No active hunts"),TEXT("Right"),false,Active>0);
    const auto& O=H::Offers[Id];
    const auto& T=O.target();
    const auto* Run=H::find(V,O.species);
    const bool Waiting=Run && Run->ready(), Free=Active<H::Limit;
    K.Glass({1054,225,818,793});
    K.Text(FString(UTF8_TO_TCHAR(T.model)).ToUpper(),1080,267,K.Ink,39,0,4,386,true);
    K.Text(UTF8_TO_TCHAR(DorbitFlight::SectorRoutes::find(O.map)->name),1080,307,K.Ready,23);
    D.action(1,Waiting ? TEXT("Payment pending") : Run ? TEXT("Hunt active") :
        Free ? TEXT("Accept hunt") : TEXT("Board full"),TEXT("5"),true,!Run && Free);
    Subject(K,Id,1464,495,432);
    K.Section(TEXT("TARGET PROFILE"),1080,681,1848);
    K.Stat(TEXT("Damage per shot"),K.Number(T.damage),1080,721,1430);
    K.Stat(TEXT("Range"),K.Number(T.range*.01)+TEXT(" m"),1080,765,1430);
    K.Stat(TEXT("Shared bounty"),K.Credits(T.reward),1080,809,1430);
    const int Done=Run ? Run->progress : 0, Need=Run ? Run->required : O.required;
    K.Stat(TEXT("Kills"),K.Number(Done)+TEXT(" / ")+K.Number(Need),1480,721,1848);
    K.Stat(TEXT("Contract"),K.Credits(Run ? Run->reward : O.reward),1480,765,1848,K.Ready);
    K.Stat(TEXT("Research"),K.Number(Run ? Run->research : O.research)+TEXT(" RP"),1480,809,1848,K.Ready);
    K.Meter({1080,850,768,6},Done,Need,K.Ready);
    K.Text(Waiting ? TEXT("Free space in your wallet to collect. Abandoning forfeits this reward.") :
        !Run && !Free ? TEXT("Finish or abandon an active hunt to free a slot.") :
        TEXT("Damage the target to earn full credit. Rewards pay automatically."),
        1080,894,K.Muted,22,0,0,768);
    D.action(2,Waiting ? TEXT("Forfeit reward") : Run ? TEXT("Abandon and lose progress") :
        TEXT("No contract to abandon"),TEXT("6"),false,Run!=nullptr);
    D.footer(TEXT("Up / Down    Select target          Right    Next active hunt          Tab    Services"));
}
