#include "StationPage.h"
#include "ShipRefining.h"

namespace Station
{
void cargoControls(LayoutMap M)
{
    for (int I=0;I<8;++I) M.select(I,{312.+196*I,287,187,209});
    M.quantity(0,1456,653);
    M.order(6,{338,938,235,54});
    M.order(7,{1194,913,639,78});
    M.order(8,{1194,790,639,53});
    M.order(9,{591,938,519,54});
}
}

void FStationPage::hold()
{
    const auto& V=P.Combat.View;
    const auto Capacity=DorbitFlight::shipHold(V);
    K.Title(TEXT("INDUSTRY"),TEXT("Cargo trade"));
    K.Text(TEXT("CARGO HOLD"),1196,157,K.Muted,19,0,3);
    K.Text(K.Number(V.cargo)+TEXT(" / ")+K.Number(Capacity),1860,154,K.Ink,29,1,0,332,true);
    K.Meter({1196,187,664,10},V.cargo,Capacity,K.Amber);
    K.Text(V.cargo ? TEXT("Hold value    ")+K.Credits(DorbitFlight::cargoValue(V.hold)) :
        FString(TEXT("Hold empty. Collect ore in flight or ship it from the Foundry.")),1860,236,K.Muted,22,1,0,707);
}

void AFlightHUD::DrawCargo(AFlightPilot& P,FStationKit& K)
{
    using namespace DorbitFlight;
    FStationPage D(P,K);
    D.hold();
    const auto& V=P.Combat.View;
    const int Ore=P.CargoIndex;
    const auto Held=V.hold[Ore], Amount=P.CargoAmount;
    const auto Price=SalePrices[Ore];
    for (int I=0;I<8;++I)
    {
        const auto B=D.row(I);
        const double X=B.x+B.w*.5;
        K.Tile(B,I==Ore);
        K.Text(K.OreName(I),X,315,K.OreColor(I),24,.5,0,168,true);
        K.Ore(I,{X-52,331,104,104});
        K.Text(K.Number(V.hold[I])+TEXT(" held"),X,449,K.Ink,22,.5,0,166,true);
        K.Text(K.Credits(SalePrices[I])+TEXT(" / unit"),X,477,K.Muted,19,.5);
    }
    K.Glass({312,516,824,503});
    K.Glass({1164,516,706,503});
    K.Section(TEXT("SHIP REFINERY"),338,550,1108);
    K.Ore(Ore,{346,599,288,288});
    K.Text(K.OreName(Ore),489,904,K.OreColor(Ore),30,.5,0,281,true);
    const auto Recipe=shipRecipe(Ore);
    const RefiningPlan Plan(V.hold,Ore,Amount);
    const auto Can=maximumRefinable(V.hold,Ore);
    const bool Raw=Recipe==Cargo{};
    if (Raw)
    {
        K.Text(TEXT("No onboard recipe"),667,659,K.Ink,31,0,0,422,true);
        K.Text(TEXT("Select an alloy to refine aboard ship."),667,704,K.Muted,22,0,0,435);
        for (int I=0;I<3;++I)
        {
            const int J=I==2 ? 6 : I+3;
            K.Ore(J,{667.+I*146,743,98,98});
            K.Text(K.OreName(J),716.+I*146,866,K.OreColor(J),20,.5);
        }
    }
    else
    {
        K.Text(TEXT("INPUTS FOR ")+K.Number(Amount)+TEXT(" UNITS"),669,605,K.Muted,19,0,2);
        int Row=0;
        for (int J=0;J<8;++J)
        {
            if (!Plan.consumed[J] && !Plan.intermediates[J]) continue;
            const double Y=Ore==6 ? 647.+Row++*47 : 675.+Row++*101;
            const double Width=Ore==6 ? 42. : 68.;
            K.Ore(J,{665,Y-Width*.5,Width,Width});
            K.Text(K.OreName(J),677+Width,Y-(Ore==6 ? 0 : 11),K.OreColor(J),21);
            if (Ore!=6) K.Text(K.Number(V.hold[J])+TEXT(" in hold"),677+Width,Y+16,K.Muted,19);
            const auto Cost=Plan.consumed[J];
            FString Use=TEXT("Use ")+K.Number(Cost);
            if (Plan.intermediates[J]) Use+=TEXT("   Make ")+K.Number(Plan.intermediates[J]);
            if (Cost>V.hold[J]) Use=TEXT("Need ")+K.Number(Cost-V.hold[J])+TEXT(" more");
            K.Text(Use,1106,Y,Cost>V.hold[J] ? K.Loss : K.Ink,21,1,0,265);
        }
        K.Text(TEXT("Can refine   ")+K.Number(Can),670,897,K.Muted,22);
    }
    D.action(6,TEXT("Max refinable"),{},false,Can>0);
    D.action(9,Raw ? TEXT("No recipe") : Plan.possible ? TEXT("Refine ")+K.Number(Amount) : FString(TEXT("Missing ingredients")),
        TEXT("3"),false,Plan.possible);
    K.Section(TEXT("SELL CARGO"),1194,550,1833);
    K.Text(K.OreName(Ore),1194,606,K.Ink,36,0,0,411,true);
    K.Text(K.Credits(Price)+TEXT(" / unit"),1833,606,K.Muted,22,1);
    D.quantity(0,Amount);
    const uint64 Total=uint64(Amount)*Price;
    const bool Affordable=Total<=ProfileLimit-V.credits;
    const bool Sell=Affordable && Amount<=Held;
    K.Stat(TEXT("Remaining in hold"),Held>=Amount ? K.Number(Held-Amount) : TEXT("Short ")+K.Number(Amount-Held),1194,731,1833,Sell ? K.Ink : K.Loss);
    const bool All=Held && uint64(Held)*Price<=ProfileLimit-V.credits;
    D.action(8,!Held ? FString(TEXT("Nothing to sell")) : All ? TEXT("Sell all ")+K.OreName(Ore)+TEXT("    +")+K.Credits(uint64(Held)*Price) :
        FString(TEXT("Wallet limit reached")),TEXT("2"),false,All);
    K.Text(Sell ? TEXT("Balance after sale    ")+K.Credits(V.credits+Total) : !Affordable ? FString(TEXT("Wallet limit reached")) :
        TEXT("Need ")+K.Number(Amount-Held)+TEXT(" more ")+K.OreName(Ore),1833,878,Sell ? K.Gain : K.Loss,24,1,0,632);
    D.action(7,TEXT("Sell ")+K.Number(Amount)+TEXT("    +")+K.Credits(Total),TEXT("1"),true,Sell);
    D.footer(TEXT("Up / Down    Resource       Left / Right    Quantity       Shift    10       Shift + End    Max refinable"));
}
