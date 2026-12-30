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
    default: return false;
    }
    return true;
}
}
