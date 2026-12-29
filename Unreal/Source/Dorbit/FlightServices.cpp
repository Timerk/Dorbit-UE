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
    const bool bPress = Player.WasInputKeyJustPressed(EKeys::LeftMouseButton);
    int32 W = 0, H = 0;
    Player.GetViewportSize(W,H);
    const double Unit = FMath::Min(W / 1920., H / 1080.);
    FVector2D Mouse;
    if (Unit <= 0. || !Player.GetMousePosition(Mouse.X,Mouse.Y) || Action || Weapon || Combat.View.rescue || bSaveError)
    {
        ServicePointer = {};
        return {};
    }
    const auto Layout = ServiceLayout();
    const int32 Index = Layout.hit(Mouse.X / Unit, Mouse.Y / Unit);
    if (bPress && Index >= 0) Menu.Play(&Player, FFlightMenu::ECue::Click);
    const bool bEquipment = Panel == EServicePanel::Lasers || Panel == EServicePanel::Generators;
    const auto Hit = bPress ? ServicePointer.press(Layout,Index,ServiceOffer(),FPlatformTime::Seconds(),bEquipment) :
        ServicePointer.release(Layout,Index,ServiceOffer());
    if (Hit.kind == UI::Kind::None) return {};
    const int32 Row = Hit.index;
    if (Hit.kind == UI::Kind::Close)
    {
        bStation = false;
        ConfirmChapter = INDEX_NONE;
        EquipmentQuantity = 1;
        bForecast = bCollectors = false;
        return {};
    }
    if (Hit.kind == UI::Kind::Page)
    {
        Panel = EServicePanel(Row);
        bForecast = bCollectors = false;
        EquipmentQuantity = 1;
        JournalPage = Combat.View.campaign.state.step;
        ConfirmChapter = INDEX_NONE;
        if (Panel == EServicePanel::RollCall)
            JobBoard.select(Combat.View.jobs.state.tracked < 0 ? JobBoard.selected : Combat.View.jobs.state.tracked);
        if (Panel == EServicePanel::Engineering) Workshop = {};
        return {};
    }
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
        case EServicePanel::Foundry: ModuleIndex = Row; break;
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

void AFlightHUD::DrawServicePointer(const AFlightPilot& Pilot, float Scale)
{
    namespace UI = DorbitFlight::ServiceControls;
    if (Pilot.Menu.Pad.bActive) return;
    const auto Layout = Pilot.ServiceLayout();
    const auto& Pointer = Pilot.ServicePointer;
    const bool bWaiting = Pilot.Action || Pilot.Weapon || Pilot.Combat.View.rescue || Pilot.bSaveError;
    auto* PC = GetOwningPlayerController();
    FVector2D Mouse;
    const int32 Hover = PC && PC->GetMousePosition(Mouse.X,Mouse.Y) ? Layout.hit(Mouse.X / Scale,Mouse.Y / Scale) : INDEX_NONE;
    const FLinearColor Ink(.008f,.022f,.036f,.97f), Tile(.018f,.059f,.088f,.97f), Ice(.27f,.84f,1.f),
        White(.91f,.96f,1.f), Amber(1.f,.62f,.21f), Muted(.44f,.56f,.62f);
    const auto Box = [&](int X, int Y, int Width, int Height, FLinearColor Color)
    {
        DrawRect(Color,X*Scale,Y*Scale,Width*Scale,Height*Scale);
    };
    const auto Text = [&](const FString& Caption, int X, int Y, int Width, FLinearColor Color)
    {
        float W = 0.f, H = 0.f;
        Canvas->TextSize(KeyFont.Get(),Caption,W,H);
        const float Size = FMath::Min(.88f, (Width-12.f) / FMath::Max(W,1.f));
        DrawText(Caption,Color,(X+(Width-W*Size)*.5f)*Scale,(Y-H*Size*.5f)*Scale,KeyFont.Get(),Size*Scale);
    };
    Box(1614,142,270,54+42*Layout.orders,Ink);
    Text(bWaiting ? TEXT("Waiting for station") : TEXT("ACTIONS"),1624,165,250,bWaiting ? Amber : Ice);
    const double Now = FPlatformTime::Seconds();
    const auto Displayed = Pilot.ServiceOffer();
    for (int32 I = 0; I < Layout.count; ++I)
    {
        const auto& B = Layout.buttons[I];
        if (B.kind == UI::Kind::Select || B.kind == UI::Kind::Slot)
        {
            const bool bSource = Pointer.drag == B.kind && Pointer.origin == B.index;
            if ((I == Hover || bSource) && !bWaiting)
            {
                Box(B.x,B.y,B.w,B.h,Ice.CopyWithNewOpacity(.14f));
                Box(B.x-5,B.y,3,B.h,bSource ? Amber : Ice);
            }
            continue;
        }
        const bool bDisabled = bWaiting || (B.kind == UI::Kind::Command && B.key == UI::Key::None);
        const bool bConfirm = Pointer.confirmed(I,Displayed,Now);
        const bool bHere = B.kind == UI::Kind::Page && B.index == int32(Pilot.Panel);
        const bool bFocus = !bDisabled && I == Hover;
        Box(B.x,B.y,B.w,B.h,bConfirm ? Amber : bFocus ? Ice : Tile);
        if (bHere) Box(B.x,B.y+B.h-3,B.w,3,Amber);
        FString Caption = UTF8_TO_TCHAR(B.text);
        if (bConfirm) Caption = TEXT("Confirm  /  ") + Caption;
        Text(Caption,B.x,B.y+B.h/2,B.w,bDisabled ? Muted : bFocus || bConfirm ? Ink : bHere ? Amber : White);
    }
    if (Pilot.Panel == EServicePanel::Lasers || Pilot.Panel == EServicePanel::Generators)
    {
        Box(1614,632,270,98,Ink);
        Text(Pointer.drag == UI::Kind::Select ? TEXT("Drop on a free slot") :
            Pointer.drag == UI::Kind::Slot ? TEXT("Drop on the model list") : TEXT("Drag to fit or store"),1624,654,250,Amber);
        Text(TEXT("Model to slot    /    Fit"),1624,682,250,White);
        Text(TEXT("Slot to list    /    Store"),1624,708,250,White);
    }
}
