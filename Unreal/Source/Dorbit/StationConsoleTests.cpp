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
            services(C,Panel(Page),Layout);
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
                services(Tabs,Panel(Parent),Station::UI::Layout(Panel(Parent),D));
                TestTrue(TEXT("Rail child tab"),Reach(Tabs,Page));
            }
            int Id=-1;
            for (int I=0;I<C.count;++I)
            {
                const auto& T=C.targets[I];
                Id=C.next(Id,1);
                TestEqual(TEXT("Keyboard and pad focus order"),Id,T.id);
                TestEqual(TEXT("Mouse uses same target"),C.hit(T.box.x+T.box.w/2,T.box.y+T.box.h/2),Id);
                TestEqual(TEXT("Reverse wraps"),C.next(Id,-1),C.targets[(I+C.count-1)%C.count].id);
            }
            for (int I=0;I<Layout.count;++I)
            {
                const auto& B=Layout.buttons[I];
                if (B.kind==Station::UI::Kind::Command && B.key!=Station::UI::Key::None)
                    TestTrue(TEXT("Every available order has a focusable button"),C.find(ServiceBase+I).w>0);
            }
        }
    }
    return true;
}
#endif
