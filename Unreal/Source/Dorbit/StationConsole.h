#pragma once

#include "ConsoleMotion.h"
#include "ServiceControls.h"

namespace Station
{
using Panel = EServicePanel;
namespace UI = DorbitFlight::ServiceControls;

// Non-service actions and services use disjoint IDs. The sentinel is never a page.
enum Action
{
    Overview = 30, Settings, Connection, Quit, Reset, Start, Partner, Report,
    Field, Port, Connect, Back, Modules, Robots, Forecast, SettingBase = 60, ServiceBase = 100,
    StepLeft=196, StepRight, StepUp, StepDown
};
struct Link { int id; const char* text; const char* icon; int y; };
inline constexpr Link Rail[] = {
    {Overview,"OVERVIEW","overview",141}, {int(Panel::Lasers),"HANGAR","hangar",197},
    {int(Panel::Shipyard),"SHIPYARD","hull",253}, {int(Panel::Armory),"ARMORY","damage",309},
    {int(Panel::Cargo),"CARGO TRADE","cargo",405}, {int(Panel::Foundry),"FOUNDRY","skylab",461},
    {int(Panel::Research),"RESEARCH","research",517}, {int(Panel::Hunts),"HUNTS","hunter",613},
    {int(Panel::Journal),"CAMPAIGN","quests",669}, {int(Panel::RollCall),"ROLL CALL","shield",725},
    {int(Panel::Galaxy),"GALAXY GATES","gates",781}, {Settings,"SETTINGS","settings",877},
    {Connection,"CONNECTION","connection",933}, {Quit,"QUIT TO DESKTOP","quit",1030}
};
inline Rect railButton(const Link& row)
{
    return {0,double(row.y),263,row.id == Quit ? 48. : 56.};
}
inline int group(int id)
{
    if (id == int(Panel::Extras) || id == int(Panel::Engineering) || id == int(Panel::Generators))
        return int(Panel::Lasers);
    if (id == int(Panel::Boosts)) return int(Panel::Cargo);
    if (id == int(Panel::Shipping) || id == Modules || id == Robots || id == Forecast) return int(Panel::Foundry);
    if (id == int(Panel::Services)) return Overview;
    return id;
}
inline Rect viewport(int page)
{
    if (page == Overview) return {670,190,1010,605};
    if (page == int(Panel::Shipyard)) return {312,115,994,720};
    if (page == int(Panel::Lasers) || page == int(Panel::Generators)) return {330,300,620,370};
    return {};
}

inline int command(int target) { return target>=200 ? target-200 : target; }

struct Target { int id; Rect box; };
struct Controls
{
    std::array<Target,112> targets{};
    int count = 0;
    void add(int id,Rect box) { targets.at(count++) = {id,box}; }
    int hit(double x,double y) const
    {
        for (int i=count-1;i>=0;--i) if (targets[i].box.contains(x,y)) return targets[i].id;
        return -1;
    }
    Rect find(int id) const
    {
        for (int i=0;i<count;++i) if (targets[i].id == id) return targets[i].box;
        return {};
    }
    int next(int id,int direction) const
    {
        for (int i=0;i<count;++i)
            if (targets[i].id == id) return targets[(i+direction+count)%count].id;
        return count ? targets[direction > 0 ? 0 : count-1].id : -1;
    }
};

inline void landing(Controls& c)
{
    c.add(Start,{1380,876,513,149});
    c.add(Partner,{1380,797,513,66});
    c.add(int(Panel::Services),{291,876,1075,149});
}

// Coordinates for transitional service tables are shared with their legacy labels.
inline Rect table(double x,double y,double w = 0,double h = 0)
{
    return {269.+x*.859,165.+(y-142.)*1.04,w*.859,h*1.04};
}

inline void services(Controls& c,Panel page,const UI::Layout& layout)
{
    using K = UI::Kind;
    const bool laser = page == Panel::Lasers;
    const bool equipment = laser || page == Panel::Generators;
    const bool yard = page == Panel::Shipyard;
    if (group(int(page)) == int(Panel::Lasers))
    {
        int i = 0;
        for (auto tab : {Panel::Lasers,Panel::Generators,Panel::Extras,Panel::Engineering})
            c.add(int(tab)+200,{312.+211*i++,equipment ? 222. : 108.,204,48});
    }
    if (group(int(page)) == int(Panel::Cargo))
    {
        c.add(200+int(Panel::Cargo),{312,108,204,48});
        c.add(200+int(Panel::Boosts),{523,108,204,48});
    }
    if (group(int(page)) == int(Panel::Foundry))
    {
        c.add(Modules,{312,108,204,48});
        c.add(Robots,{523,108,204,48});
        c.add(200+int(Panel::Shipping),{734,108,204,48});
        c.add(Forecast,{945,108,204,48});
    }
    if (yard || equipment)
    {
        if (equipment)
        {
            c.add(StepUp,{312,1033,28,35});
            c.add(StepDown,{340,1033,28,35});
        }
        const double X=yard ? 312 : 467;
        c.add(StepLeft,{X,1033,28,35});
        c.add(StepRight,{X+28,1033,28,35});
    }
    int order = 0, slots = 0;
    for (int i=0;i<layout.count;++i) if (layout.buttons[i].kind == K::Slot) ++slots;
    for (int i=0;i<layout.count;++i)
    {
        const auto& b = layout.buttons[i];
        if (b.kind == K::Page || b.kind == K::Close) continue;
        Rect r = table(b.x,b.y,b.w,b.h);
        if (b.kind == K::Command)
        {
            constexpr Rect fitting[] = {{1109,817,37,35},{1150,817,37,35},{1191,817,46,35},
                {1241,817,46,35},{1291,817,68,35},{1363,817,62,35},{1011,859,414,52},
                {1011,921,838,76},{1435,859,414,52},{608,1033,184,35}};
            constexpr Rect ships[] = {{828,1033,162,35},{1339,711,510,76},{1339,711,510,76},
                {515,1033,28,35},{543,1033,28,35},{675,1033,28,35},{703,1033,28,35},{1010,1033,170,35}};
            if (equipment) r = fitting[order];
            else if (yard)
            {
                if ((order == 1 && layout.buttons[i+1].key == UI::Key::Two) ||
                    (order == 2 && b.key == UI::Key::None)) { ++order; continue; }
                r = ships[order];
            }
            else r = {1658,202.+order*46,224,42};
            ++order;
        }
        else if (yard) r = {312.+b.index*130.6667,850,122.6667,168};
        else if (b.kind == K::Slot)
        {
            const int columns = slots <= 5 ? slots : (slots+1)/2;
            const double pitch = 624./columns;
            r = {335.+(b.index%columns)*pitch,722.+(b.index/columns)*91.,pitch-10.,slots <= 5 ? 126. : 84.};
        }
        else if (laser) r = {1011.+b.index*169.6,344,159.6,188};
        else if (equipment) r = {1011.+(b.index%7)*121.,344.+(b.index/7)*98.,113,90};
        c.add(ServiceBase+i,r);
    }
    c.add(Back,{1752,1033,120,35});
}

struct State
{
    Frame glow;
    Tween rail, wallet, zoom;
    int page = -1, focus = -1, hover = -1, pending = -1;
    bool slotFocus = false, navigating = false, keyboard = false, sampled = false;
    double mouseX = -1, mouseY = -1, changed = -1., now = 0., hold = 0., lastClick = -1.;
    double launch = -2.;
    int shot = -1;
    void change(int id,double time)
    {
        if (page == id) return;
        changed = time;
        page = id;
        focus = -1;
        navigating = false;
    }
};
}
