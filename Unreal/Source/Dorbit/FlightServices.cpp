#include "FlightPilot.h"

#include "CampaignGuide.h"
#include "PilotAccount.h"
#include "StationComparison.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

namespace FlightServices
{
namespace UI = DorbitFlight::ServiceControls;
FKey Key(UI::Key Input)
{
    static const FKey Keys[] = {FKey(), EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four,
        EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine, EKeys::Up, EKeys::Down,
        EKeys::Left, EKeys::Right, EKeys::Home, EKeys::End, EKeys::Hyphen, EKeys::Equals, EKeys::T,
        EKeys::K, EKeys::O, EKeys::R, EKeys::Enter};
    static_assert(UE_ARRAY_COUNT(Keys) == int(UI::Key::Launch) + 1);
    return Keys[int(Input)];
}
}

DorbitFlight::ServiceControls::Layout AFlightPilot::ServiceLayout() const
{
    using namespace DorbitFlight;
    const auto& View = Combat.View;
    const auto& Hull = ShipCatalog[View.yard.active];
    const auto& Fit = View.utilities.hulls[View.yard.active];
    const auto& Story = View.campaign.state;
    ServiceControls::Details D;
    D.campaign = bCampaign;
    D.recordings = Expedition::index(Drive.Ship.map) >= 0;
    D.forecast = bForecast;
    D.collectors = bCollectors;
    D.utilities = bUtilities;
    D.utility = UtilityIndex;
    D.docked = Drive.Ship.docked != 0;
    D.decision = JobBoard.armed;
    D.slots = Panel == EServicePanel::Lasers ? Hull.lasers : Hull.generators;
    D.openGate = View.gate.openMap() != 0;
    D.active = (Fit.fitted & (1u << UtilityIndex)) != 0;
    D.enabled = Panel == EServicePanel::Foundry ? View.foundry.enabled[ModuleIndex] != 0 :
        (Fit.enabled & (1u << UtilityIndex)) != 0;
    if (JournalPage == int32(Story.step) && Story.current())
    {
        D.delivery = Story.current()->type == Campaign::Type::Deliver;
        D.canSkip = Story.canSkip();
        D.skipArmed = ConfirmChapter == Campaign::chapter(Story.step);
    }
    if (Panel == EServicePanel::Lasers || Panel == EServicePanel::Generators)
    {
        const bool bLaser = Panel == EServicePanel::Lasers;
        const auto Preview = Comparison::propose(ownerProfile(View),bLaser,
            bLaser ? LaserIndex : GeneratorIndex,bLaser ? LaserSlot : SlotIndex,EquipmentQuantity);
        D.buy = Preview.affordable;
        D.fit = Preview.canFit();
        D.store = Preview.occupied;
    }
    if (Panel == EServicePanel::Shipyard)
    {
        const bool bOwned = View.yard.owns(ShipIndex);
        D.buy = !bOwned && View.credits >= ShipCatalog[ShipIndex].price;
        D.fit = bOwned && View.yard.active != ShipIndex;
    }
    if (Panel == EServicePanel::Engineering)
    {
        const auto Inventory = ownerProfile(View);
        const auto Item = Workshop.find(Inventory);
        D.choosePath = Item.model && !Item.grade;
        D.buy = Engineering::quote(Inventory,Workshop,View.life).ready;
        D.fit = Item.model && Item.ship == Engineering::Storage &&
            Workshop.freeSlot(Inventory,Item) != Engineering::Slots;
    }
    if (Panel == EServicePanel::Boosts)
    {
        using namespace FoundryBalance;
        constexpr uint32 Resources[] = {Emberglass, Jadesteel, Sunsteel, Violetite};
        const uint32 Resource = Resources[BoostIndex];
        for (uint32 I = 0; I < BoostCount; ++I)
        {
            const auto& Reserve = View.boosts.groups[I];
            const bool bReplace = Reserve.remaining && Reserve.resource != Resource;
            if (bReplace) D.replace |= 1 << I;
            const uint64 Total = (bReplace ? 0u : Reserve.remaining) + uint64(BoostAmount) * boostUnits(I);
            if (boostPercent(I,Resource) && BoostAmount <= View.hold[Resource] && Total <= ProfileLimit)
                D.compatible |= 1 << I;
        }
    }
    return ServiceControls::Layout(Panel,D);
}

DorbitFlight::ServiceControls::Offer AFlightPilot::ServiceOffer() const
{
    // A changed target, price or inventory invalidates any armed click.
    const auto& View = Combat.View;
    uint32 Selection = 0, Amount = 0, Option = 0;
    switch (Panel)
    {
    case EServicePanel::Lasers: Selection = LaserIndex; Amount = EquipmentQuantity; Option = LaserSlot; break;
    case EServicePanel::Generators: Selection = GeneratorIndex; Amount = EquipmentQuantity; Option = SlotIndex; break;
    case EServicePanel::Boosts: Selection = BoostIndex; Amount = BoostAmount; break;
    case EServicePanel::Cargo: Selection = CargoIndex; Amount = CargoAmount; break;
    case EServicePanel::Shipyard: Selection = ShipIndex; break;
    case EServicePanel::Galaxy: Selection = GateIndex; break;
    case EServicePanel::Foundry: Selection = ModuleIndex; Option = bForecast + 2 * bCollectors; break;
    case EServicePanel::Extras: Selection = UtilityIndex; Amount = StoredController; Option = bUtilities; break;
    case EServicePanel::Research: Selection = SkillIndex; break;
    case EServicePanel::Hunts: Selection = HuntBoard.selected; break;
    case EServicePanel::Engineering: Selection = Workshop.selected; Amount = Workshop.preview; Option = Workshop.alternate; break;
    case EServicePanel::RollCall: Selection = JobBoard.selected; break;
    case EServicePanel::Shipping: Selection = ResourceIndex; break;
    default: break;
    }
    DorbitFlight::ServiceControls::Offer Offer{uint32(Panel), View.life, View.revision, View.credits,
        View.handled, View.yard.active, Selection, Amount, Option};
    for (int32 I = 0; I < 8; ++I) Offer[9+I] = Panel == EServicePanel::Shipping ? Manifest[I] : View.hold[I];
    return Offer;
}

FKey AFlightPilot::ClickService(APlayerController& Player, bool& bShift)
{
    namespace UI = DorbitFlight::ServiceControls;
    const bool bPress = ConsoleHit >= Station::ServiceBase;
    if (Action || Weapon || Combat.View.rescue || bSaveError)
    {
        ServicePointer = {};
        return {};
    }
    if (ConsoleHit>=Station::StepLeft && ConsoleHit<=Station::StepDown)
    {
        ServicePointer={};
        const FKey Arrows[]={EKeys::Left,EKeys::Right,EKeys::Up,EKeys::Down};
        return Arrows[ConsoleHit-Station::StepLeft];
    }
    const auto Layout = ServiceLayout();
    const int32 Index = (bPress ? ConsoleHit : Console.hover)-Station::ServiceBase;
    if (bPress && Index >= 0) Menu.Play(&Player, FFlightMenu::ECue::Click);
    const bool bEquipment = Panel == EServicePanel::Lasers || Panel == EServicePanel::Generators;
    const auto Hit = bPress ? ServicePointer.press(Layout,Index,ServiceOffer(),FPlatformTime::Seconds(),bEquipment) :
        ServicePointer.release(Layout,Index,ServiceOffer());
    if (Hit.kind == UI::Kind::None) return {};
    const int32 Row = Hit.index;
    if (Hit.kind == UI::Kind::Slot)
    {
        if (Panel == EServicePanel::Lasers) LaserSlot = Row;
        else SlotIndex = Row;
    }
    if (Hit.kind == UI::Kind::Select && Hit.key != UI::Key::Three)
    {
        switch (Panel)
        {
        case EServicePanel::Lasers: LaserIndex = Row; EquipmentQuantity = 1; break;
        case EServicePanel::Generators: GeneratorIndex = Row; EquipmentQuantity = 1; break;
        case EServicePanel::Foundry: ModuleIndex = Row; Console.details=true; Console.navigating=false; break;
        case EServicePanel::Shipyard: ShipIndex = Row; break;
        case EServicePanel::Hunts: HuntBoard.selected = Row; break;
        case EServicePanel::Galaxy: GateIndex = Row; break;
        case EServicePanel::Extras: UtilityIndex = Row; break;
        case EServicePanel::Research: SkillIndex = Row; break;
        case EServicePanel::Shipping: ResourceIndex = Row; break;
        case EServicePanel::Cargo: CargoIndex = Row; CargoAmount = 1; break;
        case EServicePanel::Boosts: BoostIndex = Row; BoostAmount = 1; break;
        case EServicePanel::RollCall: JobBoard.select(Row); break;
        default: break;
        }
    }
    if (ServicePointer.drag != UI::Kind::None) ServicePointer.offer = ServiceOffer();
    bShift = Hit.shift;
    return FlightServices::Key(Hit.key);
}
