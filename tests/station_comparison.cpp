#include "../Unreal/Source/Dorbit/StationComparison.h"
#include "../Unreal/Source/Dorbit/ServiceControls.h"
#include "../Unreal/Source/Dorbit/StationRules.h"
#include "../Unreal/Source/Dorbit/FoundryForecast.h"
#include <cassert>
#include <cstring>

using namespace DorbitFlight;
namespace E = DorbitFlight::Engineering;
namespace C = DorbitFlight::Comparison;
using A = StationAction;

static void order(StationProfile& p, A action, const Cargo& manifest = {})
{
    assert(applyStation(p,{}, {},action,p.revision+1,1,800,manifest)==StationResult::Ok);
    assert(p.valid());
}

static void comparisons()
{
    using namespace FoundryBalance;
    StationProfile p;
    assert(p.foundry.advance(800));
    p.credits=5000000;
    const auto empty=C::hull(p,0);
    assert(!p.yard.owns(0) && empty.hold==100 && empty.hull==104000 && empty.damage==0.);
    const auto theoretical=C::propose(p,false,Generators::WardII,0,1);
    assert(!theoretical.owned && !theoretical.stored && !theoretical.canFit() && theoretical.occupied);
    assert(theoretical.before.generators.shield==1000. && theoretical.after.generators.shield==2000.);
    assert(!C::propose(p,true,4,0,1).affordable);
    order(p,A(unsigned(A::BuyGenerator)+Generators::WardII));
    p.cargo[Jadesteel]=1;
    Cargo cargo{};
    cargo[Jadesteel]=1;
    order(p,A(unsigned(A::ApplyBoost)+ShieldBoost),cargo);
    const auto proposal=C::propose(p,false,Generators::WardII,0,1);
    assert(proposal.owned==1 && proposal.stored==1 && !proposal.canFit());
    assert(proposal.before.generators.shield>1000. && proposal.after.generators.shield>2000.);
    assert(C::hull(p,Waymark).generators.shield==1000.);
    order(p,slotAction(false,0,true));
    assert(C::propose(p,false,Generators::WardII,0,1).canFit());
    order(p,slotAction(false,0,false,Generators::WardII));
    assert(p.boosts.stats(shipStats(p).generators).shield==proposal.after.generators.shield);
    order(p,A::BuyShip);
    order(p,A::SwitchShip);
    assert(p.yard.active==0 && C::hull(p,Waymark).generators.shield==2000.);
}

static void quotes()
{
    using namespace FoundryBalance;
    StationProfile p;
    assert(p.foundry.advance(800));
    p.credits=100000;
    p.foundry.stock[Emberglass]=50;
    p.foundry.stock[Jadesteel]=30;
    E::Board board;
    const auto first=board.find(p);
    const auto old=E::quote(p,board,1);
    assert(old.ready && old.order[5]==1 && old.bill.credits==250);
    assert(E::navigate(board,first,false,true,false,false));
    const auto hunter=E::quote(p,board,1);
    assert(hunter.ready && hunter.order[5]==E::MaxLevel+1 && !old.accepts(hunter));
    assert(!E::navigate(board,first,false,false,false,false));
    assert(hunter.accepts(E::quote(p,board,1)));
    assert(!hunter.accepts(E::quote(p,board,2)));
    auto changed=hunter;
    ++changed.bill.credits;
    assert(!hunter.accepts(changed));
    changed=hunter;
    ++changed.bill.stock[Emberglass];
    assert(!hunter.accepts(changed));
    assert(E::navigate(board,first,false,false,false,true));
    assert(E::navigate(board,first,false,false,true,false));
    assert(board.preview==1);
    board.preview=6;
    assert(E::sites(p.expedition.archive)==0);
    auto locked=p;
    locked.engineering.fitted[Waymark].lasers[0]=5;
    E::Bill gate;
    assert(E::review(locked,board.find(locked),6,gate)==E::Result::Survey);
    assert(!E::quote(locked,board,1).ready);
    assert(E::metrics(locked,board.find(locked),6).damage>E::metrics(locked,board.find(locked),5).damage);
    const auto plan=E::cost(first.model,0,board.rank(first),0);
    assert(plan.stock[Violetite]==1 && FoundryForecast::Recipes[Violetite][Sunsteel]==10);
    assert(FoundryForecast::Recipes[Sunsteel][Chalksalt]==1);
    assert(E::metrics(p,first,board.rank(first)).damage>E::metrics(p,first,0).damage);
    order(p,A::Engineer,hunter.order);
    assert(!hunter.accepts(E::quote(p,board,1)));
    assert(E::navigate(board,board.find(p),true,false,false,false));
    assert(board.second(board.find(p)));
    order(p,slotAction(true,0,true));
    const auto stored=board.find(p,-1);
    assert(stored.ship==E::Storage && stored.grade==E::MaxLevel+1);
    const auto proposal=C::propose(p,true,0,0,1);
    assert(proposal.canFit() && proposal.grade==stored.grade);
    assert(E::metrics(p,stored,stored.grade).damage==proposal.after.damage);
    const auto spare=board.find(p,-1);
    board.selected=E::key(spare);
    const auto receipt=E::quote(p,board,1);
    assert(receipt.ready && receipt.order[4]==1);
    changed=receipt;
    ++changed.order[4];
    assert(!receipt.accepts(changed));
    order(p,slotAction(true,0,false,0));
    assert(shipStats(p).damage==proposal.after.damage);
}

int main()
{
    comparisons();
    quotes();
    using namespace ServiceControls;
    Details d;
    const Layout locked(Panel::Engineering,d);
    Pointer pointer;
    const int upgrade=locked.hit(1750,419);
    assert(upgrade>=0 && locked.buttons[upgrade].key==Key::None);
    assert(pointer.press(locked,upgrade,{},0.,false).kind==Kind::None && pointer.armed<0);
    d.buy=true;
    const Layout ready(Panel::Engineering,d);
    assert(ready.buttons[upgrade].key==Key::One && ready.buttons[upgrade].confirm);
}
