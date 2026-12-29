#pragma once

#include "FlightCore.h"
#include "Utilities.h"
#include <array>
#include <cstdint>

enum class EServicePanel : std::uint8_t { Services, Armory, Foundry, Research, Extras, Generators, Lasers, Shipping,
    Cargo, Boosts, Shipyard, Journal, RollCall, Count, Hunts, Galaxy, Engineering };

namespace DorbitFlight::ServiceControls
{
using Panel = EServicePanel;

// Never change fitting state optimistically. The current snapshot is the
// source of truth even after a rejected or delayed request.
struct Automation
{
    std::uint32_t order = 0;
    bool enabled = false, pending = false;
    Automation(const Utilities::Fitting& fitting, bool ammo, std::uint32_t requested = 0)
    {
        const auto bit = ammo ? Utilities::Ammo : Utilities::Boost;
        const auto on = std::uint32_t(ammo ? StationAction::EnableAmmo : StationAction::EnableBoost);
        const auto off = std::uint32_t(ammo ? StationAction::DisableAmmo : StationAction::DisableBoost);
        pending = requested == on || requested == off;
        enabled = (fitting.enabled & bit) != 0;
        if (fitting.fitted & bit) order = enabled ? off : on;
    }
};

enum class Kind { None, Page, Select, Slot, Command, Close };
enum class Key { None, Zero, One, Two, Three, Four, Five, Six, Seven, Eight, Nine,
    Up, Down, Left, Right, Home, End, Minus, Plus, Pulse, Kite, Rook, Repair, Launch };

struct Button
{
    int x = 0, y = 0, w = 0, h = 0;
    Kind kind = Kind::None;
    int index = 0;
    const char* text = "";
    Key key = Key::None;
    bool shift = false, confirm = false;
    bool contains(double px, double py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

struct Details
{
    bool campaign = false, collectors = false, forecast = false, utilities = false;
    bool docked = false, canSkip = false, skipArmed = false, delivery = false, openGate = false;
    bool enabled = false, active = false, recordings = false;
    bool buy = false, fit = false, store = false, choosePath = false;
    int slots = 0, utility = 0, replace = 0, compatible = 0, decision = 0;
};

// Shared 1920 x 1080 design coordinates. All rows line up with the live
// station tables. The order rail stays outside the widest forecast panel.
struct Layout
{
    std::array<Button, 80> buttons{};
    int count = 0, orders = 0;
    static constexpr int rail = 1624, width = 250;

    int hit(double x, double y) const
    {
        for (int i = 0; i < count; ++i) if (buttons[i].contains(x,y)) return i;
        return -1;
    }

    Layout(Panel page, const Details& d)
    {
        const auto add = [&](Button b) { buttons[count++] = b; };
        struct Tab { Panel page; const char* title; };
        static constexpr Tab tabs[] = {
            {Panel::Services,"Services"}, {Panel::Shipyard,"Shipyard"}, {Panel::Armory,"Armory"},
            {Panel::Lasers,"Lasers"}, {Panel::Generators,"Generators"}, {Panel::Extras,"Extras"},
            {Panel::Engineering,"Engineering"}, {Panel::Research,"Research"}, {Panel::Foundry,"Foundry"},
            {Panel::Shipping,"Shipping"}, {Panel::Cargo,"Cargo"}, {Panel::Boosts,"Boosts"},
            {Panel::Hunts,"Hunts"}, {Panel::Galaxy,"Gates"}, {Panel::Journal,"Campaign"}, {Panel::RollCall,"Roll Call"}
        };
        int n = 0;
        for (const auto& tab : tabs)
        {
            if (!d.campaign && (tab.page == Panel::Journal || tab.page == Panel::RollCall)) continue;
            add({36 + 196 * (n % 8), 934 + 44 * (n / 8), 191, 39, Kind::Page, int(tab.page), tab.title});
            ++n;
        }
        add({rail,934,width,83,Kind::Close,0,"Back"});
        const auto rows = [&](int size, int columnsAt, int x, int center, int pitch, int step, int first = 0, Kind kind = Kind::Select)
        {
            for (int i = 0; i < size; ++i)
                add({x + (i / columnsAt) * pitch, center + (i % columnsAt) * step - step / 2,
                    pitch - 7, step, kind, i + first});
        };
        const auto command = [&](const char* text, Key key, bool shift = false, bool confirm = false)
        {
            add({rail,190 + 42 * orders++,width,38,Kind::Command,0,text,key,shift,confirm});
        };
        const auto select = [&]{ command("Previous",Key::Up); command("Next",Key::Down); };
        const auto quantity = [&](bool shop = false, bool robot = false)
        {
            const Key less = shop ? Key::Minus : Key::Left, more = shop ? Key::Plus : Key::Right;
            command("Quantity  -1",less); command("Quantity  +1",more);
            command(robot ? "Quantity  -100" : "Quantity  -10",less,true);
            command(robot ? "Quantity  +100" : "Quantity  +10",more,true);
            command(page == Panel::Shipping ? "Clear shipment" : "Reset quantity",Key::Home);
            command(robot ? "Fill 12 slots" : "Maximum",Key::End);
        };
        switch (page)
        {
        case Panel::Services:
            command("Sell all cargo",Key::One,false,true);
            command("Buy Tern I",Key::Two); command("Fit Tern I",Key::Three);
            command("Buy Pulse I",Key::Four); command("Accept hunt",Key::Five);
            command("Abandon hunt",Key::Six,false,true);
            if (!d.docked) command("Repair hull",Key::Repair);
            command(d.docked ? "Launch" : "Dock",Key::Launch);
            break;
        case Panel::Lasers:
        case Panel::Generators:
        {
            const bool laser = page == Panel::Lasers;
            if (laser) rows(5,5,50,206,590,26);
            else rows(14,7,50,206,395,24);
            rows(d.slots,5,laser ? 650 : 850,206,laser ? 186 : 212,laser ? 26 : 24,0,Kind::Slot);
            quantity(true);
            command("Buy selection",d.buy ? Key::One : Key::None);
            command("Fit best copy",d.fit ? Key::Two : Key::None);
            command("Store fitted item",d.store ? Key::Three : Key::None);
            command("Inspect copies",Key::Zero);
            break;
        }
        case Panel::Shipyard:
            rows(12,6,50,204,302,27);
            command("Show active hull",Key::Home);
            command("Buy hull",d.buy ? Key::One : Key::None,false,true);
            command("Switch hull",d.fit ? Key::Two : Key::None);
            command("Rotate left",Key::Five); command("Rotate right",Key::Six);
            command("Zoom out",Key::Minus); command("Zoom in",Key::Plus); command("Reset view",Key::End);
            break;
        case Panel::Hunts:
            rows(12,12,48,278,1030,31);
            command("Next active hunt",Key::Right); command("Accept hunt",Key::Five);
            command("Abandon hunt",Key::Six,false,true);
            break;
        case Panel::Engineering:
            select();
            command("First path",d.choosePath ? Key::Left : Key::None);
            command("Second path",d.choosePath ? Key::Right : Key::None);
            command("Preview level",Key::Three);
            command("Upgrade copy",d.buy ? Key::One : Key::None,false,true);
            command("Fit this copy",d.fit ? Key::Two : Key::None);
            break;
        case Panel::Research:
            rows(5,5,50,219,380,22); rows(3,3,430,219,380,22,5); rows(3,3,810,219,380,22,8);
            command("Learn skill",Key::One); command("Reset skills",Key::Two,true,true);
            break;
        case Panel::Foundry:
            if (d.forecast)
            {
                select(); command("Previous hour",Key::Left); command("Next hour",Key::Right); command("Back to modules",Key::Six);
            }
            else if (d.collectors)
            {
                select(); quantity(false,true);
                command("Buy credit robots",Key::One); command("Buy advanced robots",Key::Two);
                command("Back to modules",Key::Seven);
            }
            else
            {
                rows(12,6,50,198,396,23);
                command("Upgrade",Key::One); command("Instant upgrade",Key::Two,false,true);
                command("Finish now",Key::Three,false,true); command(d.enabled ? "Power off" : "Power on",Key::Four);
                command("Cancel upgrade",Key::Five,false,true); command("24h forecast",Key::Six);
                command("Collector robots",Key::Seven);
            }
            break;
        case Panel::Extras:
            if (d.utilities)
            {
                rows(4,4,50,206,1050,30);
                command("Repair gear",Key::Left);
                command("Buy utility",Key::One,true,true); command("Fit utility",Key::Two); command("Store utility",Key::Three);
                if (d.utility >= 2 && d.active) command(d.enabled ? "Turn off" : "Turn on",Key::Four,false,!d.enabled);
                if (d.utility == 2 && d.active) command("Change Pulse tier",Key::Five);
                if (d.utility >= 2) command("Next stored copy",Key::Home);
            }
            else
            {
                command("Utilities",Key::Right);
                command("Buy Mender I",Key::One,true,true); command("Buy Mender II",Key::Two,true,true);
                command("Buy Watchdog",Key::Three,true,true);
                command("Fit Mender I",Key::Four); command("Fit Mender II",Key::Five); command("Fit Watchdog",Key::Six);
                command("Store Mender",Key::Seven); command("Store Watchdog",Key::Eight);
                command("Toggle Watchdog",Key::Nine);
                command("Next Watchdog",Key::Home);
            }
            break;
        case Panel::Armory:
            command("Batches  -1",Key::Down); command("Batches  +1",Key::Up);
            command("Batches  -100",Key::Left); command("Batches  +100",Key::Right);
            command("Reset batches",Key::Home); command("Maximum",Key::End);
            command("Select Pulse",Key::Pulse); command("Select Kite",Key::Kite); command("Select Rook",Key::Rook);
            command("Buy Pulse",Key::One); command("Buy Kite",Key::Two); command("Buy Rook",Key::Three);
            command("Buy Rook I rack",Key::Four,true,true); command("Buy Rook II rack",Key::Five,true,true);
            command("Fit Rook I rack",Key::Six); command("Fit Rook II rack",Key::Seven); command("Store rack",Key::Eight);
            break;
        case Panel::Shipping:
            rows(8,4,50,204,584,28); quantity();
            command("Send",Key::One); command("Express delivery",Key::Two,true,true);
            command("Finish delivery",Key::Three,true,true);
            break;
        case Panel::Cargo:
            rows(8,4,50,200,584,26); quantity();
            command("Max refinable",Key::End,true); command("Sell quantity",Key::One);
            command("Sell this resource",Key::Two,false,true); command("Refine",Key::Three);
            break;
        case Panel::Boosts:
        {
            rows(4,1,50,200,300,28); quantity();
            static constexpr const char* apply[] = {"Boost lasers","Boost rockets","Boost shields","Boost engines"};
            static constexpr const char* swap[] = {"Replace laser boost","Replace rocket boost","Replace shields","Replace engines"};
            for (int i=0; i<4; ++i)
            {
                const bool replace = (d.replace & (1 << i)) != 0;
                command(replace ? swap[i] : apply[i], (d.compatible & (1 << i)) ? Key(int(Key::One)+i) : Key::None,
                    replace,replace);
            }
            break;
        }
        case Panel::Galaxy:
            rows(3,3,50,211,301,36);
            command("Accept operation",Key::One); command("Assemble gate",Key::Two,false,true);
            if (d.openGate) command("Mark gate",Key::Three);
            break;
        case Panel::Journal:
            select(); command("Latest",Key::End);
            if (d.delivery) command("Deliver cargo",Key::One);
            if (d.canSkip) command(d.skipArmed ? "Confirm chapter skip" : "Review chapter skip",Key::Two,d.skipArmed);
            command("Listen or stop",Key::Home); command("Volume down",Key::Minus); command("Volume up",Key::Plus);
            if (d.recordings)
            {
                command("Archive 1",Key::Five); command("Archive 2",Key::Six);
                command("Archive 3",Key::Seven); command("Archive 4",Key::Eight);
                command("Memory",Key::Nine);
            }
            break;
        case Panel::RollCall:
            rows(3,3,50,211,710,36);
            command("Track or pause",Key::Three);
            command(d.decision == 1 ? "Confirm first decision" : "First decision",Key::One);
            command(d.decision == 2 ? "Confirm second decision" : "Second decision",Key::Two);
            command("Listen or stop",Key::Home); command("Volume down",Key::Minus); command("Volume up",Key::Plus);
            break;
        case Panel::Count: break;
        }
    }
};

// Pointer confirmations belong to one displayed offer and one pilot life.
using Offer = std::array<std::uint32_t, 17>;
struct Pointer
{
    int armed = -1;
    double until = 0.;
    Offer offer{};
    Kind drag = Kind::None;
    int origin = -1;

    bool confirmed(int index, const Offer& displayed, double now) const
    {
        return index >= 0 && armed == index && now < until && displayed == offer;
    }

    Button press(const Layout& ui, int index, const Offer& displayed, double now, bool equipment)
    {
        const bool repeat = confirmed(index,displayed,now);
        *this = {};
        if (index < 0 || index >= ui.count) return {};
        const auto button = ui.buttons[index];
        if (button.kind == Kind::Command && button.key == Key::None) return {};
        if (button.confirm && !repeat)
        {
            armed = index;
            until = now + 5.;
            offer = displayed;
            return {};
        }
        if (equipment && (button.kind == Kind::Select || button.kind == Kind::Slot))
        {
            drag = button.kind;
            origin = button.index;
            offer = displayed;
        }
        return button;
    }

    Button release(const Layout& ui, int index, const Offer& displayed)
    {
        const auto start = drag;
        drag = Kind::None;
        if (index < 0 || index >= ui.count || offer != displayed) return {};
        auto target = ui.buttons[index];
        if (start == Kind::Select && target.kind == Kind::Slot) target.key = Key::Two;
        else if (start == Kind::Slot && target.kind == Kind::Select) target.key = Key::Three;
        else return {};
        return target;
    }
};
}
