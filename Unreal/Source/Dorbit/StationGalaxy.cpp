#include "StationPage.h"
#include "GateNavigation.h"
#include "InputCoreTypes.h"

namespace Station
{
void galaxyControls(LayoutMap M)
{
    for (int I=0;I<3;++I) M.select(I,{312.,225.+151*I,408,139});
    M.order(0,{1352,527,496,59});
    M.order(1,{1352,917,496,77});
    M.order(2,{336,915,360,79});
}
}

void AFlightHUD::DrawGalaxy(AFlightPilot& P,FStationKit& K)
{
    namespace G=DorbitFlight::GalaxyGates;
    using Pad=DorbitFlight::Gamepad;
    FStationPage D(P,K);
    const auto& V=P.Combat.View;
    const auto& Run=V.gate;
    const auto& Ship=P.Drive.Ship;
    const auto* Open=G::find(Run.map);
    const bool Inside=G::find(Ship.map)!=nullptr;
    const int Id=P.GateIndex;
    const auto& Gate=G::Catalog[Id];
    const auto& Signal=Gate.signal;
    const auto& Reward=Gate.reward;
    const auto& Stock=Run.progress.gates[Id];
    const bool Active=Stock.signal==G::SignalState::Active, Done=Stock.signal==G::SignalState::Done;
    const bool Build=!Open && Stock.parts>=Gate.cost;
    K.Title(TEXT("OPERATIONS"),TEXT("Galaxy Gates"));
    K.Text(TEXT("Parts fit even with a full hold   /   999 per gate"),1872,181,K.Muted,22,1);
    for (int I=0;I<3;++I)
    {
        const auto R=D.row(I);
        const auto& A=G::Catalog[I];
        const auto& B=Run.progress.gates[I];
        K.Tile(R,I==Id);
        Subject(K,12,R.x+69,R.y+68,132);
        K.Text(UTF8_TO_TCHAR(A.name),R.x+150,R.y+38,I==Id ? K.Amber : K.Ink,29,0,0,235,true);
        K.Text(FString::Printf(TEXT("%u / %u parts"),B.parts,A.cost),R.x+150,R.y+77,K.Muted,22);
        K.Meter({R.x+150,R.y+106,232,5},B.parts,A.cost,B.parts>=A.cost ? K.Ready : K.Amber);
    }
    K.Glass({312,678,408,340});
    K.Section(TEXT("TRANSIT"),336,712,696);
    K.Text(Open ? UTF8_TO_TCHAR(Open->name) : TEXT("No open gate"),336,758,K.Ink,30,0,0,360,true);
    const auto& Controls=P.Menu.Pad;
    const auto Approach=Controls.bActive ? Controls.Label(Pad::Autopilot) : P.Deck.Caption(EKeys::P);
    const auto Jump=Controls.bActive ? Controls.Label(Pad::Jump) : P.Deck.Caption(EKeys::J);
    const bool Mark=Run.canMark(Ship.map);
    FString Guide;
    if (Mark) Guide=FString::Printf(TEXT("%s    /    %s to approach, then %s within 50 m."),
        Inside ? TEXT("Return to M1") : TEXT("Enter from M1"),*Approach,*Jump);
    else if (Inside) Guide=TEXT("Exit sealed. Clear the wave first.");
    else if (Open) Guide=Run.lives ? TEXT("Victory. Wait for the arena to close.") :
        TEXT("No lives left. Your crew can finish the run.");
    else if (V.drops.closed==G::DropView::Exhausted) Guide=TEXT("All entrants ran out of lives. Assemble a new gate to try again.");
    else if (V.drops.closed==G::DropView::Abandoned) Guide=TEXT("The arena stood empty for two minutes. Assemble a new gate to try again.");
    else Guide=TEXT("Gates open on M1. After two empty minutes the arena closes and spent parts are lost.");
    K.Paragraph(Guide,336,802,360,K.Muted);
    if (Run.openMap()) D.action(2,Inside ? TEXT("Mark exit") : Ship.docked ? TEXT("Launch and mark") :
        TEXT("Mark gate"),TEXT("3"),Mark,Mark);
    else K.Button({336,915,360,79},Open ? TEXT("Arena closing") : TEXT("Assemble a gate first"),false,false);

    K.Glass({738,225,572,793});
    K.Text(FString(UTF8_TO_TCHAR(Gate.arena)).ToUpper(),1024,280,K.Ink,37,.5,4,522,true);
    Subject(K,12,1024,541,515);
    if (Open==&Gate)
    {
        const TCHAR* Phase=Run.phase==G::Phase::Waiting ? TEXT("OPEN") :
            Run.phase==G::Phase::Fighting ? TEXT("IN COMBAT") :
            Run.phase==G::Phase::Interval ? TEXT("INTERVAL") : TEXT("VICTORY");
        K.Text(Phase,1024,515,K.Ready,23,.5,3,200,true);
        K.Text(FString::Printf(TEXT("Wave %u / %u"),Run.wave,Gate.waves),1024,562,K.Ink,30,.5,0,208,true);
    }
    K.Section(TEXT("ARENA"),764,788,1284);
    K.Stat(TEXT("Waves"),Open==&Gate ? FString::Printf(TEXT("%u / %u"),Run.wave,Gate.waves) :
        K.Number(Gate.waves),764,837,1284);
    K.Stat(TEXT("Lives"),K.Number(Open==&Gate ? Run.lives : G::Lives),764,883,1284);
    K.Stat(TEXT("Parts collected"),FString::Printf(TEXT("%u / %u"),Stock.parts,Gate.cost),764,929,1284);
    K.Meter({764,970,520,7},Stock.parts,Gate.cost,K.Amber);
    K.Glass({1328,225,544,793});
    K.Section(TEXT("OPERATION"),1352,258,1848);
    K.Text(UTF8_TO_TCHAR(Signal.title),1352,303,K.Ink,32,0,0,390,true);
    K.Text(UTF8_TO_TCHAR(G::locationName(Signal.map)),1848,303,K.Ready,22,1,0,128);
    const TCHAR* Brief[]={TEXT("Sato   /   Recover gate segments from patrol wrecks on M2."),
        TEXT("Brell   /   Bring back heavy gate segments from the siege patrols on M3."),
        TEXT("Vance   /   Intercept the patrols on M4 and recover their cores.")};
    K.Paragraph(Brief[Id],1352,350,496,K.Ink);
    K.Text(Done ? TEXT("Complete. Assemble to reset the operation.") :
        FString::Printf(TEXT("Recover parts    %u / %u"),Stock.progress,Signal.required),1352,426,K.Muted,22);
    K.Meter({1352,450,496,4},Done ? Signal.required : Stock.progress,Signal.required,K.Ready);
    K.Text(FString::Printf(TEXT("+%u parts     +%s     +%u RP"),Signal.cache,*K.Credits(Signal.credits),Signal.research),
        1352,490,K.Ready,23,0,0,496,true);
    D.action(0,Active ? TEXT("Operation active") : Done ? TEXT("Operation complete") :
        TEXT("Accept operation"),TEXT("1"),!Build && !Mark && !Active && !Done,!Active && !Done);
    K.Section(TEXT("VICTORY REWARDS"),1352,635,1848);
    K.Stat(TEXT("Credits"),K.Credits(Reward.credits),1352,682,1848,K.Ready);
    K.Stat(TEXT("Research"),K.Number(Reward.research)+TEXT(" RP"),1352,726,1848);
    K.Stat(TEXT("Pulse IV"),K.Number(Reward.pulseIV),1352,770,1848);
    K.Stat(Reward.item==G::Item::TernV ? TEXT("Tern V") : TEXT("Ward IV"),
        K.Number(Reward.percent)+TEXT("% chance"),1352,814,1848);
    K.Text(Open ? TEXT("Wait for the current gate to close.") : Build ? TEXT("Assembly spends the parts permanently.") :
        K.Number(Gate.cost-Stock.parts)+TEXT(" more parts needed to assemble."),1352,876,K.Muted,22);
    D.action(1,FString::Printf(TEXT("Assemble  /  %u parts"),Gate.cost),TEXT("2"),Build,Build);
    D.footer(TEXT("Active operation    Help defeat a local patrol for a guaranteed part. Approach the amber diamond within 12 m."));
}
