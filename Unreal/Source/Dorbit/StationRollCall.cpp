#include "StationPage.h"

namespace Station
{
void rollcallControls(LayoutMap M)
{
    for (int I=0;I<3;++I) M.select(I,{312,225.+184*I,427,172});
    M.order(0,{781,925,620,69});
    for (int I=0;I<2;++I) M.order(I+1,{781.+315*I,830,305,54});
    M.radio(3,336,880,379);
}
}

void AFlightHUD::DrawRollCall(AFlightPilot& P,FStationKit& K)
{
    namespace R=DorbitFlight::RollCall;
    FStationPage D(P,K);
    const auto& Data=P.Combat.View.jobs.state;
    const auto& Board=P.JobBoard;
    const int Id=Board.selected, Ending=Data.endings[Id];
    const auto& Job=R::Jobs[Id];
    const bool Ready=Data.ready(Id), Tracking=Data.tracked==Id;
    const TCHAR* Faces[]={TEXT("brell"),TEXT("vance"),TEXT("sato")};
    K.Title(TEXT("OPERATIONS"),TEXT("Roll Call"));
    for (int I=0;I<R::Count;++I)
    {
        const auto B=D.row(I);
        K.Tile(B,I==Id);
        K.Picture(Faces[I],{B.x+14,B.y+21,128,128});
        K.Text(UTF8_TO_TCHAR(R::Jobs[I].title),B.x+157,B.y+39,I==Id ? K.Amber : K.Ink,26,0,0,250,true);
        K.Text(UTF8_TO_TCHAR(DorbitFlight::SectorRoutes::find(I)->name),B.x+157,B.y+76,K.Muted,20,0,0,245);
        K.Text(UTF8_TO_TCHAR(R::status(Data,I)),B.x+157,B.y+114,Data.tracked==I ? K.Ready : K.Muted,20);
        K.Text(FString::Printf(TEXT("%d / %d"),int(Data.steps[I]),R::Length[I]),B.x+405,B.y+114,K.Ink,20,1);
        K.Meter({B.x+157,B.y+141,248,4},Data.steps[I],R::Length[I],K.Ready);
    }
    K.Glass({312,777,427,241});
    K.Section(TEXT("RECEIVER"),336,817,715);
    D.radio(3,Ending!=0);
    K.Glass({757,225,668,793});
    K.Picture(Faces[Id],{781,250,242,242});
    K.Text(UTF8_TO_TCHAR(Job.type),1048,284,K.Amber,19,0,3,350);
    K.Text(UTF8_TO_TCHAR(Job.title),1048,335,K.Ink,37,0,0,350,true);
    K.Text(UTF8_TO_TCHAR(Job.contact),1048,391,K.Muted,22,0,0,350);
    K.Text(UTF8_TO_TCHAR(R::status(Data,Id)),1048,452,K.Ready,22);
    const char* Message=Ending ? Job.after[Ending-1] : Ready ? Job.decision : Job.brief;
    double Row=K.Paragraph(UTF8_TO_TCHAR(Message),781,525,620,K.Ink,23);
    if (!Ready)
    {
        Row=K.Paragraph(UTF8_TO_TCHAR(Job.task),781,Row+12,620,K.Ready,21);
        K.Paragraph(UTF8_TO_TCHAR(Job.tip),781,Row+5,620,K.Muted,20);
    }
    else if (!Ending)
        K.Paragraph(TEXT("Return to Outpost 01 within 120 m at 8 m/s or less, 5 s after a hit. Select the same choice twice to make it permanent."),
            781,Row+16,620,K.Muted,21);
    const FString ChoiceLabel=Board.armed ? FString(UTF8_TO_TCHAR(Job.choices[Board.armed-1])).ToUpper() :
        Ending ? TEXT("PAID") : Ready ? TEXT("DECISION") : TEXT("UNLOCKS AFTER THE LAST STEP");
    K.Section(ChoiceLabel,781,758,1401);
    for (int I=1;I<=2;++I)
    {
        if (Ending && Ending!=I) continue;
        const auto Reward=R::reward(Id,I);
        const auto B=D.order(I);
        K.Text(FString::Printf(TEXT("%s    +%u RP"),*K.Credits(Reward.credits),Reward.points),
            B.x+B.w*.5,799,K.Ready,21,.5);
        const FString Name=UTF8_TO_TCHAR(Job.choices[I-1]);
        D.action(I,Board.armed==I ? TEXT("Confirm") : Name,K.Number(I),
            !Ending && Board.armed==I,Ready && !Ending);
    }
    D.action(0,Ending ? TEXT("Case resolved") : Tracking ? TEXT("Pause tracking") :
        Data.tracked<0 ? TEXT("Track job") : TEXT("Switch jobs"),TEXT("3"),!Board.armed && !Ending,!Ending);
    K.Glass({1443,225,429,793});
    K.Section(TEXT("TRANSMISSIONS"),1467,262,1848);
    Row=316;
    for (int I=0;I<Data.steps[Id];++I)
    {
        Row=K.Paragraph(UTF8_TO_TCHAR(Job.log[I]),1467,Row,381,K.Ink)+18;
        K.Box({1467,Row-16,381,1},K.LineColor);
        Row+=14;
    }
    if (!Data.steps[Id]) K.Paragraph(TEXT("Complete a flight step to recover the first transmission."),1467,Row,381,K.Muted);
    if (Ending)
    {
        const auto End=R::epilogue(Data);
        K.Paragraph(End.empty() ? TEXT("Resolve all three cases to read the last entry.") : UTF8_TO_TCHAR(End.c_str()),
            1467,Row+12,381,K.Ready);
    }
    D.footer(TEXT("Up / Down    Select job         PgUp    Close         Switching or pausing a job keeps your progress."));
}
