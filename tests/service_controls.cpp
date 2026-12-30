#include "../Unreal/Source/Dorbit/ServiceControls.h"
#include "../Unreal/Source/Dorbit/PilotAccount.h"
#include <cassert>
#include <cstring>

using namespace DorbitFlight;
using namespace DorbitFlight::ServiceControls;

int findButton(const Layout& ui, const char* text)
{
    for (int i=0; i<ui.count; ++i)
        if (!std::strcmp(ui.buttons[i].text,text)) return i;
    assert(false);
    return -1;
}

int main()
{
    for (int p=0; p<=int(Panel::Engineering); ++p)
    {
        if (p==int(Panel::Count)) continue;
        for (int variant=0; variant<12; ++variant)
        {
            Details d;
            d.slots = 15;
            d.campaign = d.recordings = d.delivery = d.canSkip = d.openGate = variant % 2;
            d.collectors = variant % 3 == 1;
            d.forecast = variant % 3 == 2;
            d.utility = variant % 4;
            d.utilities = d.active = variant > 3;
            d.enabled = variant > 7;
            const Layout ui(Panel(p),d);
            assert(ui.count>0 && ui.count<=int(ui.buttons.size()));
            assert(ui.orders>0 && ui.orders<=17);
            int pages = 0;
            for (int i=0; i<ui.count; ++i)
            {
                const auto& b = ui.buttons[i];
                pages += b.kind == Kind::Page;
                assert(b.x>=0 && b.y>=0 && b.w>0 && b.h>0 && b.x+b.w<=1920 && b.y+b.h<=1080);
                assert(ui.hit(b.x+b.w*.5,b.y+b.h*.5)==i);
                assert(ui.hit(b.x,b.y)==i && ui.hit(b.x+b.w,b.y)!=i);
                for (int j=0; j<i; ++j)
                {
                    const auto& a = ui.buttons[j];
                    assert(a.x+a.w<=b.x || b.x+b.w<=a.x || a.y+a.h<=b.y || b.y+b.h<=a.y);
                }
            }
            assert(pages==(d.campaign ? 16 : 14));
            assert(ui.buttons[findButton(ui,"Back")].kind==Kind::Close);
        }
    }

    Pointer pointer;
    Offer displayed{};
    Details d;
    d.slots = 15;
    for (Panel page : {Panel::Generators,Panel::Lasers})
    {
        const Layout shop(page,d);
        const auto batch = shop.buttons[findButton(shop,"Quantity  +10")];
        assert(batch.key==Key::Plus && batch.shift);
        const int model = shop.hit(65,206), slot = shop.hit(page==Panel::Lasers ? 1050 : 1300,206);
        assert(shop.buttons[slot].index==10);
        assert(pointer.press(shop,model,displayed,0.,true).kind==Kind::Select);
        assert(pointer.release(shop,slot,displayed).key==Key::Two);
        assert(pointer.release(shop,slot,displayed).kind==Kind::None);
        pointer.press(shop,slot,displayed,0.,true);
        assert(pointer.release(shop,model,displayed).key==Key::Three);
        pointer.press(shop,slot,displayed,0.,true);
        assert(pointer.release(shop,-1,displayed).kind==Kind::None);
        pointer.press(shop,slot,displayed,0.,true);
        ++displayed[2];
        assert(pointer.release(shop,model,displayed).kind==Kind::None);
    }

    d.compatible = 1;
    d.replace = 3;
    const Layout boost(Panel::Boosts,d);
    const int confirm = findButton(boost,"Replace laser boost");
    const int disabled = findButton(boost,"Replace rocket boost");
    assert(pointer.press(boost,disabled,displayed,0.,false).kind==Kind::None && pointer.armed==-1);
    assert(pointer.press(boost,confirm,displayed,1.,false).kind==Kind::None);
    pointer.release(boost,confirm,displayed);
    assert(pointer.confirmed(confirm,displayed,2.));
    assert(!pointer.confirmed(confirm,displayed,6.));
    ++displayed[7];
    assert(pointer.press(boost,confirm,displayed,2.,false).kind==Kind::None);
    const auto apply = pointer.press(boost,confirm,displayed,3.,false);
    assert(apply.key==Key::One && apply.shift && pointer.armed==-1);

    for (bool ammo : {true,false})
    {
        const auto bit = ammo ? Utilities::Ammo : Utilities::Boost;
        const auto enable = unsigned(ammo ? StationAction::EnableAmmo : StationAction::EnableBoost);
        const auto disable = unsigned(ammo ? StationAction::DisableAmmo : StationAction::DisableBoost);
        Utilities::Fitting fit;
        fit.fitted = Utilities::Junction;
        assert(!Automation(fit,ammo).order);
        fit.fitted |= bit;
        assert(Automation(fit,ammo).order==enable);
        assert(!Automation(fit,!ammo,enable).pending);
        assert(Automation(fit,ammo,enable).pending && !Automation(fit,ammo,enable).enabled);
        // Rejection clears the request while the authoritative fit stays off.
        assert(!Automation(fit,ammo).pending && !Automation(fit,ammo).enabled);
        fit.enabled = std::uint8_t(bit);
        assert(Automation(fit,ammo).order==disable && Automation(fit,ammo).enabled);
        assert(Automation(fit,ammo,disable).pending && Automation(fit,ammo,disable).enabled);

        StationProfile pilot;
        const auto& live = pilot.utilities.hulls[pilot.yard.active];
        pilot.credits = 2000000;
        assert(pilot.foundry.advance(800));
        const auto order = [&](StationAction action, StationResult expected, Ship ship = {})
        {
            assert(applyStation(pilot,{},ship,action,pilot.revision+1,1,800)==expected);
            assert(pilot.valid());
        };
        const unsigned model = ammo ? 2 : 3;
        order(StationAction(unsigned(StationAction::BuyUtility)+model),StationResult::Ok);
        order(StationAction(unsigned(StationAction::FitUtility)+model),StationResult::Ok);
        const auto requested = StationAction(Automation(live,ammo).order);
        Ship away;
        away.x = 30000;
        order(requested,StationResult::Ok,away);
        assert(Automation(live,ammo).enabled);
        order(StationAction(Automation(live,ammo).order),StationResult::Ok,away);
        assert(!Automation(live,ammo).enabled);
        order(StationAction(unsigned(StationAction::StoreUtility)+model),StationResult::Ok);
        order(requested,StationResult::MissingExtra,away);
        assert(!Automation(live,ammo).order && !Automation(live,ammo).pending);
    }
}
