#include "FlightPilot.h"
#include "StationKit.h"
#include "PilotAccount.h"
#include "StationComparison.h"
#include "Engine/Texture2D.h"

void AFlightHUD::DrawShipyard(AFlightPilot& P,FStationKit& K)
{
    using namespace DorbitFlight;
    const auto& V=P.Combat.View;
    const auto Inventory=ownerProfile(V);
    const auto& Base=ShipCatalog[V.yard.active];
    const auto& Spec=ShipCatalog[P.ShipIndex];
    const bool Owned=V.yard.owns(P.ShipIndex), Active=P.ShipIndex==V.yard.active;
    const bool Short=!Owned && Spec.price>V.credits;
    const FString Name=UTF8_TO_TCHAR(Spec.name);
    const FString Current=UTF8_TO_TCHAR(Base.name);
    K.Title(TEXT("SHIPYARD"),Name);
    K.Chip(Active ? TEXT("ACTIVE") : Owned ? TEXT("PARKED") : TEXT("NOT OWNED"),312,223,Owned ? K.Ready : K.Muted);
    DrawConsoleShip(P,K);
    K.Glass({1316,130,556,680});
    K.Section(TEXT("COMPARED WITH ")+Current.ToUpper(),1339,164,1849);
    K.Columns(Current,Name,198);
    const auto A=Comparison::hull(Inventory,V.yard.active), B=Comparison::hull(Inventory,P.ShipIndex);
    K.Compare(TEXT("Hull"),1339,235,A.hull,B.hull);
    K.Compare(TEXT("Base speed, m/s"),1339,279,Base.speed,Spec.speed);
    K.Compare(TEXT("Laser slots"),1339,323,Base.lasers,Spec.lasers);
    K.Compare(TEXT("Generator slots"),1339,367,Base.generators,Spec.generators);
    K.Compare(TEXT("Extra slots"),1339,411,Base.extras,Spec.extras);
    K.Compare(TEXT("Cargo hold"),1339,455,A.hold,B.hold);
    if (Owned)
    {
        K.Text(TEXT("Fitted    /    ")+K.Number(B.lasers)+TEXT(" lasers     ")+K.Number(B.generators.shield)+
            TEXT(" shield     ")+K.Number(B.generators.speed)+TEXT(" m/s"),1339,507,K.Muted,20,0,0,510);
        K.Text(TEXT("Hull on switch    ")+K.Number(FMath::Min(double(V.pilotHull),B.hull))+TEXT(" / ")+K.Number(B.hull),
            1339,536,K.Ink,21);
        K.Text(TEXT("Cargo and fittings stay aboard. Rockets unload on switch."),1339,569,K.Muted,19,0,0,506);
        if (V.shipment.sequence && V.yard.recipient==P.ShipIndex)
            K.Text(TEXT("Foundry shipment inbound"),1339,600,K.Ready,19);
    }
    else
    {
        K.Text(TEXT("Sold empty. Your ")+Current+TEXT(" stays parked with everything"),1339,507,K.Muted,20,0,0,504);
        K.Text(TEXT("fitted to it."),1339,531,K.Muted,20);
    }
    K.Text(Owned ? Active ? TEXT("Active hull") : TEXT("Switch for free") : K.Credits(Spec.price),
        1339,676,Short ? K.Loss : K.Amber,38,0,0,278,true);
    if (!Owned)
        K.Text(Short ? TEXT("Need ")+K.Credits(Spec.price-V.credits) : TEXT("After: ")+K.Credits(V.credits-Spec.price),
            1849,682,Short ? K.Loss : K.Muted,21,1,0,228);
    const auto C=P.ConsoleControls();
    const auto Layout=P.ServiceLayout();
    for (int I=0;I<Layout.count;++I)
    {
        const auto& Button=Layout.buttons[I];
        const auto R=C.find(Station::ServiceBase+I);
        if (!R.w) continue;
        if (Button.kind==ServiceControls::Kind::Select)
        {
            const int Index=Button.index;
            const auto& Hull=ShipCatalog[Index];
            const bool Flying=uint32(Index)==V.yard.active, Here=V.yard.owns(Index);
            const bool Affordable=Here || Hull.price<=V.credits;
            K.Tile(R,uint32(Index)==P.ShipIndex);
            if (HullIcons.IsValidIndex(Index) && HullIcons[Index])
                DrawTexture(HullIcons[Index],(R.x+7+K.Shift)*K.Scale,(R.y+4)*K.Scale,108*K.Scale,108*K.Scale,0,0,1,1,
                    FLinearColor::White.CopyWithNewOpacity((Affordable ? 1. : .45)*K.Opacity));
            K.Text(UTF8_TO_TCHAR(Hull.name),R.x+R.w*.5,969,K.Ink,20,.5,0,R.w-12);
            K.Text(Flying ? FString(TEXT("ACTIVE")) : Here ? FString(TEXT("Parked")) : K.Number(Hull.price),
                R.x+R.w*.5,992,Flying ? K.Gain : Here || !Affordable ? K.Muted : K.Amber,17,.5,0,R.w-6,true);
        }
        else if (R.y==711)
        {
            const bool Confirm=P.ServicePointer.confirmed(I,P.ServiceOffer(),FPlatformTime::Seconds());
            const FString Title=Active ? TEXT("Already active") : Short ? TEXT("Insufficient credits") :
                (Confirm ? TEXT("Confirm ") : Owned ? TEXT("Switch to ") : TEXT("Buy "))+Name;
            K.Button(R,Title,true,!Active && !Short && !P.Action && !P.Weapon,Owned ? TEXT("2") : TEXT("1"));
        }
        else if (Button.key==ServiceControls::Key::Home) K.Hint(R,P.Menu.Pad.bActive ? TEXT("X") : TEXT("Home"),TEXT("Active hull"));
        else if (Button.key==ServiceControls::Key::End) K.Hint(R,P.Menu.Pad.bActive ? TEXT("Y") : TEXT("End"),TEXT("Reset view"));
        else if (Button.key==ServiceControls::Key::Five) K.Pair(R,P.Menu.Pad.bActive ? TEXT("LR") : TEXT("56"),
            P.Menu.Pad.bActive ? TEXT("RS rotate") : TEXT("Rotate"));
        else if (Button.key==ServiceControls::Key::Minus) K.Pair(R,P.Menu.Pad.bActive ? TEXT("UD") : TEXT("-+"),
            P.Menu.Pad.bActive ? TEXT("RS zoom") : TEXT("Zoom"));
    }
    K.Pair(C.find(Station::StepLeft),TEXT("LR"),TEXT("Choose hull"));
    if (P.Menu.Pad.bActive) K.Hint({1240,1033,175,35},TEXT("A"),TEXT("Order"));
}

void AFlightHUD::DrawFitting(AFlightPilot& P,FStationKit& K)
{
    using namespace DorbitFlight;
    namespace Controls = DorbitFlight::ServiceControls;
    const auto& V=P.Combat.View;
    const auto Inventory=ownerProfile(V);
    const auto& Hull=ShipCatalog[V.yard.active];
    const auto Fit=shipLoadout(Inventory,V.yard.active);
    const auto& Grades=V.engineering.fitted[V.yard.active];
    const bool Laser=P.Panel==EServicePanel::Lasers;
    const int Index=Laser ? P.LaserIndex : P.GeneratorIndex;
    const int Slot=Laser ? P.LaserSlot : P.SlotIndex;
    const int Slots=Laser ? Hull.lasers : Hull.generators;
    const auto ModelAt=[&](int I) { return Laser ? int(Fit.lasers[I])-1 :
        Fit.generators[I]==Generators::Empty ? -1 : int(Fit.generators[I]); };
    const auto NameOf=[&](int I)->FString { return UTF8_TO_TCHAR(Laser ? LaserCatalog[I].name : GeneratorCatalog[I].name); };
    const auto PriceOf=[&](int I){ return Laser ? LaserCatalog[I].price : GeneratorCatalog[I].price; };
    const auto Name=NameOf(Index);
    const auto Quote=Equipment::quote(PriceOf(Index),P.EquipmentQuantity,V.credits);
    const auto Plan=Comparison::propose(Inventory,Laser,Index,Slot,P.EquipmentQuantity);
    const auto Layout=P.ServiceLayout();
    const auto C=P.ConsoleControls();
    const bool Waiting=P.Action || P.Weapon || P.bSaveError || V.rescue;
    const int Rank=K.Tier(Index,Laser);
    const auto& Drag=P.ServicePointer;
    auto Used=0;
    for (int I=0;I<Slots;++I) if (ModelAt(I)>=0) ++Used;
    K.Title(TEXT("HANGAR"),UTF8_TO_TCHAR(Hull.name));
    K.Glass({312,284,660,736});
    K.Glass({988,284,884,736});
    DrawConsoleShip(P,K);
    K.Section(Laser ? TEXT("LASER SLOTS") : TEXT("GENERATOR SLOTS"),335,695,878);
    K.Text(K.Number(Used)+TEXT(" / ")+K.Number(Slots),949,695,K.Ink,21,1,1,0,true);
    K.Section(Laser ? TEXT("LASERS") : TEXT("GENERATORS"),1011,317,1849);
    for (int I=0;I<Layout.count;++I)
    {
        const auto& B=Layout.buttons[I];
        const int J=B.index;
        const auto R=C.find(Station::ServiceBase+I);
        const double Mid=R.x+R.w*.5;
        if (B.kind==Controls::Kind::Select)
        {
            K.Tile(R,J==Index);
            const auto Item=Comparison::propose(Inventory,Laser,J,Slot,1);
            const int Level=K.Tier(J,Laser);
            K.Text(NameOf(J),R.x+9,R.y+(Laser ? 21 : 13),K.Ink,Laser ? 21 : 16,0,0,Laser ? 84 : 88,true);
            if (Laser)
                for (int T=1;T<=Level;++T) K.Box({R.x+R.w-7.-11*T,R.y+15,7,14},K.Rank(Level));
            else K.Box({R.x+R.w-10,R.y+6,5,13},K.Rank(Level));
            const double Size=Laser ? 104 : 53;
            K.Gear(J,Laser,{Mid-Size*.5,R.y+(Laser ? 37 : 17),Size,Size},Item.affordable || Item.owned ? 1 : .55f);
            const FString Price=PriceOf(J) ? K.Credits(PriceOf(J)) : J==Generators::Ion ? TEXT("Starter") : TEXT("Gate reward");
            const FString Count=Item.stored ? K.Number(Item.stored)+TEXT(" stored") :
                Item.owned ? K.Number(Item.owned)+TEXT(" fitted") : FString(TEXT("0 owned"));
            if (Laser) K.Text(Price,R.x+10,R.y+141,Item.affordable ? K.Amber : K.Muted,19,0,0,R.w-16);
            K.Text(Laser || Item.owned ? Count : Price,R.x+9,R.y+R.h-(Laser ? 24 : 14),
                !Laser && !Item.owned && Item.affordable ? K.Amber : K.Muted,Laser ? 17 : 15,0,0,R.w-15);
        }
        if (B.kind==Controls::Kind::Slot)
        {
            const auto Model=ModelAt(J);
            K.Tile(R,J==Slot);
            K.Text(K.Number(J+1),R.x+9,R.y+15,K.Muted,16);
            if (Model<0) K.Text(TEXT("+"),Mid,R.y+R.h*.36,K.Amber,43,.5,0,0,true);
            else
            {
                const double N=FMath::Min(R.h*.72,R.w*.78);
                K.Gear(Model,Laser,{Mid-N*.5,R.y+5,N,N});
            }
            FString Label=Model<0 ? TEXT("Empty") : NameOf(Model);
            if (const auto Grade=Laser ? Grades.lasers[J] : Grades.generators[J])
                Label+=TEXT(" +")+K.Number(Engineering::level(Grade));
            K.Text(Label,Mid,R.y+R.h-(R.h>100 ? 25 : 14),K.Ink,Slots>5 ? 16 : 19,.5,0,R.w-8);
        }
        if (B.kind!=Controls::Kind::Command) continue;
        if (R.y==1033 || R.y==817)
        {
            if (B.key==Controls::Key::Zero) K.Hint(R,TEXT("0"),TEXT("Inspect copies"));
            else K.Hint(R,B.key==Controls::Key::Home ? TEXT("Reset") : B.key==Controls::Key::End ? TEXT("Max") :
                B.key==Controls::Key::Minus ? B.shift ? TEXT("-10") : TEXT("-") : B.shift ? TEXT("+10") : TEXT("+"));
        }
        else if (R.y==921)
        {
            FString What=Plan.occupied ? TEXT("Store fitted item first") : !Plan.stored ? TEXT("None in storage") :
                TEXT("Fit ")+Name+TEXT(" in slot ")+K.Number(Slot+1);
            K.Button(R,What,true,Plan.canFit() && !Waiting,TEXT("2"));
        }
        else if (R.x==1011)
        {
            const FString Buy=PriceOf(Index) ? (P.EquipmentQuantity>1 ? TEXT("Buy ")+K.Number(P.EquipmentQuantity) :
                FString(Plan.owned ? TEXT("Buy another") : TEXT("Buy")))+TEXT(", ")+K.Credits(Quote.total) :
                FString(Index==Generators::Ion ? TEXT("Starter only") : TEXT("Gate reward"));
            K.Button(R,Buy,false,Plan.affordable && !Waiting,TEXT("1"));
        }
        else K.Button(R,Plan.occupied ? TEXT("Store ")+NameOf(ModelAt(Slot)) :
            TEXT("Store: slot ")+K.Number(Slot+1)+TEXT(" is empty"),false,Plan.occupied && !Waiting,TEXT("3"));
    }
    const double Row=Slots<=5 ? 880 : 919;
    const auto& A=Plan.before;
    const auto& B=Plan.after;
    const bool Shield=!Laser && Index<7;
    K.Section(Laser ? TEXT("VOLLEY AGAINST ALIENS") : Shield ? TEXT("SHIELD CAPACITY") : TEXT("CRUISE SPEED"),335,Row,949);
    const double Before=Laser ? A.damage*(1+P.Pulse) : Shield ? A.generators.shield : A.generators.speed;
    const double After=Laser ? B.damage*(1+P.Pulse) : Shield ? B.generators.shield : B.generators.speed;
    double X=335+K.Text(K.Number(Before),335,Row+45,K.Ink,44,0,0,159,true)+16;
    X+=K.Text(TEXT("now"),X,Row+51,K.Muted,20)+21;
    X+=K.Text(K.Number(After),X,Row+45,After<Before ? K.Loss : K.Gain,44,0,0,166,true)+18;
    K.Text(TEXT("with ")+Name+TEXT(" in slot ")+K.Number(Slot+1),X,Row+51,K.Muted,20,0,0,946-X);
    K.Gear(Index,Laser,{1009,552,310,310});
    const double End=1349+K.Text(Name,1349,579,K.Ink,42,0,0,270,true)+16;
    K.Chip(TEXT("TIER ")+K.Number(Rank),End,563,K.Rank(Rank));
    const auto SlotName=TEXT("Slot ")+K.Number(Slot+1);
    const int Old=ModelAt(Slot);
    if (Laser)
    {
        K.Text(Index==3 ? TEXT("15% extra damage against aliens. Each fitted laser spends") :
            TEXT("Each fitted laser spends one round per volley."),1349,620,K.Muted,21,0,0,500);
        K.Text(Index==3 ? TEXT("one round.") : TEXT(""),1349,646,K.Muted,21);
        K.Columns(SlotName,Name,683);
        const double Damage=Old<0 ? 0 : LaserCatalog[Old].damage;
        K.Compare(TEXT("Damage"),1349,719,Damage,LaserCatalog[Index].damage,Old<0);
        K.Compare(TEXT("Vs aliens"),1349,763,Old<0 ? 0 : Damage*(1+LaserCatalog[Old].alienBonus),
            LaserCatalog[Index].damage*(1+LaserCatalog[Index].alienBonus),Old<0);
    }
    else
    {
        K.Columns(TEXT("Fitted"),TEXT("Preview"),615);
        K.Compare(TEXT("Speed, m/s"),1349,652,A.generators.speed,B.generators.speed);
        K.Compare(TEXT("Shield"),1349,696,A.generators.shield,B.generators.shield);
        K.Compare(TEXT("Absorption %"),1349,740,100*A.generators.absorption,100*B.generators.absorption);
        K.Compare(TEXT("Regen / s"),1349,784,A.generators.regenPerSecond(),B.generators.regenPerSecond());
    }
    FString Notice=K.Number(Plan.stored)+TEXT(" in storage. Fitting is free.");
    if (Plan.grade) Notice+=TEXT("    Best copy +")+K.Number(Engineering::level(Plan.grade));
    if (PriceOf(Index) && !Plan.affordable) Notice+=Quote.shortfall ? TEXT("    Need ")+K.Credits(Quote.shortfall) : FString(TEXT("    Inventory full"));
    else if (P.EquipmentQuantity>1) Notice+=TEXT("    After: ")+K.Credits(Quote.remaining);
    if (Drag.drag!=Controls::Kind::None)
    {
        Notice=Drag.drag==Controls::Kind::Select ? TEXT("Drop on a free slot to fit") : TEXT("Drop on a model tile to store");
        const int Model=Drag.drag==Controls::Kind::Select ? Index : ModelAt(Slot);
        if (Model>=0) K.Gear(Model,Laser,{P.Console.mouseX-37,P.Console.mouseY-37,74,74},.85f);
    }
    K.Text(Notice,1435,835,K.Muted,21,0,0,410);
    K.Text(TEXT("Quantity   ")+K.Number(P.EquipmentQuantity),1096,835,K.Muted,19,1,0,90);
    K.Pair(C.find(Station::StepUp),TEXT("UD"),TEXT("Model"));
    K.Pair(C.find(Station::StepLeft),TEXT("LR"),TEXT("Slot"));
    K.Text(P.Menu.Pad.bActive ? TEXT("A   Order    LT RT   Number    Y   Max") : TEXT("Drag onto a slot to fit"),814,1050,K.Muted,19);
}
