#include "StationPage.h"

namespace Station
{
void researchControls(LayoutMap M)
{
    for (int I=0;I<11;++I)
    {
        const int Row=I<5 ? 0 : I<8 ? 1 : 2;
        const int Col=I-(Row==0 ? 0 : Row==1 ? 5 : 8);
        M.select(I,{336.+197*Col,286.+248*Row,174,207});
    }
    M.order(0,{1354,819,492,72});
    M.order(1,{1354,945,492,50});
}
}

void AFlightHUD::DrawResearch(AFlightPilot& P,FStationKit& K)
{
    using namespace DorbitFlight;
    using R=ResearchResult;
    FStationPage D(P,K);
    const auto& V=P.Combat.View;
    const auto& Tree=V.skills;
    const auto& Stock=V.foundry.stock;
    const int J=P.SkillIndex;
    const auto& SkillInfo=SkillCatalog[J];
    const int Level=Tree.levels[J];
    const auto Status=[&](int I)
    {
        auto Plan=Tree;
        auto Materials=Stock;
        uint32 Points=V.points;
        return Plan.learn(I,Points,Materials);
    };
    const TCHAR* Art[]={TEXT("reinforced_plating"),TEXT("shield_capacitors"),TEXT("field_repairs"),
        TEXT("shield_harmonics"),TEXT("composite_armor"),TEXT("cargo_compression"),TEXT("salvage_drones"),
        TEXT("bounty_claims"),TEXT("xeno_targeting"),TEXT("guidance_systems"),TEXT("warhead_tuning")};
    const TCHAR* Branch[]={TEXT("DEFENSE"),TEXT("ECONOMY"),TEXT("OFFENSE")};
    const FLinearColor Tints[]={K.Hex(0x5fe1ea),K.Hex(0xcfa4fa),K.Hex(0xff9a73)};
    K.Title(TEXT("PILOT SKILLS"),TEXT("RESEARCH"));
    K.Text(K.Number(V.points)+TEXT(" RP available    /    ")+K.Number(Tree.spent())+TEXT(" of 30 levels spent"),
        1870,166,K.Ink,25,1,1,800,true);
    K.Glass({312,225,998,795});
    K.Glass({1328,225,544,795});
    for (int I=0;I<11;++I)
    {
        const auto B=D.row(I);
        const int Row=I<5 ? 0 : I<8 ? 1 : 2;
        const auto Tint=Tints[Row];
        const auto State=Status(I);
        const bool Locked=State==R::Locked;
        if (Research::first(I))
        {
            const double LabelY=B.y-(Row ? 21 : 31);
            K.Text(Branch[Row],336,LabelY,Tint,20,0,3,200,true);
            K.Box({491,LabelY,795,1},K.LineColor);
        }
        else K.Box({B.x-23,B.y+102,23,3},Locked ? K.LineColor : Tint);
        K.Tile(B,I==J);
        const double X=B.x+B.w*.5;
        K.Picture(Art[I],{X-49,B.y+10,98,98},FLinearColor::White.CopyWithNewOpacity(Locked ? .44f : 1.f));
        K.Text(UTF8_TO_TCHAR(SkillCatalog[I].name),X,B.y+125,Locked ? K.Muted : Tint,20,.5,0,B.w-10,true);
        for (int Pip=0;Pip<5;++Pip) K.Box({X-55+Pip*23,B.y+149,19,6},Pip<Tree.levels[I] ? Tint : K.LineColor);
        K.Text(Locked ? FString(TEXT("Locked")) : State==R::MaxLevel ? FString(TEXT("Complete")) :
            K.Number(Tree.levels[I])+TEXT(" / 5")+(State==R::Ok ? TEXT("   Ready") : TEXT("")),X,B.y+181,
            State==R::Ok ? K.Gain : Locked ? K.Muted : K.Ink,20,.5);
    }
    K.Section(TEXT("PROGRESSION"),965,563,1278);
    K.Text(TEXT("Complete all five ranks"),965,615,K.Ink,23);
    K.Text(TEXT("to unlock the next skill."),965,650,K.Ink,23);
    K.Text(TEXT("Each rank costs 1 RP."),965,708,K.Muted,21);
    K.Section(TEXT("RESEARCH POINTS"),965,816,1278);
    K.Text(TEXT("Earn RP from Hunts."),965,871,K.Ink,23);
    K.Text(TEXT("Refine upgrade materials"),965,926,K.Muted,21);
    K.Text(TEXT("in the Foundry."),965,959,K.Muted,21);
    const int Row=J<5 ? 0 : J<8 ? 1 : 2;
    K.Section(Branch[Row],1354,257,1670);
    K.Text(TEXT("Rank   ")+K.Number(Level)+TEXT(" / 5"),1846,257,K.Ink,21,1);
    K.Text(UTF8_TO_TCHAR(SkillInfo.name),1354,302,K.Ink,36,0,0,492,true);
    K.Picture(Art[J],{1502,328,198,198});
    FString Effect=UTF8_TO_TCHAR(SkillInfo.effect);
    const bool Percent=Effect.RemoveFromStart(TEXT("percent "));
    const auto Bonus=[&](int Rank)
    {
        return TEXT("+")+K.Number(SkillInfo.values[Rank])+(Percent ? TEXT("%") : TEXT(""));
    };
    const bool Maxed=Level==5;
    K.Text(Bonus(Level)+(Maxed ? FString() : TEXT("   to   ")+Bonus(Level+1))+TEXT("   ")+Effect,1600,548,K.Ink,25,.5,0,484,true);
    if (!Maxed)
        K.Text(TEXT("Change   +")+K.Number(SkillInfo.values[Level+1]-SkillInfo.values[Level])+
            (Percent ? TEXT(" percentage points") : TEXT(" hull")),1600,577,K.Gain,19,.5);
    K.Section(Maxed ? TEXT("COMPLETE") : TEXT("NEXT RANK   /   1 RP"),1354,611,1846);
    if (!Maxed)
    {
        const auto Cost=ResearchCosts[Level];
        const int Ores[]={3,4,6,7};
        const uint32 Need[]={Cost.alloy,Cost.alloy,Cost.sun,Cost.violet};
        int N=0;
        for (int I=0;I<4;++I) if (Need[I])
        {
            const double X=1354+N%2*254,Y=662+N/2*77;
            const int Ore=Ores[I];
            K.Ore(Ore,{X,Y-29,60,60});
            K.Text(K.OreName(Ore),X+72,Y-12,K.OreColor(Ore),20,0,0,157,true);
            K.Text(K.Number(Stock[Ore])+TEXT(" / ")+K.Number(Need[I]),X+72,Y+16,Stock[Ore]<Need[I] ? K.Loss : K.Ink,20);
            ++N;
        }
    }
    const auto Result=Status(J);
    const FString Why=Result==R::Locked ? FString(TEXT("Complete "))+UTF8_TO_TCHAR(SkillCatalog[J-1].name)+TEXT(" first") :
        Maxed ? FString(TEXT("Maximum rank reached")) : Result==R::Full ? FString(TEXT("All 30 levels spent")) :
        Result==R::NeedPoint ? FString(TEXT("Earn 1 RP from Hunts")) : Result==R::NeedStock ?
        FString(TEXT("Refine missing ore in Foundry")) : TEXT("After   ")+K.Number(V.points-1)+TEXT(" RP");
    K.Text(Why,1600,789,Result==R::Ok ? K.Ink : K.Muted,22,.5,0,483,true);
    D.action(0,Maxed ? FString(TEXT("Complete")) : TEXT("Learn rank ")+K.Number(Level+1),TEXT("1"),true,Result==R::Ok);
    const auto Recipient=V.yard.recipient;
    const FString Block=!Tree.spent() ? TEXT("No ranks to reset") : Tree.price()>V.credits ? TEXT("Insufficient credits") :
        !canResetCargo(ownerProfile(V)) ? TEXT("Sell excess cargo first") :
        cargoUnits(V.shipment.manifest)>shipHold(Recipient,Research{},V.utilities.hulls[Recipient].fitted&Utilities::Hold) ?
        TEXT("Wait for delivery") : TEXT("");
    K.Text(Block.IsEmpty() ? FString(TEXT("Refunds points only. Materials stay spent.")) : Block,
        1600,920,K.Muted,20,.5,0,490);
    D.action(1,TEXT("Reset   /   ")+K.Credits(Tree.price()),TEXT("Shift 2"),false,Block.IsEmpty());
    D.footer(TEXT("Up / Down    Select skill       1    Learn rank       Shift + 2    Reset all skills"));
}
