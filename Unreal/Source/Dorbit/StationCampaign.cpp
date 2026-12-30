#include "StationPage.h"
#include "CampaignCockpitCheck.h"
#include "CampaignGuide.h"
#include "InputCoreTypes.h"

namespace Station
{
void campaignControls(LayoutMap M)
{
    for (int I=0;I<=M.state.item && I<DorbitFlight::Campaign::ChapterCount;++I)
        M.add(Pick+I,{337.+65*(I%5),653.+51*(I/5),59,44});
    M.order(0,{337,759,152,55});
    M.order(1,{503,759,153,55});
    M.order(2,{337,825,319,50});
    int First=3;
    const auto Key=[&](int N) { return M.layout.buttons[M.index(UI::Kind::Command,N)].key; };
    if (Key(First)==UI::Key::One) M.order(First++,{722,764,637,60});
    if (Key(First)==UI::Key::Two) M.order(First++,{722,935,637,57});
    M.radio(First,337,886,319);
    for (int I=0;I<4;++I) M.order(First+3+I,{1705,543.+50*I,142,42});
    M.order(First+7,{1425,944,422,51});
}
}

void AFlightHUD::DrawCampaign(AFlightPilot& P,FStationKit& K)
{
    namespace S=DorbitFlight::Campaign;
    namespace F=DorbitFlight::Expedition;
    using G=DorbitFlight::Gamepad;
    FStationPage D(P,K);
    const auto& V=P.Combat.View;
    const auto& State=V.campaign.state;
    const int Latest=FMath::Min(int(State.step),S::Count-1);
    const int Entry=FMath::Clamp(P.JournalPage,0,Latest);
    const auto& Mission=S::Steps[Entry];
    const int ChapterId=S::chapter(Entry);
    const auto& Chapter=S::Chapters[ChapterId];
    const bool Active=Entry==State.step && State.current();
    const bool Delivery=Active && Mission.type==S::Type::Deliver;
    const bool Skip=Active && State.canSkip();
    const bool Ending=State.complete() && Entry==Latest;
    const auto& Pad=P.Menu.Pad;
    const auto FlightKey=[&](FKey Key)
    {
        if (!Pad.bActive) return P.Deck.Caption(Key);
        if (Key==EKeys::RightMouseButton) return FString(TEXT("RS"));
        if (Key==EKeys::LeftShift) return Pad.Label(G::Boost);
        if (Key==EKeys::Tab) return Pad.Label(G::Cycle);
        if (Key==EKeys::P) return Pad.Label(G::Autopilot);
        if (Key==EKeys::M) return Pad.Label(G::Map);
        if (Key==EKeys::J) return Pad.Label(G::Jump);
        if (Key==EKeys::SpaceBar) return Pad.Label(G::Fire);
        return FString(TEXT("LS"));
    };
    const auto Binding=[&](FKey Key){ return std::string(TCHAR_TO_UTF8(*FlightKey(Key))); };
    const auto Relay=Pad.bActive ? Pad.Label(G::Relay) : P.Deck.Caption(EKeys::J);
    const auto Map=P.Drive.Ship.map;
#if !UE_BUILD_SHIPPING
    if (P.CockpitCheck)
    {
        P.CockpitCheck->Journal=Entry;
        P.CockpitCheck->bActivePage=Active;
    }
#endif
    K.Title(TEXT("OPERATIONS"),TEXT("Campaign"));
    K.Text(State.beaconLit() ? TEXT("Approach beacon online") : TEXT("Approach beacon offline"),
        1872,181,State.beaconLit() ? K.Ready : K.Muted,22,1);
    K.Glass({312,225,368,793});
    K.Picture(UTF8_TO_TCHAR(Mission.contact.id),{337,247,319,319});
    K.Text(UTF8_TO_TCHAR(Mission.contact.name),496,587,K.Ink,23,.5,0,319,true);
    K.Section(TEXT("CHAPTERS"),337,629,656);
    for (int I=0;I<=S::chapter(Latest);++I)
    {
        const auto B=D.C.find(Station::Pick+I);
        K.Tile(B,I==ChapterId);
        K.Text(I ? K.Number(I) : TEXT("P"),B.x+29,B.y+22,I==ChapterId ? K.Amber : K.Ink,21,.5);
    }
    D.action(0,TEXT("Previous"),TEXT("Up"),false,Entry>0);
    D.action(1,TEXT("Next"),TEXT("Down"),false,Entry<Latest);
    D.action(2,TEXT("Latest mission"),TEXT("End"),Entry!=Latest,Entry!=Latest);
    const int Radio=3+int(Delivery)+int(Skip);
    D.radio(Radio,!Delivery && Entry==Latest);
    K.Glass({698,225,685,793});
    K.Text(FString::Printf(TEXT("%s    /    %s"),UTF8_TO_TCHAR(Chapter.label),UTF8_TO_TCHAR(Chapter.title)),
        722,266,K.Amber,22,0,1,515,true);
    K.Text(FString::Printf(TEXT("%02d / %d"),Entry+1,S::Count),1359,266,K.Muted,22,1);
    K.Text(UTF8_TO_TCHAR(Mission.title),722,321,K.Ink,41,0,1,637,true);
    double Y=K.Paragraph(UTF8_TO_TCHAR(Mission.briefing),722,378,637,K.Ink,23);
    Y=FMath::Max(Y+21.,484.);
    K.Section(Active ? TEXT("CURRENT OBJECTIVE") : TEXT("DEBRIEF"),722,Y,1359);
    if (Active)
    {
        const auto Objective=S::objective(State,V.campaign.scanning*DorbitFlight::TickSeconds);
        const auto Guide=S::instructions(Mission,int(Map),{Binding(EKeys::W),Binding(EKeys::A),Binding(EKeys::D),
            Binding(EKeys::SpaceBar),Binding(EKeys::RightMouseButton),Binding(EKeys::LeftShift),Binding(EKeys::Tab),
            Binding(EKeys::P),Binding(EKeys::J),std::string(TCHAR_TO_UTF8(*Relay)),Binding(EKeys::M),Pad.bActive});
        Y=K.Paragraph(UTF8_TO_TCHAR(Objective.c_str()),722,Y+41,637,K.Ready,23);
        Y=K.Paragraph(UTF8_TO_TCHAR(Guide.c_str()),722,Y+8,637,K.Ink,21);
    }
    else
    {
        const auto Debrief=S::debrief(Mission,State);
        Y=K.Paragraph(UTF8_TO_TCHAR(Debrief.c_str()),722,Y+41,637,K.Ready,22);
#if !UE_BUILD_SHIPPING
        if (P.CockpitCheck && Ending) P.CockpitCheck->EndingText=UTF8_TO_TCHAR(Debrief.c_str());
#endif
    }
    const auto Pay=S::rewardText(Mission.reward);
    Y=FMath::Max(Y+17.,Delivery ? 662. : Skip ? 708. : 782.);
    K.Section(TEXT("REWARD"),722,Y,1359);
    K.Paragraph(UTF8_TO_TCHAR(Pay.c_str()),722,Y+38,637,K.Ink,21);
    if (Delivery)
        D.action(3,FString::Printf(TEXT("Deliver 5 Cinderite   /   %u held"),V.hold[0]),TEXT("1"),true,V.hold[0]>=5);
    if (Skip)
    {
        const auto Rest=S::rewardText(S::remaining(State));
        const bool Review=P.ConfirmChapter==ChapterId;
        K.Paragraph(FString::Printf(TEXT("Skip this chapter for %s, subject to storage limits."),UTF8_TO_TCHAR(Rest.c_str())),
            722,852,637,K.Muted,19);
        D.action(3+int(Delivery),Review ? TEXT("Confirm skip   /   L to cancel") : TEXT("Review chapter skip"),
            Review ? TEXT("Shift + 2") : TEXT("2"));
    }
    if (Ending)
        K.Text(State.channel==S::Channel::Private ? TEXT("Story complete   /   Private call") :
            TEXT("Story complete   /   Public broadcast"),722,958,K.Amber,25);
    D.footer(Active && S::marker(V,P.Drive.Ship).plot ? TEXT("L    Close         Z    Plot this route in flight") :
        TEXT("L    Close         Up / Down    Radio log         End    Latest mission"));

    K.Glass({1401,225,471,793});
    K.Section(TEXT("RECLAMATION"),1425,265,1847);
    const auto& Log=V.expedition;
    const int Local=F::index(Map);
    for (int I=0;I<F::Count;++I)
    {
        const auto Stage=Log.stages[DorbitFlight::SectorRoutes::Sectors[I].id];
        K.Text(FString::Printf(TEXT("M%d   %s"),I+1,UTF8_TO_TCHAR(F::Sites[I].name)),1425,313.+39*I,
            I==Local ? K.Amber : K.Ink,20,0,0,280,I==Local);
        K.Text(UTF8_TO_TCHAR(F::Status[Stage]),1847,313.+39*I,Stage==2 ? K.Ready : K.Muted,20,1,0,133);
    }
    K.Section(TEXT("LOCAL SURVEY"),1425,515,1847);
    if (Local<0)
    {
        K.Paragraph(TEXT("Return to a sector to resume surveying."),1425,570,422,K.Muted);
        return;
    }
    const int Record=Radio+3;
    for (int I=0;I<F::Hub;++I)
    {
        const bool Archived=(Log.state.archive & F::State::bit(Local,I))!=0;
        const auto* Name=Log.state.located(Local,I) ? F::name(Map,I) : "Unknown signal";
        K.Text(UTF8_TO_TCHAR(Name),1425,564.+50*I,Archived ? K.Ready : K.Ink,21,0,0,270);
        D.action(Record+I,!Archived ? TEXT("Pending") : P.Radio.IsReplayingRecord(Map,I) ? TEXT("Stop") :
            TEXT("Replay"),K.Number(5+I),false,Archived && P.Radio.Level>0);
    }
    const int Target=Log.state.route(Map,Log.stages[Map]);
    K.Text(Target<0 ? FString::Printf(TEXT("Alt+%s    Select      %s    Plot in flight"),*P.Deck.Caption(EKeys::N),*FlightKey(EKeys::P)) :
        FString::Printf(TEXT("%s   /   %s"),Target==F::Beacon ? TEXT("Repair") : TEXT("Next stop"),UTF8_TO_TCHAR(F::name(Map,Target))),
        1425,765,K.Amber,20,0,0,422);
    const auto& Memory=F::Memories[Local];
    const bool Recovered=Log.state.recovered(Local);
    if (Recovered)
    {
        K.Text(UTF8_TO_TCHAR(Memory.title),1425,809,K.Ready,22,0,0,263,true);
        K.Text(FString::Printf(TEXT("Engineering -%d%%"),Log.state.discount()),1847,809,K.Ready,19,1);
        K.Paragraph(UTF8_TO_TCHAR(Memory.log),1425,838,422,K.Ink,19);
    }
    else if (Log.state.search(Local))
    {
        K.Text(TEXT("Pass within 20 m of the gold fragments."),1425,809,K.Ready,20);
        K.Paragraph(UTF8_TO_TCHAR(Memory.hint),1425,838,422,K.Ink,19);
    }
    else K.Paragraph(FString::Printf(TEXT("Hold within 42 m for 3 s to scan. Two archives reveal a memory search area. Survey four for repeat circuits. Press %s within 65 m of an online endpoint to jump."),*Relay),
        1425,811,422,K.Muted,20);
    D.action(Record+4,!Recovered ? TEXT("Memory not recovered") : P.Radio.IsReplayingRecord(Map,4) ?
        TEXT("Stop memory") : TEXT("Replay memory"),TEXT("9"),false,Recovered && P.Radio.Level>0);
}
