#include "../Unreal/Source/Dorbit/InstrumentRules.h"
#include <cassert>
#include <cstdio>

int main()
{
    using namespace DorbitFlight::Instruments;
    const Point nose{0.,0.};
    const Point overhead{.08,-1.3};
    const Point edge{0.,-101.};
    assert(separate(overhead,true,&nose,1).distance(overhead) == 0.);
    const auto second = separate(edge,false,&edge,1);
    assert(second.distance(edge) >= 17.*17. && second.y < 0. && second.x == 0.);
    const Point formation[] = {{.025,-97.}, {3.,-84.}, {6.,-83.}, {12.,-96.}};
    const auto wing = separate(formation[0],false,formation,4);
    assert(wing.x > 0. && wing.y < 0.);
    const auto hostile = separate(formation[0],true,nullptr,0);
    assert(hostile.distance(formation[0]) == 0.);
    // Include both cardinal axes, near-centre flybys and maximum range.
    for (int i = 0; i < 360; ++i)
        for (double r : {.1,1.,6.,7.,16.,18.,50.,99.,101.})
        {
            const Point p{r*std::cos(i*.01745329252),r*std::sin(i*.01745329252)};
            Point nearby[] = {p,formation[0],nose,overhead,edge};
            for (const bool locked : {true,false})
            {
                const Point q = separate(p,locked,nearby,5);
                assert(q.squared() <= 101.*101.+1e-8);
                assert(q.x*p.x >= 0. && q.y*p.y >= 0.);
                assert(q.distance(p) <= (locked ? 16. : 324.)+1e-8);
                if (locked && r < 17.) assert(q.distance(p) == 0.);
            }
        }
    assert(position(1538.,-80.,-1,352.,1920.) == 1458.);
    assert(position(1538.,1920.,-1,352.,1920.) == 1556.);
    assert(fraction(33.,352.,1920.,true) != fraction(33.,352.,1920.,false));
    // A snapped Shift+Left nudge must still move a 300% radar.
    double left = 204.;
    for (int i = 0; i < 5; ++i)
    {
        const int ratio = fraction(left - 16. / 3.,352.,640.,true,3.);
        const double next = position(0.,0.,ratio,352.,640.);
        assert(next < left);
        left = next;
    }
    for (double width : {960.,1280.,1920.,2560.})
        for (double hud : {.8,1.,1.15,1.3})
            for (int percent : {80,100,150,300})
            {
                const double base = (std::min)(width/1920.,1.)*hud;
                const double zoom = scale(percent,352.,256.,1920./hud,1080./hud);
                const double w = width/base/zoom;
                assert((256.+24.)*base*zoom <= (std::min)(width*1080./1920.,1080.)+1e-6);
                for (int ratio = 0; ratio <= 1000; ++ratio)
                {
                    const double x = position(0.,0.,ratio,352.,w);
                    assert(x >= 12. && x+352. <= w-12.+1e-6);
                    assert(fraction(x,352.,w,false) == ratio);
                }
            }
    std::puts("Instrument layout and radar spacing passed");
}
