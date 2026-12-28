// Reference fixtures from Dorbit 8f50b76e, skylab_test.gd:check_forecasts.
#include "../Unreal/Source/Dorbit/FoundryForecast.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace DorbitFlight;
using namespace DorbitFlight::FoundryBalance;

void require(bool passed, const char* expression, int line)
{
    if (passed) return;
    std::fprintf(stderr, "foundry_forecast.cpp:%d failed: %s\n", line, expression);
    std::exit(1);
}
#define REQUIRE(expression) require((expression), #expression, __LINE__)

FoundryForecast forecast(const Foundry& lab)
{
    const auto original = lab;
    FoundryForecast plan;
    REQUIRE(plan.calculate(lab));
    REQUIRE(!std::memcmp(&original, &lab, sizeof(lab)));
    auto expected = original;
    for (unsigned hour = 0; hour <= 24; ++hour)
    {
        REQUIRE(expected.advance(original.lastUtc + hour * 3600));
        for (std::size_t i = 0; i < lab.stock.size(); ++i)
            REQUIRE(plan.rows[i].hourly[hour] == expected.stock[i]);
    }
    for (std::size_t i = 0; i < lab.stock.size(); ++i)
    {
        const auto& row = plan.rows[i];
        REQUIRE(lab.stock[i] + row.made == expected.stock[i] + row.used);
    }
    REQUIRE(plan.finalPower.missing == expected.power().missing);
    REQUIRE(plan.finalCapacity == expected.capacities());
    return plan;
}

int main()
{
    Foundry lab;
    FoundryForecast plan;
    REQUIRE(!plan.calculate(lab));
    REQUIRE(lab.advance(0));
    const auto initial = lab;
    plan = forecast(lab);
    const auto& rows = plan.rows;
    REQUIRE(rows[Cinderite].full == 878 * 60 && rows[Cinderite].empty == -1);
    REQUIRE(rows[Cinderite].limit() == FoundryForecast::Space);
    REQUIRE(rows[Sunsteel].limit() == FoundryForecast::Unlimited);
    REQUIRE(rows[Frostspar].used == 10 * (rows[Emberglass].made + rows[Jadesteel].made));
    REQUIRE(plan.virtualUsed == rows[Sunsteel].made && plan.virtualUsed > 0);
    REQUIRE(!rows[Chalksalt].made && !rows[Chalksalt].used);
    REQUIRE(plan.advice(lab, Sunsteel) == "No lasting shortage expected.");
    lab.enabled[Storage] = 0;
    plan = forecast(lab);
    REQUIRE(plan.advice(lab, Cinderite).find("then upgrade Storage") != std::string::npos);

    lab.enabled = {1, 1};
    lab.enabled[SunRefinery] = 1;
    lab.stock = {0, 0, 0, 100, 100, 2};
    plan = forecast(lab);
    REQUIRE(rows[Chalksalt].empty == 1200 && rows[Sunsteel].made == 2 && !plan.virtualUsed);
    REQUIRE(rows[Sunsteel].limit() == Chalksalt);
    REQUIRE(plan.advice(lab, Sunsteel) == "Switch on Catalyst.");
    lab.enabled[Catalyst] = 1;
    lab.stock = {0, 0, 0, 8, 9};
    plan = forecast(lab);
    REQUIRE(!rows[Sunsteel].made && rows[Sunsteel].blocked[Emberglass] && rows[Sunsteel].blocked[Jadesteel]);
    REQUIRE(!rows[Sunsteel].blocked[Chalksalt]);
    REQUIRE(plan.advice(lab, Sunsteel) == "Switch on Emberglass Refinery and Jadesteel Refinery.");

    lab = initial;
    lab.enabled[FrostCollector] = 0;
    plan = forecast(lab);
    REQUIRE(rows[Frostspar].empty == 3600 && rows[Emberglass].made == 60);
    REQUIRE(rows[Emberglass].limit() == Frostspar);
    REQUIRE(plan.advice(lab, Emberglass) == "Switch on Frostspar Collector.");
    lab.stock[Frostspar] += 5;
    plan = forecast(lab);
    REQUIRE(rows[Frostspar].empty == -1 && rows[Frostspar].low == 3600);
    lab.enabled[Solar] = 0;
    plan = forecast(lab);
    REQUIRE(!rows[Limespar].made && plan.finalPower.missing[LimeCollector]);
    REQUIRE(plan.advice(lab, Limespar).find("Switch on Solar") != std::string::npos);

    // Completing a job does not switch a disabled module back on.
    std::uint32_t wallet = 10000;
    lab.level[Basic] = 2;
    REQUIRE(lab.command(FoundryAction::Upgrade, Solar, wallet, 0) == FoundryResult::Ok);
    REQUIRE(lab.command(FoundryAction::Upgrade, FrostCollector, wallet, 0) == FoundryResult::Ok);
    plan = forecast(lab);
    REQUIRE(plan.advice(lab, Limespar).find("Switch on Solar") != std::string::npos);
    REQUIRE(plan.advice(lab, Frostspar) == "Switch on Frostspar Collector.");

    // Both refineries reach their output target on the minutes when
    // Frostspar hits zero. Only Cinderite and Limespar limit output.
    lab = initial;
    lab.level[Basic] = lab.level[Solar] = lab.level[Storage] = 3;
    lab.level[EmberRefinery] = lab.level[JadeRefinery] = 3;
    plan = forecast(lab);
    REQUIRE(plan.advice(lab, Cinderite).find("Emberglass needs more Cinderite") != std::string::npos);
    REQUIRE(!rows[Emberglass].blocked[Frostspar] && !rows[Jadesteel].blocked[Frostspar]);
    REQUIRE(plan.advice(lab, Frostspar).find("Frostspar runs out") != std::string::npos);

    lab = initial;
    lab.level[Basic] = 5;
    lab.level[Storage] = 3;
    lab.level[CinderCollector] = 2;
    REQUIRE(lab.command(FoundryAction::Upgrade, CinderCollector, wallet, 0) == FoundryResult::Ok);
    REQUIRE(forecast(lab).finalPower.missing[VioletRefinery] == 2);
    REQUIRE(lab.command(FoundryAction::Upgrade, VioletRefinery, wallet, 0) == FoundryResult::Ok);
    plan = forecast(lab);
    REQUIRE(plan.advice(lab, Violetite).find("8 more power. Upgrade Solar") != std::string::npos);

    lab = initial;
    lab.level.fill(3);
    lab.level[Solar] = lab.level[Transport] = 1;
    REQUIRE(lab.command(FoundryAction::Upgrade, Solar, wallet, 0) == FoundryResult::Ok);
    plan = forecast(lab);
    REQUIRE(plan.advice(lab, Violetite).find("21 more power. Reduce demand") != std::string::npos);
    lab.level[Solar] = 3;
    lab.finish[Solar] = 0;
    lab.level[Storage] = 1;
    REQUIRE(lab.command(FoundryAction::Upgrade, Storage, wallet, 0) == FoundryResult::Ok);
    plan = forecast(lab);
    REQUIRE(plan.advice(lab, Cinderite).find("Free space even after Storage reaches level 2") != std::string::npos);

    lab = initial;
    lab.stock[Cinderite] = 9999;
    REQUIRE(lab.advance(37));
    REQUIRE(forecast(lab).rows[Cinderite].full == 23);
    lab.level[Basic] = 2;
    REQUIRE(lab.command(FoundryAction::Upgrade, Storage, wallet, 37) == FoundryResult::Ok);
    REQUIRE(lab.command(FoundryAction::Upgrade, LimeCollector, wallet, 37) == FoundryResult::Ok);
    REQUIRE(forecast(lab).rows[Limespar].hourly.back() > 10000);

    // At an exact boundary the old storage limit still applies to that settlement.
    lab = initial;
    lab.level[Basic] = 2;
    REQUIRE(lab.command(FoundryAction::Upgrade, Storage, wallet, 0) == FoundryResult::Ok);
    lab.stock[Cinderite] = 9960;
    plan = forecast(lab);
    REQUIRE(rows[Cinderite].full == 120 && plan.finalCapacity[Cinderite] == 20000);
    REQUIRE(lab.advance(UINT32_MAX, 50000));
    REQUIRE(!plan.calculate(lab));
}
