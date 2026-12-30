#include "StationPage.h"

namespace Station
{
void extrasControls(LayoutMap M)
{
    const bool Utility=M.state.utilities;
    const int J=M.state.item;
    M.order(0,{1586,300,262,47});
    for (int I=0;I<(Utility ? 4 : 3);++I)
    {
        if (Utility) M.select(I,{1012.+211*I,364,202,185});
        else M.add(Pick+I,{1012.+282*I,364,272,185});
    }
    const auto Store=[&](int N,int Slot) { M.order(N,{335.+208*Slot,939,198,56}); };
    const Rect Next{1450,787,398,48};
    if (Utility)
    {
        Store(3,0);
        for (int N=4;M.index(UI::Kind::Command,N)>=0;++N)
        {
            if (M.layout.buttons[M.index(UI::Kind::Command,N)].key==UI::Key::Home) M.order(N,Next);
            else Store(N,N-3);
        }
    }
    else
    {
        for (int I=0;I<3;++I) Store(7+I,I);
        M.order(10,Next);
    }
    M.order(Utility ? 2 : 4+J,{1012,916,280,79});
    M.order(Utility ? 1 : 1+J,{1304,916,544,79});
}
}

void AFlightHUD::DrawExtras(AFlightPilot& P,FStationKit& K)
{
    using namespace DorbitFlight;
    namespace U=Utilities;
    FStationPage D(P,K);
    const auto& V=P.Combat.View;
    const auto& Hull=ShipCatalog[V.yard.active];
    const auto& Kit=V.kit;
    const auto& Fit=V.utilities.hulls[V.yard.active];
    const int Used=U::count(Fit.occupied(Kit.model,Kit.controller)), Slots=Fit.capacity(Hull.extras);
    ShipStock Stock;
    Stock.load(ownerProfile(V));
    const bool Utility=P.bUtilities;
    const int J=Utility ? P.UtilityIndex : P.Console.repair;
    const int Selected=Utility ? J+3 : J;
    const TCHAR* Art[]={TEXT("rep-1"),TEXT("rep-2"),TEXT("repair-auto"),TEXT("cargo-expander"),
        TEXT("slot-cpu-1"),TEXT("ammo-cpu"),TEXT("generator-cpu")};
    const TCHAR* Robots[]={TEXT("Mender I"),TEXT("Mender II"),TEXT("Watchdog")};
    const auto Name=[&](int I)->FString { return I<3 ? FString(Robots[I]) : FString(UTF8_TO_TCHAR(U::Catalog[I-3].name)); };
    const auto Price=[](int I) { return I<3 ? RepairKit::Price[I] : U::Catalog[I-3].price; };
    const auto Bit=[](int I)->unsigned { return I<2 ? U::Robot : I==2 ? U::Watchdog : 1u<<(I-3); };
    const auto Fitted=[&](int I) { return I<2 ? Kit.model==uint32(I+1) : I==2 ? Kit.controller!=0 : (Fit.fitted&Bit(I))!=0; };
    const auto Enabled=[&](int I) { return I==2 ? Kit.enabled!=0 : (Fit.enabled&Bit(I))!=0; };
    K.Title(TEXT("HANGAR"),UTF8_TO_TCHAR(Hull.name));
    K.Glass({312,284,660,736});
    K.Glass({988,284,884,736});
    DrawConsoleShip(P,K);
    K.Section(TEXT("EXTRA SLOTS"),335,695,878);
    K.Text(K.Number(Used)+TEXT(" / ")+K.Number(Slots),949,695,K.Ink,21,1,1,0,true);
    int Models[5]={-1,-1,-1,-1,-1};
    int Base=0,Added=Hull.extras;
    for (int I=0;I<7;++I) if (Fitted(I))
    {
        const int Slot=Fit.expanded&Bit(I) ? Added++ : Base++;
        if (Slot<Slots) Models[Slot]=I;
    }
    const double Pitch=624./FMath::Max(3,Slots);
    for (int I=0;I<Slots;++I)
    {
        const int Model=Models[I];
        Station::Rect R{335+I*Pitch,722,Pitch-10,153};
        const double X=R.x+R.w*.5;
        K.Tile(R,Model==Selected);
        if (Model>=0)
        {
            K.Picture(Art[Model],{X-42,731,84,84});
            K.Text(Name(Model),X,826,K.Ink,20,.5,0,R.w-8,true);
            K.Text(Model==2 || Model>=5 ? Enabled(Model) ? TEXT("ON") : TEXT("OFF") :
                I>=int(Hull.extras) ? TEXT("Junction slot") : TEXT("Fitted"),X,854,K.Muted,19,.5,0,R.w-8);
        }
        else K.Text(I>=int(Hull.extras) ? TEXT("Junction slot") : TEXT("Empty"),X,799,K.Muted,20,.5,0,R.w-8);
    }
    const TCHAR* Tier[]={TEXT("I"),TEXT("II"),TEXT("III")};
    FString Note;
    if (Utility)
    {
        Note=!Fitted(Selected) ? TEXT("Fit this utility to manage it here.") :
            J==1 && Fit.expanded ? TEXT("Storing Junction also stores its extra slots' contents.") :
            J>=2 ? TEXT("Controller   /   ")+Name(Selected)+(Enabled(Selected) ? TEXT("   ON") : TEXT("   OFF")) :
            TEXT("Fitted   /   ")+Name(Selected);
        D.action(3,Fitted(Selected) ? TEXT("Store") : TEXT("Not fitted"),TEXT("3"),false,Fitted(Selected));
        if (J>=2 && Fitted(Selected)) D.action(4,Enabled(Selected) ? TEXT("Turn off") : TEXT("Turn on"),TEXT("4"));
        if (J==2 && Fitted(Selected)) D.action(5,FString(TEXT("Pulse "))+Tier[Fit.pulse],TEXT("5"));
    }
    else
    {
        Note=Kit.model ? TEXT("Full repair   /   ")+K.Number(Kit.seconds(V.skills.bonus(Skill::Repairs)))+TEXT(" s") :
            FString(TEXT("Fit a Mender to repair. Watchdog needs a robot."));
        D.action(7,Kit.model ? TEXT("Store robot") : TEXT("No robot"),TEXT("7"),false,Kit.model!=0);
        D.action(8,Kit.controller ? TEXT("Store Watchdog") : TEXT("No Watchdog"),TEXT("8"),false,Kit.controller!=0);
        D.action(9,!Kit.controller ? TEXT("Not fitted") : Kit.enabled ? TEXT("Turn off") : TEXT("Turn on"),TEXT("9"),false,Kit.controller!=0);
    }
    K.Text(Note,335,906,K.Ink,21,0,0,609);
    K.Section(Utility ? TEXT("UTILITIES") : TEXT("REPAIRS"),1012,323,1555);
    D.action(0,Utility ? TEXT("Repairs") : TEXT("Utilities"),Utility ? TEXT("Left") : TEXT("Right"));
    for (int I=0;I<(Utility ? 4 : 3);++I)
    {
        const auto B=Utility ? D.row(I) : D.C.find(Station::Pick+I);
        const int Model=Utility ? I+3 : I;
        K.Tile(B,I==J);
        K.Text(Name(Model),B.x+14,B.y+21,K.Ink,22,0,0,B.w-24,true);
        K.Picture(Art[Model],{B.x+B.w*.5-55,B.y+33,110,110});
        K.Text(K.Credits(Price(Model)),B.x+14,B.y+161,Price(Model)>V.credits ? K.Muted : K.Amber,20);
    }
    K.Picture(Art[Selected],{1014,563,271,271});
    K.Text(Name(Selected),1306,601,K.Ink,34,0,0,510,true);
    auto Preview=Kit;
    if (Selected<2) Preview.model=Selected+1;
    const FString Description[]={TEXT("Full repair in ")+K.Number(Preview.seconds(V.skills.bonus(Skill::Repairs)))+TEXT(" seconds."),
        TEXT("Firing or taking damage interrupts repair."),TEXT("Starts repairs automatically with a fitted Mender."),
        TEXT("Doubles the cargo capacity of this hull."),TEXT("Adds two slots and occupies one."),
        TEXT("Below 1,000 rounds, buys 10,000 Pulse ")+FString(Tier[Fit.pulse])+TEXT("."),
        TEXT("Spends the strongest ore on empty boosts.")};
    K.Text(Description[Selected<2 ? 0 : Selected],1306,656,K.Ink,22,0,0,535);
    K.Text(Selected<2 ? Description[1] : Selected==5 ? K.Credits(U::refillPrice(Fit.pulse))+TEXT(" per refill") :
        Selected==6 ? FString(TEXT("One ore each, shields before engines.")) :
        Selected==2 ? FString(TEXT("Can be switched off after fitting.")) :
        Selected==3 ? TEXT("With Stowaway   /   ")+K.Number(2*shipHold(V.yard.active,V.skills))+TEXT(" units") :
        FString(TEXT("Storing it returns its contents to storage.")),1306,692,K.Muted,20,0,0,530);
    const uint32 Stored=Stock.extras[Selected],Owned=Utility ? V.utilities.owned[J] : Kit.owned[J];
    K.Stat(TEXT("Owned   ")+K.Number(Owned),K.Number(Stored)+TEXT(" stored"),1306,753,1848);
    const unsigned Copy=Stock.selectController(Utility ? Selected : 2,P.StoredController);
    if (!Utility || J>=2)
    {
        int N=Utility ? 4 : 10;
        while (D.index(N)>=0 && D.L.buttons[D.index(N)].key!=Station::UI::Key::Home) ++N;
        const bool Have=Copy!=U::NoCopy;
        K.Text(Have ? TEXT("To fit") : TEXT("Storage"),1306,811,K.Muted,20);
        D.action(N,Have ? FString(UTF8_TO_TCHAR(U::Controllers[Copy].name))+TEXT("   x")+K.Number(Stock.controllers[Copy]) :
            FString(Utility ? TEXT("No copies") : TEXT("No Watchdog")),TEXT("Home"),false,Have);
    }
    const FString Block=Fitted(Selected) ? TEXT("Already fitted") : !Stored ? TEXT("None stored") :
        Selected<2 && Kit.model ? TEXT("Store robot first") : Used>=Slots ? TEXT("Slots full") : TEXT("");
    K.Box({1012,851,836,1},K.LineColor);
    K.Stat(Block.IsEmpty() ? TEXT("Ready to fit") : Block,Price(Selected)>V.credits ?
        K.Credits(Price(Selected)-V.credits)+TEXT(" short") : TEXT("After   ")+K.Credits(V.credits-Price(Selected)),1012,883,1848,
        Price(Selected)>V.credits ? K.Loss : K.Ink);
    D.action(Utility ? 2 : 4+J,TEXT("Fit"),K.Number(Utility ? 2 : 4+J),false,Block.IsEmpty());
    D.action(Utility ? 1 : 1+J,TEXT("Buy   /   ")+K.Credits(Price(Selected)),K.Number(Utility ? 1 : 1+J),true,Price(Selected)<=V.credits);
    D.footer(Utility ? TEXT("Left / Right    Repairs / Utilities       Shift + number    Buy another       Home    Next stored controller") :
        TEXT("R    Repair beyond 120 m in flight       Shift + number    Buy another       Home    Next Watchdog"));
}
