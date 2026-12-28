#pragma once

#include "AssaultState.h"
#include "CoreMinimal.h"

namespace DorbitFlight::Assault
{
inline FString headline(const View& view)
{
    if (view.frozen) return TEXT("M1    /    Defense paused");
    switch (view.phase)
    {
    case Phase::Warning:
        if (view.holding) return FString::Printf(TEXT("M1    /    Launch in %d s or fleet withdraws"), int(view.seconds));
        return FString::Printf(TEXT("Outpost 01    /    Fleet inbound in %d s"), int(view.seconds));
    case Phase::Interval:
        return FString::Printf(TEXT("M1    /    Wave %d in %d s    /    %s"), int(view.wave + 1), int(view.seconds),
            view.credited & (1u << (view.wave - 1)) ? TEXT("Credit earned") : TEXT("Regroup"));
    case Phase::Fighting:
        if (view.stage == Stage::Barrier)
            return FString::Printf(TEXT("Harbinger barrier    /    Destroy %d drones"), int(view.escorts));
        if (view.stage == Stage::Shield) return TEXT("M1    /    Break the Harbinger shield");
        if (view.stage == Stage::Exposed) return TEXT("M1    /    Harbinger exposed    /    Hit the hull");
        return FString::Printf(TEXT("M1    /    Defend emitters    /    Wave %d of 4    /    %d left"),
            int(view.wave), int(view.left));
    case Phase::Idle:
        return FString::Printf(TEXT("M1 relay jammed    /    Repairs or %d s"), int(view.jam));
    default:
        break;
    }
    const auto paid = reward(view.credited, view.phase == Phase::Victory);
    FString text = view.phase == Phase::Victory ? TEXT("Outpost 01 held") :
        view.phase == Phase::Defeat ? TEXT("Emitters lost    /    M1 relay jammed") : TEXT("Fleet withdrew");
    if (paid.credits) text += FString::Printf(TEXT("    +%u CR"), paid.credits);
    if (paid.research) text += FString::Printf(TEXT("    +%u RP    +%u Pulse IV"), paid.research, paid.rounds);
    return text;
}

inline FString strengths(const View& view)
{
    FString text;
    for (int i = 0; i < 3; ++i)
    {
        if (i) text += TEXT("     ");
        if (view.lanes & (1u << i)) text += TEXT("> ");
        text += UTF8_TO_TCHAR(Emitters[i].name);
        text += FString::Printf(TEXT(" %d%%"), int(view.jam ? view.repaired[i] : view.integrity[i]));
    }
    return text;
}
}
