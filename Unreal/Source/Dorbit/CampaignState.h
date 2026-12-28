#pragma once

#include "CampaignCatalog.h"
#include <iterator>
#include <string_view>
#include <type_traits>

namespace DorbitFlight::Campaign
{
inline constexpr int Count = int(std::size(Steps)), ChapterCount = int(std::size(Chapters));
static_assert(Count == 64 && Steps[Count - 1].site.choice);

inline constexpr int index(std::string_view id)
{
    for (int i = 0; i < Count; ++i)
        if (id == Steps[i].id) return i;
    return -1;
}

// A completed campaign remains in First Rain.
inline constexpr int chapter(int step)
{
    for (int i = ChapterCount - 1; i >= 0; --i)
        if (step >= Chapters[i].start) return i;
    return -1;
}

inline constexpr int chapterEnd(int number)
{
    if (number < 0 || number >= ChapterCount) return -1;
    return number + 1 == ChapterCount ? Count : Chapters[number + 1].start;
}

enum class Channel : std::uint8_t { Unset, Private, Public };

// One owner-only record. A zero record is a new pilot. Scans are uninterrupted
// session time and delivery consumes a full order, so neither saves a fraction.
struct State
{
    std::uint8_t step = 0, progress = 0;
    Channel channel = Channel::Unset;
    std::uint8_t reserved = 0;

    constexpr bool valid() const
    {
        if (reserved || step > Count) return false;
        if (step == Count)
            return !progress && (channel == Channel::Private || channel == Channel::Public);
        const auto& m = Steps[step];
        return channel == Channel::Unset && progress < m.required &&
            (!progress || m.type == Type::Route || m.type == Type::Kill || m.type == Type::Collect);
    }

    constexpr const Mission* current() const { return valid() && step < Count ? &Steps[step] : nullptr; }
    constexpr bool complete() const { return valid() && step == Count; }
    constexpr bool canSkip() const { return valid() && step < Chapters[2].start; }
    constexpr bool beaconLit() const { return valid() && step > BeaconStep; }
    constexpr bool operator==(State other) const
    {
        return step == other.step && progress == other.progress &&
            channel == other.channel && reserved == other.reserved;
    }
    constexpr bool operator!=(State other) const { return !(*this == other); }
};
static_assert(sizeof(State) == 4 && std::is_trivially_copyable_v<State>);

// Campaign construction only. Use the furthest pilot for a shared world.
// Arena IDs 4-6 deliberately have no hub.
inline std::array<std::uint8_t, LastLight + 1> construction(State furthest)
{
    std::array<std::uint8_t, LastLight + 1> result{};
    if (furthest.valid())
        for (int i = 0; i < furthest.step; ++i)
            if (Steps[i].site.build)
                result[Steps[i].map] = std::uint8_t(Steps[i].site.build);
    return result;
}

inline Reward remaining(State state)
{
    Reward reward;
    if (!state.canSkip()) return reward;
    const int end = chapterEnd(chapter(state.step));
    for (int i = state.step; i < end; ++i)
    {
        const auto& r = Steps[i].reward;
        reward.credits += r.credits;
        reward.research += r.research;
        for (std::size_t j = 0; j < reward.lab.size(); ++j) reward.lab[j] += r.lab[j];
    }
    return reward;
}
}
