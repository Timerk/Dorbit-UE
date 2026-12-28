#pragma once

#include "CampaignState.h"

// Presentation state belongs to one flight session. A trip back to the main
// menu, or temporarily parking the guest, must not restart the launch sequence.
struct FFirstFlight
{
    enum class EStage { Fresh, Berthing, Ready, Unavailable, Departing, Flying };
    EStage Stage = EStage::Fresh;
    int Row = 0;

    bool InConsole() const { return Stage != EStage::Fresh && Stage != EStage::Flying; }
    bool Begin(bool Docked)
    {
        if (Stage != EStage::Fresh) return false;
        Stage = Docked ? EStage::Ready : EStage::Berthing;
        return !Docked;
    }

    // Only call after the outstanding station order is acknowledged. A
    // service-panel launch and the primary button share this transition.
    bool Observe(bool Docked)
    {
        if (!InConsole()) return false;
        if (Docked) Stage = EStage::Ready;
        else if (Stage == EStage::Berthing) Stage = EStage::Unavailable;
        else if (Stage != EStage::Unavailable) Stage = EStage::Flying;
        return Stage == EStage::Flying;
    }

    // Indices into the generated Godot control rows. Keep timings and input
    // progress local to the pilot, independent of mission rewards and saves.
    enum ERow { Steer, Thrust, Strafe, Map, Course, Climb, Layout, Evade, Rocket, Load, Fire, Cruise, Journal, Count };
    static_assert(Count == std::size(DorbitFlight::Campaign::Controls));
    static constexpr unsigned Bit(int Index) { return 1u << Index; }
    unsigned Showing = 0, Practised = 0, Finished = 0;
    float Remaining = 0;
    int Mission = -1;

    static unsigned Lesson(int Step, bool Locked, bool Single, bool Rack, bool Loaded, bool CanEvade)
    {
        using DorbitFlight::Campaign::index;
        if (Step == index("comms_check")) return Bit(Steer) | Bit(Thrust) | Bit(Strafe);
        if (Step == index("survey_run")) return Bit(Map) | Bit(Course);
        if (Step == index("ring_scan")) return Bit(Climb) | Bit(Layout);
        if (Step == index("heavier_resistance"))
        {
            if (!Locked) return 0;
            return (Single ? Bit(Rocket) : 0) | (Rack ? Bit(Loaded ? Fire : Load) : 0) |
                (CanEvade ? Bit(Evade) : 0);
        }
        if (Step == index("dead_air")) return Bit(Cruise);
        if (Step == index("thread_the_eye")) return Bit(Journal);
        return 0;
    }

    void Teach(int Step, unsigned Eligible, unsigned Used, float Seconds)
    {
        if (Step != Mission)
        {
            Mission = Step;
            Showing = Practised = 0;
            Remaining = 0;
        }
        const unsigned Next = Eligible & ~Finished;
        if (!Next)
        {
            Showing = 0;
            return;
        }
        if (Next & ~Showing) Remaining = 12.f;
        Showing = Next;
        Practised |= Used & Showing;
        if ((Practised & Showing) == Showing && Remaining > 1.5f) Remaining = 1.5f;
        Remaining -= Seconds;
        if (Remaining <= 0)
        {
            Finished |= Showing;
            Showing = 0;
        }
    }
};
