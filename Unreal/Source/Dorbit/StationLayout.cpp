#include "StationConsole.h"

namespace Station
{
void shippingControls(LayoutMap map);
void forecastControls(LayoutMap map);
void cargoControls(LayoutMap map);
void boostsControls(LayoutMap map);
void armoryControls(LayoutMap map);
void extrasControls(LayoutMap map);
void engineeringControls(LayoutMap map);
void researchControls(LayoutMap map);
void huntsControls(LayoutMap map);
void galaxyControls(LayoutMap map);
void servicesControls(LayoutMap map);
void rollcallControls(LayoutMap map);
void campaignControls(LayoutMap map);

bool pageControls(LayoutMap Map)
{
    switch (Map.state.id)
    {
    case int(Panel::Foundry): foundryControls(Map); break;
    case Forecast: forecastControls(Map); break;
    case Robots: robotControls(Map); break;
    case int(Panel::Shipping): shippingControls(Map); break;
    case int(Panel::Cargo): cargoControls(Map); break;
    case int(Panel::Boosts): boostsControls(Map); break;
    case int(Panel::Armory): armoryControls(Map); break;
    case int(Panel::Extras): extrasControls(Map); break;
    case int(Panel::Engineering): engineeringControls(Map); break;
    case int(Panel::Research): researchControls(Map); break;
    case int(Panel::Hunts): huntsControls(Map); break;
    case int(Panel::Galaxy): galaxyControls(Map); break;
    case int(Panel::Services): servicesControls(Map); break;
    case int(Panel::RollCall): rollcallControls(Map); break;
    case int(Panel::Journal): campaignControls(Map); break;
    default: return false;
    }
    return true;
}
}
