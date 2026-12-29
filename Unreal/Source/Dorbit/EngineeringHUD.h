#pragma once

#include "CoreMinimal.h"
#include "EngineeringBoard.h"
#include "FoundryForecast.h"
#include "StationRules.h"

namespace DorbitFlight::Engineering
{
template<class Text>
void DrawEngineering(const StationProfile& Inventory, const Board& Menu, float X,
    UFont* Regular, UFont* Bold, const Text& Label)
{
    const FLinearColor White(.87f, .95f, 1.f), Muted(.56f, .72f, .81f);
    const FLinearColor Ice(.20f, .81f, .96f), Amber(1.f, .54f, .17f);
    Label(TEXT("ENGINEERING    /    Up or Down    Select copy       Tab    Services"), X, 166, Ice, Bold);
    const auto Item = Menu.find(Inventory);
    if (!Item.model)
    {
        Label(TEXT("Buy a laser, engine or shield to begin."), X, 210, White, Regular);
        return;
    }
    const bool bStored = Item.ship == Storage, bLaser = laser(Item.model), bSecond = Menu.second(Item);
    const unsigned Rank = Menu.rank(Item), Current = level(Item.grade);
    const bool bMax = Current == MaxLevel;
    const unsigned Next = bMax ? Item.grade : Menu.target(Item);
    const auto Location = bStored ? FString::Printf(TEXT("Storage    x%u"), Item.copies) :
        FString::Printf(TEXT("%s    /    %s %u"), UTF8_TO_TCHAR(ShipCatalog[Item.ship].name),
            bLaser ? TEXT("Laser") : TEXT("Generator"), Item.slot + 1);
    Label(FString::Printf(TEXT("%s    +%u    /    %s"), UTF8_TO_TCHAR(name(Item.model)), Current, *Location),
        X, 207, White, Bold);
    if (Item.grade)
        Label(FString::Printf(TEXT("%s    /    Permanent specialization"), UTF8_TO_TCHAR(path(Item.model, bSecond))),
            X, 241, Ice, Bold);
    else
        Label(FString::Printf(TEXT("Left   %s%s        Right   %s%s        Permanent choice"),
            bSecond ? TEXT("") : TEXT("> "), UTF8_TO_TCHAR(path(Item.model, false)),
            bSecond ? TEXT("> ") : TEXT(""), UTF8_TO_TCHAR(path(Item.model, true))), X, 241, Amber, Bold);
    const bool bShield = !bLaser && generator(Item.model) < Generators::VectorI;
    const TCHAR* Benefit = bLaser ? (bSecond ? TEXT("Alien damage only") : TEXT("Base damage")) :
        bShield ? (bSecond ? TEXT("Shield regeneration") : TEXT("Shield capacity")) :
        (bSecond ? TEXT("Boost speed only") : TEXT("Cruise and boost speed"));
    Label(FString::Printf(TEXT("%s    /    %s"), Benefit, bStored ? TEXT("Item only until fitted") :
        Item.ship == Inventory.yard.active ? TEXT("Ship with active boosts") : TEXT("Parked ship without boosts")),
        X, 273, Muted, Regular);
    const auto Show = [&](unsigned Grade, float Y, const TCHAR* Caption)
    {
        const auto Stats = metrics(Inventory, Item, Grade);
        const auto& G = Stats.generators;
        const auto Value = bLaser ? FString::Printf(TEXT("%.2f vs aliens    /    Pulse I"), Stats.damage) :
            bShield ? FString::Printf(TEXT("%.1f shield    %.2f/s    %.2f%% absorption"),
                G.shield, G.regenPerSecond(), G.absorption * 100.) :
            FString::Printf(TEXT("%.2f m/s    %.2f m/s boosted"), G.speed, G.boost);
        Label(FString::Printf(TEXT("%s   +%u"), Caption, level(Grade)), X, Y, Muted, Regular);
        Label(Value, X + 155, Y, White, Regular);
    };
    Show(Item.grade, 305, TEXT("Now"));
    if (!bMax)
    {
        Show(Next, 332, TEXT("Next"));
        Show(Rank + (bSecond ? MaxLevel : 0), 359, TEXT("Plan"));
    }
    if (bStored)
    {
        const auto Slot = Menu.freeSlot(Inventory, Item);
        Label(Slot == Slots ? FString(TEXT("No empty slot. Store an installed unit first.")) :
            FString::Printf(TEXT("2    Fit this copy in slot %u at Outpost 01"), Slot + 1), X, 397, Ice, Regular);
    }
    else Label(TEXT("Use Lasers or Generators to move a fitted copy to storage."), X, 397, Muted, Regular);

    const float Table = X + 665;
    const auto Surveys = sites(Inventory.expedition.archive);
    const auto Discount = Inventory.expedition.discount();
    Label(FString::Printf(TEXT("FOUNDRY    /    Memories   %d%% discount    /    Hidden sites   %u of 20"), Discount, Surveys),
        Table, 166, Ice, Bold);
    Bill Step;
    const auto Status = review(Inventory, Item, Next, Step);
    if (!bMax)
    {
        const auto Plan = cost(Item.model, Current, Rank, Discount);
        Label(TEXT("Resource"), Table, 207, Muted, Regular);
        Label(TEXT("Held"), Table + 265, 207, Muted, Regular, 1.f);
        Label(FString::Printf(TEXT("Next +%u"), Current + 1), Table + 370, 207, Ice, Regular, 1.f);
        Label(FString::Printf(TEXT("Total to +%u"), Rank), Table + 505, 207, White, Regular, 1.f);
        Label(TEXT("Short"), Table + 613, 207, Muted, Regular, 1.f);
        float Y = 241;
        const auto Row = [&](const TCHAR* Title, uint32 Held, uint32 Need, uint32 Total)
        {
            Label(Title, Table, Y, White, Regular);
            Label(FString::FromInt(int32(Held)), Table + 265, Y, White, Regular, 1.f);
            Label(FString::FromInt(int32(Need)), Table + 370, Y, Held < Need ? Amber : Ice, Regular, 1.f);
            Label(FString::FromInt(int32(Total)), Table + 505, Y, White, Regular, 1.f);
            Label(Held < Total ? FString::FromInt(int32(Total - Held)) : FString(TEXT("-")),
                Table + 613, Y, Held < Total ? Amber : Muted, Regular, 1.f);
            Y += 29;
        };
        Row(TEXT("Credits"), Inventory.credits, Step.credits, Plan.credits);
        for (unsigned I = 0; I < Plan.stock.size(); ++I)
            if (Plan.stock[I]) Row(UTF8_TO_TCHAR(FoundryResourceNames[I]), Inventory.foundry.stock[I], Step.stock[I], Plan.stock[I]);
        Label(Rank >= 6 && Surveys < 3 ? TEXT("Plan locked from +6. Survey three hidden sites.") :
            TEXT("Total includes each remaining step to the preview level."), Table, 397,
            Rank >= 6 && Surveys < 3 ? Amber : Muted, Regular);
    }
    if (!bMax)
    {
        Label(TEXT("PLANNED PERFORMANCE"), X, 510, Ice, Bold);
        for (unsigned I = 0; I < 2; ++I)
        {
            if (Item.grade && bool(I) != bSecond) continue;
            const auto Projection = metrics(Inventory, Item, Rank + I*MaxLevel);
            const auto& G = Projection.generators;
            const float Y = 552.f + (Item.grade ? 0.f : I*69.f);
            const auto Value = bLaser ? FString::Printf(TEXT("%.2f vs aliens    /    Pulse I"), Projection.damage) :
                bShield ? FString::Printf(TEXT("%.1f shield    %.2f/s    %.2f%% absorption"),
                    G.shield,G.regenPerSecond(),G.absorption*100.) :
                FString::Printf(TEXT("%.2f m/s    %.2f m/s boosted"),G.speed,G.boost);
            Label(FString::Printf(TEXT("%s%s   +%u"),bool(I) == bSecond ? TEXT("> ") : TEXT(""),
                UTF8_TO_TCHAR(path(Item.model,I != 0)),Rank),X,Y,bool(I) == bSecond ? Amber : White,Bold);
            Label(Value,X,Y+26,White,Regular);
        }
        Label(TEXT("FOUNDRY    /    Inputs per unit"),Table,510,Ice,Bold);
        float Line = 552;
        const auto Plan = cost(Item.model,Current,Rank,Discount);
        for (unsigned I = 0; I < Plan.stock.size(); ++I)
        {
            if (!Plan.stock[I]) continue;
            FString Recipe;
            const auto& Ingredients = FoundryForecast::Recipes[I];
            for (unsigned J = 0; J < Ingredients.size(); ++J)
            {
                if (!Ingredients[J]) continue;
                if (!Recipe.IsEmpty()) Recipe += TEXT(" + ");
                Recipe += FString::Printf(TEXT("%u %s"),Ingredients[J],
                    J == FoundryBalance::Chalksalt ? TEXT("catalyst") : UTF8_TO_TCHAR(FoundryResourceNames[J]));
            }
            Label(UTF8_TO_TCHAR(FoundryResourceNames[I]),Table,Line,White,Bold);
            Label(Recipe,Table+154,Line,Inventory.foundry.stock[I] < Plan.stock[I] ? Amber : White,Regular);
            Line += 29;
        }
        if (Plan.stock[FoundryBalance::Sunsteel])
            Label(TEXT("Sunsteel uses virtual catalyst first, then stored Chalksalt."),Table,692,Muted,Regular);
        Label(TEXT("Both paths cost the same. The first upgrade locks the path."),X,709,Muted,Regular);
        Label(TEXT("Review the next level before buying. The plan is an estimate."),X,741,Ice,Regular);
    }
    const TCHAR* Reason = Status == Result::Maximum ? TEXT("Maximum level reached") :
        Status == Result::Survey ? TEXT("Survey three hidden sites for +6 and above") :
        Status == Result::Credits ? TEXT("Insufficient credits") :
        Status == Result::Stock ? TEXT("Refine the missing materials in Foundry") :
        Status == Result::Ok ? TEXT("Ready") : TEXT("Review the selected copy");
    Label(Reason, X, 446, Status == Result::Ok ? Ice : Amber, Bold);
    if (!bMax) Label(FString::Printf(TEXT("1    Buy +%u only        3    Cycle preview level"), Current + 1), Table, 446, Ice, Bold);
}
}
