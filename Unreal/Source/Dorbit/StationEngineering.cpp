#include "StationPage.h"
#include "FoundryForecast.h"

namespace Station
{
void engineeringControls(LayoutMap M)
{
    M.order(0,{336,308,148,48});
    M.order(1,{674,308,148,48});
    M.order(6,{336,933,486,60});
    M.order(2,{866,287,493,262});
    M.order(3,{1377,287,493,262});
    M.order(4,{1590,575,254,48});
    M.order(5,{1395,928,449,66});
}
}

void AFlightHUD::DrawEngineering(AFlightPilot& P,FStationKit& K)
{
    using namespace DorbitFlight;
    namespace E=Engineering;
    FStationPage D(P,K);
    const auto& V=P.Combat.View;
    const auto Inventory=ownerProfile(V);
    const auto& Board=P.Workshop;
    const auto Item=Board.find(Inventory);
    P.DisplayedUpgrade=E::quote(Inventory,Board,V.life);
    K.Title(TEXT("HANGAR"),TEXT("ENGINEERING"));
    D.footer(TEXT("Up / Down    Browse copies       Left / Right    Path       3    Preview level       1    Upgrade one level"));
    if (!Item.model)
    {
        K.Glass({312,287,1560,733});
        K.Gear(0,true,{910,357,355,355},.6f);
        K.Text(TEXT("No equipment to upgrade"),1092,784,K.Ink,34,.5,0,800,true);
        K.Text(TEXT("Buy a laser, engine or shield in Hangar to begin."),1092,845,K.Muted,23,.5);
        return;
    }
    const bool Laser=E::laser(Item.model), Shield=!Laser && E::generator(Item.model)<Generators::VectorI;
    const bool Stored=Item.ship==E::Storage, Other=Board.second(Item);
    const uint32 Current=E::level(Item.grade), Rank=Board.rank(Item);
    const bool Maxed=Current==E::MaxLevel;
    K.Glass({312,287,534,733});
    D.action(0,TEXT("Previous"));
    D.action(1,TEXT("Next"));
    K.Text(TEXT("COPY"),579,332,K.Muted,20,.5,3);
    K.Gear(Laser ? Item.model-1 : E::generator(Item.model),Laser,{403,369,349,349});
    K.Text(FString(UTF8_TO_TCHAR(E::name(Item.model)))+TEXT("   +")+K.Number(Current),579,749,K.Ink,39,.5,0,465,true);
    K.Text(Stored ? TEXT("Storage   x")+K.Number(Item.copies) :
        FString(UTF8_TO_TCHAR(ShipCatalog[Item.ship].name))+(Laser ? TEXT("   /   Laser ") : TEXT("   /   Generator "))+K.Number(Item.slot+1),
        579,803,K.Ink,23,.5);
    K.Text(Stored ? TEXT("Item only until fitted") : Item.ship==Inventory.yard.active ?
        TEXT("Active hull including boosts") : TEXT("Parked hull without boosts"),579,849,K.Muted,21,.5);
    const auto Slot=Board.freeSlot(Inventory,Item);
    D.action(6,!Stored ? FString(TEXT("Fitted   /   Store in Hangar")) : Slot==E::Slots ? FString(TEXT("Free a slot before fitting")) :
        TEXT("Fit in slot ")+K.Number(Slot+1),TEXT("2"),false,Stored && Slot!=E::Slots);
    const auto Now=E::metrics(Inventory,Item,Item.grade);
    for (int I=0;I<2;++I)
    {
        const auto B=D.order(I+2);
        const double X=B.x+22,Right=B.x+B.w-22;
        const bool Chosen=Other==bool(I), Locked=Item.grade && !Chosen;
        const auto Tag=FString(UTF8_TO_TCHAR(E::path(Item.model,I!=0)));
        K.Tile(B,Chosen);
        K.Text(Tag,X,B.y+32,Locked ? K.Muted : K.Ink,31,0,0,280,true);
        K.Text(Locked ? TEXT("LOCKED") : Chosen ? TEXT("SELECTED") : I ? TEXT("RIGHT") : TEXT("LEFT"),
            Right,B.y+32,Chosen ? K.Amber : K.Muted,19,1,2);
        const TCHAR* Effect=Laser ? (I ? TEXT("Alien damage only") : TEXT("Base damage")) :
            Shield ? (I ? TEXT("Shield regeneration / s") : TEXT("Shield capacity")) :
            (I ? TEXT("Boost speed only") : TEXT("Cruise and boost speed"));
        K.Text(FString(Effect)+(Laser ? TEXT("   /   Pulse I vs aliens") : Shield ? TEXT("") : TEXT("   /   m/s")),
            X,B.y+70,K.Muted,20,0,0,440);
        if (Locked)
        {
            K.Text(TEXT("This copy is specialized."),X,B.y+145,K.Ink,23);
            K.Text(TEXT("Select an unmodified copy to choose this path."),X,B.y+191,K.Muted,20,0,0,440);
            continue;
        }
        const auto Value=[&](const E::Metrics& Stats)
        {
            const auto& G=Stats.generators;
            return Laser ? Stats.damage : Shield ? I ? G.regenPerSecond() : G.shield : I ? G.boost : G.speed;
        };
        const auto Row=[&](int N,const FString& Title,uint32 Level)
        {
            const auto Stats=N ? E::metrics(Inventory,Item,Level+I*E::MaxLevel) : Now;
            const double Change=Value(Stats)-Value(Now);
            const double Y=B.y+111+N*40;
            K.Text(Title,X,Y,K.Muted,20);
            K.Text(K.Number(Value(Stats))+(!Laser && !Shield && !I ? TEXT(" / ")+K.Number(Stats.generators.boost) : FString()),
                Right-105,Y,K.Ink,22,1,0,198,true);
            if (N) K.Text((Change>0 ? TEXT("+") : TEXT(""))+K.Number(Change),Right,Y,K.Gain,21,1,0,97);
        };
        Row(0,TEXT("Now   +")+K.Number(Current),Current);
        if (!Maxed)
        {
            Row(1,TEXT("Next   +")+K.Number(Current+1),Current+1);
            if (Rank!=Current+1 && Rank!=E::MaxLevel) Row(2,TEXT("Plan   +")+K.Number(Rank),Rank);
            Row(3,TEXT("Maximum   +10"),E::MaxLevel);
        }
        else K.Text(TEXT("Maximum level reached"),X,B.y+179,K.Gain,23);
    }
    K.Glass({866,562,1004,458});
    const auto Discount=Inventory.expedition.discount();
    const auto Sites=E::sites(Inventory.expedition.archive);
    K.Section(TEXT("FOUNDRY"),892,599,1109);
    K.Text(TEXT("Memory discount   ")+K.Number(Discount)+TEXT("%      Hidden sites   ")+K.Number(Sites)+TEXT(" / 20"),
        1130,599,K.Muted,20);
    const FString PathName=UTF8_TO_TCHAR(E::path(Item.model,Other));
    K.Text(Item.grade ? TEXT("Permanent path   /   ")+PathName : TEXT("First upgrade locks ")+PathName+TEXT(" permanently."),
        892,949,K.Amber,23,0,0,485,true);
    if (Maxed)
    {
        K.Text(TEXT("Fully upgraded"),1368,734,K.Ink,36,.5,0,750,true);
        K.Text(TEXT("Browse other copies to plan the next upgrade."),1368,797,K.Muted,22,.5);
        return;
    }
    D.action(4,TEXT("Plan to +")+K.Number(Rank),TEXT("3"));
    const auto Plan=E::cost(Item.model,Current,Rank,Discount);
    const auto& Step=P.DisplayedUpgrade.bill;
    K.Text(TEXT("Material   /   Source"),893,653,K.Muted,20);
    K.Text(TEXT("Held / Next"),1496,653,K.Muted,20,1);
    K.Text(TEXT("To +")+K.Number(Rank),1664,653,K.Muted,20,1);
    K.Text(TEXT("Plan short"),1844,653,K.Muted,20,1);
    double Y=694;
    const auto Material=[&](int Ore,uint32 Have,uint32 Need,uint32 Total)
    {
        K.Box({892,Y-21,952,1},K.LineColor);
        if (Ore<0) K.Text(TEXT("Credits   /   Cargo Trade"),946,Y,K.Ink,21);
        else
        {
            K.Ore(Ore,{892,Y-21,42,42});
            K.Text(K.OreName(Ore),946,Y,K.OreColor(Ore),20,0,0,105,true);
            FString Recipe;
            const auto& Inputs=FoundryForecast::Recipes[Ore];
            for (int I=0;I<int(Inputs.size());++I) if (Inputs[I])
            {
                if (!Recipe.IsEmpty()) Recipe+=TEXT(" + ");
                Recipe+=K.Number(Inputs[I])+TEXT(" ")+(I==FoundryBalance::Chalksalt ? FString(TEXT("catalyst")) : K.OreName(I));
            }
            K.Text(Recipe,1064,Y,K.Muted,19,0,0,273);
        }
        K.Text(K.Number(Have)+TEXT(" / ")+K.Number(Need),1496,Y,Have<Need ? K.Loss : K.Ink,21,1,0,154,true);
        K.Text(K.Number(Total),1664,Y,K.Ink,21,1);
        K.Text(Have<Total ? K.Number(Total-Have) : FString(TEXT("-")),1844,Y,Have<Total ? K.Loss : K.Muted,21,1);
        Y+=43;
    };
    Material(-1,Inventory.credits,Step.credits,Plan.credits);
    for (int I=0;I<int(Plan.stock.size());++I) if (Plan.stock[I])
        Material(I,Inventory.foundry.stock[I],Step.stock[I],Plan.stock[I]);
    const bool Ready=P.DisplayedUpgrade.ready;
    const FString Reason=Current>=5 && Sites<3 ? TEXT("Survey three hidden sites first") :
        Step.credits>Inventory.credits ? TEXT("Earn credits in Cargo Trade") : !Ready ? TEXT("Refine missing ore in Foundry") :
        TEXT("Next level   /   ")+K.Credits(Step.credits);
    K.Text(Reason,1844,905,Ready ? K.Ink : K.Loss,21,1,0,510,true);
    K.Text(Sites<3 && Rank>=6 ? TEXT("Survey three hidden sites to unlock +6 and above.") :
        TEXT("Sunsteel uses virtual catalyst before Chalksalt."),892,984,K.Muted,19,0,0,482);
    D.action(5,TEXT("Upgrade   +")+K.Number(Current+1),TEXT("1"),true,Ready);
}
