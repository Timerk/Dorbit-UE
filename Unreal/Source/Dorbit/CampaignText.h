#pragma once

#include "CampaignState.h"
#include "SectorRoutes.h"
#include "FoundryBalance.h"
#include <cmath>
#include <string>

namespace DorbitFlight::Campaign
{
inline std::string objective(State state, double scanSeconds = 0.)
{
    const auto* m = state.current();
    if (!m) return state.complete() ? "Story complete." : "";
    std::string text = m->objective;
    const bool scanning = m->type == Type::Scan;
    if (scanning || m->required > 1)
    {
        const auto progress = scanning ?
            std::uint32_t(std::fmin(m->required, std::fmax(0., scanSeconds))) : state.progress;
        text += "  " + std::to_string(progress) + " / " + std::to_string(m->required);
        if (scanning) text += " s";
    }
    return text;
}

// The connected triangle M2/M3/M4 has one exit to M1 and one to M5.
// Arenas can only return to M1.
inline int firstHop(int from, int to)
{
    if (!SectorRoutes::find(std::uint32_t(to))) return -1;
    if (from >= 4 && from <= 6) return 0;
    const auto* gate = SectorRoutes::firstHop(std::uint32_t(from), std::uint32_t(to));
    return gate ? int(gate->destination) : -1;
}

// Keep action IDs in the catalogue. The caller supplies current key labels.
template<class Binding>
inline std::string hint(const Mission& m, int sourceMap, Binding binding)
{
    std::string text = m.hint;
    const int hop = firstHop(sourceMap, m.map);
    if (hop >= 0)
    {
        auto code = [](int map) { return "M" + std::to_string(map == LastLight ? 5 : map + 1); };
        text = "On {sector_map}, select " + code(m.map) +
            " in Connected maps. Fly within 50 m of the " + code(hop) + " gate.";
    }
    std::size_t start = 0;
    while ((start = text.find('{', start)) != std::string::npos)
    {
        const auto end = text.find('}', start);
        if (end == std::string::npos) break;
        const std::string label(binding(text.substr(start + 1, end - start - 1)));
        text.replace(start, end - start + 1, label);
        start += label.size();
    }
    return text;
}

inline std::string rewardText(const Reward& reward)
{
    auto digits = std::to_string(reward.credits);
    for (auto i = digits.size(); i > 3; i -= 3) digits.insert(i - 3, ",");
    std::string text = "+" + digits + " CR";
    if (reward.research)
        text += " and +" + std::to_string(reward.research) +
            (reward.research == 1 ? " research point" : " research points");
    bool any = false;
    for (std::size_t i = 0; i < reward.lab.size(); ++i)
    {
        if (!reward.lab[i]) continue;
        text += any ? ", " : " and ";
        text += FoundryResourceNames[i];
        text += " x" + std::to_string(reward.lab[i]);
        any = true;
    }
    if (any) text += " in Foundry";
    return text;
}

inline std::string debrief(const Mission& m, State state)
{
    std::string prefix;
    if (m.site.choice && state.complete())
        prefix = state.channel == Channel::Private ?
            "A private line opens. A woman answers on the fourth ring. For a while, neither of them can speak. Then they start laughing.\n" :
            "On the open channel, ships fall silent for the roll call. At every name, someone on the station answers, Here.\n";
    return prefix + m.done;
}

inline std::string transmission(const Mission& m)
{
    return std::string(m.contact.call) + ": " + m.briefing;
}

inline std::string progressNotice(State before, State after)
{
    const auto* m = before.current();
    if (!m || !after.valid() || after.step != before.step + 1) return {};
    return std::string(" ") + m->title + " complete: " + rewardText(m->reward) + ".";
}

struct Line
{
    const Contact* contact = nullptr;
    std::string text;
};

// Use only for a single step completion. For a skip or initial inventory,
// show the new mission's transmission instead.
inline std::array<Line, 2> completionLines(State after)
{
    std::array<Line, 2> lines{};
    if (!after.valid() || !after.step) return lines;
    const auto& m = Steps[after.step - 1];
    const auto* next = after.current();
    lines[0] = {&m.contact, debrief(m, after) + " " + rewardText(m.reward) + "."};
    auto& closing = lines[0].text;
    if (!next || Chapters[chapter(after.step)].start == after.step)
        closing += std::string(" ") + Chapters[chapter(after.step - 1)].title + " complete.";
    if (next)
    {
        if (&next->contact == &m.contact) closing += std::string("\n") + next->briefing;
        else lines[1] = {&next->contact, next->briefing};
    }
    return lines;
}

inline std::string completionNotice(State after)
{
    std::string text;
    for (const auto& line : completionLines(after))
    {
        if (!line.contact) break;
        if (!text.empty()) text += "\n";
        text += std::string(line.contact->call) + ": " + line.text;
    }
    return text;
}
}
