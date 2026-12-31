#pragma once

#include <algorithm>
#include <cmath>

namespace Station
{
struct Rect
{
    double x = 0, y = 0, w = 0, h = 0;
    bool contains(double px, double py) const { return px >= x && px < x+w && py >= y && py < y+h; }
    bool operator==(const Rect&) const = default;
};

inline double ease(double age, double duration, bool reduced = false, int power = 3)
{
    const double t = reduced ? 0. : std::clamp(1. - age/duration,0.,1.);
    return 1. - (power == 4 ? t*t*t*t : t*t*t);
}

struct Tween
{
    double start = 0., target = 0., since = -1.;
    double at(double now,double duration,bool reduced = false) const
    {
        return start + (target-start)*ease(now-since,duration,reduced);
    }
    void set(double value,double now,double duration,bool reduced)
    {
        if (value == target && !reduced) return;
        start = reduced ? value : at(now,duration);
        since = now;
        target = value;
    }
};

struct Frame
{
    Rect from, to;
    double moved = -1., pressed = -1.;
    Tween opacity;
    Rect at(double now,bool reduced) const
    {
        const double t = ease(now-moved,.16,reduced);
        return {from.x+(to.x-from.x)*t,from.y+(to.y-from.y)*t,
                from.w+(to.w-from.w)*t,from.h+(to.h-from.h)*t};
    }
    double alpha(double now,bool reduced) const
    {
        return opacity.at(now,opacity.target ? .12 : .14,reduced);
    }
    double flash(double now,bool reduced) const { return .9*(1.-ease(now-pressed,.35,reduced)); }
    void point(Rect dest,double now,bool reduced)
    {
        if (dest.w && (to != dest || reduced))
        {
            from = alpha(now,reduced) && !reduced ? at(now,false) : dest;
            to = dest;
            moved = now;
        }
        const double visible = dest.w ? 1. : 0.;
        if (visible != opacity.target || reduced)
            opacity = {reduced ? visible : alpha(now,false),visible,now};
        if (reduced) pressed = -1.;
    }
};

inline double doors(double age,bool reduced)
{
    return reduced ? 1. : .5-.5*std::cos(3.141592653589793*std::clamp(age/.95,0.,1.));
}

struct Entrance
{
    double age;
    bool reduced;
    double slide() const { return 14.*(1.-ease(age,.24,reduced,4)); }
    double fade() const { return .9+.1*ease(age,.18,reduced); }
    double card(int index) const { return .8+.2*ease(age-.01*std::min(index,8),.18,reduced); }
    double sweep() const { return ease(age,.26,reduced,4); }
};
}
