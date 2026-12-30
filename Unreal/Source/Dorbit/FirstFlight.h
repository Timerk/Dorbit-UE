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
    bool CanTrade(bool Connected, bool Docked, bool Busy, bool Rescue) const
    {
        return Stage == EStage::Ready && Connected && Docked && !Busy && !Rescue;
    }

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

    struct Opportunity
    {
        int Sector = 0;
        bool Plotted = false, Guided = false, CruiseReady = true;
        bool Locked = false, Single = false, Rack = false, Loaded = false, CanEvade = false;
    };

    static unsigned Lesson(int Step, const Opportunity& Now)
    {
        namespace Story = DorbitFlight::Campaign;
        using Story::index;
        if (Step < 0 || Step >= Story::Count) return 0;
        const auto& Task = Story::Steps[Step];
        if (Task.map >= 0 && Task.map != Now.Sector) return 0;
        if (Step == index("comms_check")) return Bit(Steer) | Bit(Thrust) | Bit(Strafe);
        if (Step == index("survey_run")) return Now.Guided ? 0 : Bit(Now.Plotted ? Course : Map);
        if (Step == index("ring_scan")) return Bit(Climb) | Bit(Layout);
        if (Step == index("dead_air")) return Now.CruiseReady && !Now.Guided ? Bit(Cruise) : 0;
        if (Step == index("thread_the_eye")) return Bit(Journal);
        if (!Now.Locked || Step == index("first_contact") ||
            (Task.type != Story::Type::Kill && !Task.site.intercept)) return 0;
        if (Now.Rack) return Bit(Now.Loaded ? Fire : Load);
        if (Step == index("heavier_resistance"))
            return Now.Single ? Bit(Rocket) : Now.CanEvade ? Bit(Evade) : 0;
        return 0;
    }

    void FinishLesson()
    {
        Finished |= Showing;
        if (Showing & (Bit(Load) | Bit(Fire))) Finished |= Bit(Load) | Bit(Fire);
    }

    void Teach(int Step, unsigned Eligible, unsigned Used, float Seconds)
    {
        // Closing a lesson by losing the opportunity also consumes its one
        // appearance. Load and fire are two states of the same lesson.
        if (Step != Mission || Showing != Eligible)
        {
            FinishLesson();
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
            FinishLesson();
            Showing = 0;
        }
    }
};
