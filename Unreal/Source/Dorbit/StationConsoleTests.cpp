#include "StationConsole.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStationConsoleTest,"Dorbit.Flight.Console",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
    EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FStationConsoleTest::RunTest(const FString& Parameters)
{
    using namespace Station;
    Frame Hover;
    Hover.point({20,30,200,40},0.,false);
    TestTrue(TEXT("Fade in"),Hover.alpha(0,false)==0 && Hover.alpha(.12,false)==1);
    Hover.point({100,70,280,80},.12,false);
    TestTrue(TEXT("Halfway in time is seven eighths in space"),FMath::IsNearlyEqual(Hover.at(.20,false).x,90.));
    TestTrue(TEXT("Glide ends at 160 ms"),Hover.at(.28,false)==Hover.to);
    Hover.pressed=.28;
    Hover.point({},.28,false);
    TestTrue(TEXT("Fade out"),Hover.alpha(.35,false)>0 && Hover.alpha(.43,false)==0);
    TestTrue(TEXT("Press"),Hover.flash(.28,false)==.9 && Hover.flash(.64,false)==0);
    Hover.point({150,20,100,45},.31,true);
    TestTrue(TEXT("Reduced motion"),Hover.at(.31,true)==Hover.to && Hover.flash(.31,true)==0 && Hover.alpha(.31,true)==1);
    const Entrance Open{0,false}, End{.26,false}, Still{0,true};
    TestTrue(TEXT("Entrance"),Open.slide()==14 && Open.fade()==.9 && Open.card(0)==.8 &&
        End.sweep()==1 && End.slide()==0 && End.card(9)==End.card(8) && Still.slide()==0 && Still.card(0)==1);
    TestTrue(TEXT("Doors open over 950 ms"),doors(0,false)==0 && doors(.95,false)==1 &&
        FMath::IsNearlyEqual(doors(.475,false),.5) && doors(0,true)==1);
    Tween Count;
    Count.set(100,0,.55,false);
    TestTrue(TEXT("Wallet, wheel and selection"),Count.at(.55,.55)==100 && Count.at(.20,.20)==100 &&
        Count.at(.18,.18)==100 && Count.at(.1,.20)==87.5);
    for (int Page=0;Page<=int(Panel::Engineering);++Page)
    {
        if (Page==int(Panel::Count)) continue;
        for (int Mode=0;Mode<4;++Mode)
        {
            Station::UI::Details D;
            D.campaign = D.delivery = D.choosePath = D.canSkip = D.openGate = D.recordings = D.active = true;
            D.utility=2;
            D.utilities=D.collectors=Mode==1;
            D.forecast=Mode==2;
            D.replace=Mode ? 15 : 0;
            D.compatible=15;
            D.slots=10;
            D.buy=Mode==0;
            D.store=D.fit=Mode==1;
            Controls C;
            for (const auto& Entry : Rail) C.add(Entry.id,railButton(Entry));
            const Station::UI::Layout Layout(Panel(Page),D);
            const auto StateFor=[&](int Id)
            {
                if (Id==int(Panel::Foundry) && D.collectors) Id=Robots;
                if (Id==int(Panel::Foundry) && D.forecast) Id=Forecast;
                return PageState{Id,false,D.utilities,false,Id==int(Panel::Extras) && D.utilities ? D.utility : 0};
            };
            const auto State=StateFor(Page);
            services(C,Panel(Page),Layout,State);
            // Start at Overview and follow an actual rail target, then a
            // child tab where required. Resolving a group alone is insufficient.
            Controls Root;
            for (const auto& Entry : Rail) Root.add(Entry.id,railButton(Entry));
            landing(Root);
            const auto Reach = [&](const Controls& Map,int Destination)
            {
                int Cursor=-1;
                for (int I=0;I<Map.count;++I)
                {
                    Cursor=Map.next(Cursor,1);
                    const auto R=Map.find(Cursor);
                    if (command(Cursor)==Destination &&
                        command(Map.hit(R.x+R.w/2,R.y+R.h/2))==Destination) return true;
                }
                return false;
            };
            const bool Fitting=Page==int(Panel::Lasers) || Page==int(Panel::Generators);
            if (Page==int(Panel::Shipyard) || Fitting)
            {
                TestTrue(TEXT("Both horizontal keycap halves are reachable"),Reach(C,StepLeft) && Reach(C,StepRight));
                if (Fitting)
                    TestTrue(TEXT("Both model keycap halves are reachable"),Reach(C,StepUp) && Reach(C,StepDown));
            }
            const int Parent=group(Page);
            if (!Reach(Root,Page))
            {
                TestTrue(TEXT("Root rail entry"),Reach(Root,Parent));
                Controls Tabs;
                services(Tabs,Panel(Parent),Station::UI::Layout(Panel(Parent),D),StateFor(Parent));
                TestTrue(TEXT("Rail child tab"),Reach(Tabs,Page));
            }
            // Orders that share a primary button are reached by selecting
            // their item first. Validate every state, including construction.
            bool Visible[80]={};
            const int Choices=Page==int(Panel::Armory) ? 12 : Page==int(Panel::Extras) && !D.utilities ? 3 :
                State.id==int(Panel::Foundry) ? 3 : 1;
            for (int Choice=0;Choice<Choices;++Choice)
            {
                auto View=State;
                if (View.id==int(Panel::Foundry))
                {
                    View.details=Choice>0;
                    View.building=Choice==2;
                }
                else if (Choices>1)
                {
                    TestTrue(TEXT("Model reachable from catalog"),Reach(C,Pick+Choice));
                    View.item=Choice;
                }
                Controls Map;
                for (const auto& Entry : Rail) Map.add(Entry.id,railButton(Entry));
                services(Map,Panel(Page),Layout,View);
                int Id=-1;
                for (int I=0;I<Map.count;++I)
                {
                    const auto& T=Map.targets[I];
                    Id=Map.next(Id,1);
                    TestEqual(TEXT("Keyboard and pad focus order"),Id,T.id);
                    TestEqual(TEXT("Mouse uses same target"),Map.hit(T.box.x+T.box.w/2,T.box.y+T.box.h/2),Id);
                    TestEqual(TEXT("Reverse wraps"),Map.next(Id,-1),Map.targets[(I+Map.count-1)%Map.count].id);
                    if (Id>=ServiceBase && Id<ServiceBase+Layout.count) Visible[Id-ServiceBase]=true;
                }
            }
            for (int I=0;I<Layout.count;++I)
            {
                const auto& B=Layout.buttons[I];
                if (B.kind==Station::UI::Kind::Command && B.key!=Station::UI::Key::None)
                    TestTrue(TEXT("Every available order has a focusable button"),Visible[I]);
            }
        }
    }
    // A module, its label and both construction states share one service
    // order list. Exercise the geometry the game actually uses in each state.
    Station::UI::Details Details;
    const Station::UI::Layout FoundryLayout(Panel::Foundry,Details);
    Controls Maps[3];
    for (int Mode=0;Mode<3;++Mode)
    {
        auto& Map=Maps[Mode];
        services(Map,Panel::Foundry,FoundryLayout,{int(Panel::Foundry),Mode!=0,false,Mode==2});
        for (int I=0;I<Map.count;++I)
        {
            const auto& T=Map.targets[I];
            const auto B=T.box;
            TestEqual(TEXT("Station target and focus agree"),Map.hit(B.x+B.w*.5,B.y+B.h*.5),T.id);
            const auto A=T.subject;
            if (A.w)
                TestEqual(TEXT("The painting opens the same detail as the card"),Map.hit(A.x+A.w*.5,A.y+A.h*.5),T.id);
        }
    }
    for (int I=0;I<FoundryLayout.count;++I)
    {
        const auto Kind=FoundryLayout.buttons[I].kind;
        if (Kind==Station::UI::Kind::Select || Kind==Station::UI::Kind::Command)
            TestTrue(TEXT("Station and its details expose all orders"),Maps[0].find(ServiceBase+I).w ||
                Maps[1].find(ServiceBase+I).w || Maps[2].find(ServiceBase+I).w);
    }
    // Dynamic pages replace orders as the selection changes. Walk the real
    // controls for each state, then require coverage of the entire command set.
    const auto CheckPage=[&](Panel Page, int Id, Station::UI::Details Options, int Choices)
    {
        const Station::UI::Layout Layout(Page,Options);
        bool Visible[80]={};
        for (int Choice=0;Choice<Choices;++Choice)
        {
            Controls Map;
            for (const auto& Entry : Rail) Map.add(Entry.id,railButton(Entry));
            services(Map,Page,Layout,{Id,false,Options.utilities,false,Options.utilities ? int(Options.utility) : Choice});
            int Cursor=-1;
            for (int I=0;I<Map.count;++I)
            {
                const auto& T=Map.targets[I];
                Cursor=Map.next(Cursor,1);
                TestEqual(TEXT("Page keyboard and pad order"),Cursor,T.id);
                TestEqual(TEXT("Page reverse order"),Map.next(Cursor,-1),Map.targets[(I+Map.count-1)%Map.count].id);
                TestEqual(TEXT("Page pointer and focus agree"),Map.hit(T.box.x+T.box.w*.5,T.box.y+T.box.h*.5),T.id);
                TestTrue(TEXT("Entire target visible"),T.box.w>0 && T.box.h>0 && T.box.x>=0 && T.box.y>=0 &&
                    T.box.x+T.box.w<=1920 && T.box.y+T.box.h<=1080);
                if (T.id>=ServiceBase && T.id<ServiceBase+Layout.count) Visible[T.id-ServiceBase]=true;
            }
            if (Choices>1) TestTrue(TEXT("Every model selectable"),Map.find(Pick+Choice).w>0);
            if (Id==Forecast) for (int H=0;H<=24;++H) TestTrue(TEXT("Every hour selectable"),Map.find(Hour+H).w>0);
        }
        for (int I=0;I<Layout.count;++I)
            if (Layout.buttons[I].kind==Station::UI::Kind::Command || Layout.buttons[I].kind==Station::UI::Kind::Select)
                TestTrue(FString::Printf(TEXT("Page %d exposes order %d"),Id,I),Visible[I]);
    };
    for (auto Page : {Panel::Armory,Panel::Extras,Panel::Research,Panel::Engineering,
        Panel::Shipping,Panel::Cargo,Panel::Boosts})
        CheckPage(Page,int(Page),Details,Page==Panel::Armory ? 12 : Page==Panel::Extras ? 3 : 1);
    for (auto Page : {Panel::Hunts,Panel::Galaxy,Panel::Services,Panel::Journal,Panel::RollCall})
        CheckPage(Page,int(Page),Details,1);
    for (int Flags=0;Flags<8;++Flags)
    {
        Station::UI::Details Options;
        Options.delivery=(Flags&1)!=0;
        Options.canSkip=(Flags&2)!=0;
        Options.recordings=(Flags&4)!=0;
        CheckPage(Panel::Journal,int(Panel::Journal),Options,10);
    }
    Details.docked=Details.openGate=true;
    CheckPage(Panel::Services,int(Panel::Services),Details,1);
    CheckPage(Panel::Galaxy,int(Panel::Galaxy),Details,1);
    Details.collectors=true;
    CheckPage(Panel::Foundry,Robots,Details,3);
    Details.collectors=false;
    Details.forecast=true;
    CheckPage(Panel::Foundry,Forecast,Details,8);
    Details.utilities=true;
    for (int Variant=0;Variant<8;++Variant)
    {
        Details.utility=Variant%4;
        Details.active=Variant>=4;
        CheckPage(Panel::Extras,int(Panel::Extras),Details,1);
    }
    return true;
}
#endif
