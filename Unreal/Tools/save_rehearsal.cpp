// Private staging helper for save_rehearsal.py. Input contains only game
// values, catalog IDs and slot names. No legacy identities or file paths.
#include "../Source/Dorbit/StationRules.h"
#include <charconv>
#include <iostream>
#include <limits>

namespace Rehearsal
{
using namespace DorbitFlight;
static_assert(StationStorage::Record{}.version == 22);

struct Reader
{
    std::istream& source;

    bool tag(const char* expected)
    {
        std::string token;
        return (source >> token) && token == expected;
    }

    template<class T>
    bool number(T& target)
    {
        std::int64_t value;
        if (!(source >> value) || value < std::numeric_limits<T>::min() ||
            value > std::numeric_limits<T>::max()) return false;
        target = static_cast<T>(value);
        return true;
    }

    template<class T, std::size_t N>
    bool array(std::array<T, N>& values)
    {
        for (auto& value : values) if (!number(value)) return false;
        return true;
    }

    bool model(std::uint32_t& result)
    {
        std::string id;
        if (!(source >> id)) return false;
        result = shipModel(id);
        return result < ShipCatalog.size();
    }
};

bool foundry(Reader& in, StationProfile& p)
{
    auto& lab = p.foundry;
    if (!in.tag("foundry") || !in.number(lab.lastUtc) || !in.number(lab.fairTurn) ||
        !in.array(lab.stock)) return false;
    for (std::size_t i = 0; i < lab.level.size(); ++i)
    {
        std::uint32_t start;
        if (!in.tag("module") || !in.number(lab.level[i]) || !in.number(lab.enabled[i]) ||
            !in.number(lab.carry[i]) || !in.number(start) || !in.number(lab.finish[i])) return false;
        if (!lab.finish[i])
        {
            if (start) return false;
        }
        else if (start > lab.lastUtc || lab.finish[i] <= start ||
            lab.finish[i] - start != lab.cost(i).seconds) return false;
    }
    for (auto& queue : lab.robots)
    {
        if (!in.tag("robots") || !in.number(queue.credit) || !in.number(queue.advanced) ||
            !in.number(queue.count) || queue.count > queue.Slots) return false;
        for (unsigned i = 0; i < queue.count; ++i)
        {
            unsigned advanced;
            if (!in.number(queue.started[i]) || !in.number(advanced) || advanced > 1) return false;
            queue.advancedMask |= static_cast<std::uint16_t>(advanced << i);
        }
    }
    auto& shipment = p.shipment;
    return lab.started() && lab.valid() && in.tag("shipment") && in.number(shipment.sequence) &&
        (!shipment.sequence || (in.model(p.yard.recipient) && in.number(shipment.departure) &&
        in.number(shipment.arrival) && in.array(shipment.manifest)));
}

bool slotIndex(std::string_view slot, std::string_view prefix, unsigned limit, unsigned& index)
{
    if (slot.substr(0, prefix.size()) != prefix) return false;
    slot.remove_prefix(prefix.size());
    if (slot.empty() || slot.front() == '0') return false;
    const auto end = slot.data() + slot.size();
    const auto parsed = std::from_chars(slot.data(), end, index);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !index || index > limit) return false;
    --index;
    return true;
}

// Count every instance once. The active loadout is moved from staging only
// after all ships are fitted, so installed gear stays in the global totals.
bool item(Reader& in, StationProfile& p, std::array<unsigned, ShipCatalog.size()>& extras)
{
    std::string id, location, slot, path;
    unsigned enabled, level, pulse;
    if (!in.tag("item") || !(in.source >> id >> location >> slot) ||
        !in.number(enabled) || enabled > 1 ||
        !in.number(level) || level > Engineering::MaxLevel || !(in.source >> path) ||
        (level == 0) != (path == "-") || !in.number(pulse) || pulse > 2 ||
        (pulse && id != "ammo-cpu")) return false;
    const auto model = shipModel(location);
    const bool stored = location == "-";
    const bool spending = id == "ammo-cpu" || id == "generator-cpu";
    if (!enabled && !spending && id != "repair-auto") return false;
    if (stored)
    {
        if (slot != "-") return false;
    }
    else if (!p.yard.owns(model)) return false;
    const auto ship = stored ? Waymark : model;
    const auto& spec = ShipCatalog[ship];
    auto& fit = p.yard.parked[ship];
    unsigned index = 0;
    const auto gradeCopy = [&](bool weapon, unsigned itemId)
    {
        if (!level) return true;
        const auto code = Engineering::modelId(weapon, itemId);
        const bool alternate = path == Engineering::path(code, true);
        if (!alternate && path != Engineering::path(code, false)) return false;
        const auto grade = level + (alternate ? Engineering::MaxLevel : 0);
        if (stored) ++p.engineering.stored[code - 1][grade - 1];
        else
        {
            auto& grades = p.engineering.fitted[ship];
            (weapon ? grades.lasers : grades.generators)[index] = std::uint8_t(grade);
        }
        return true;
    };
    static constexpr std::string_view lasers[]{"laser", "mp-1", "lf-2", "lf-3", "lf-4"};
    static_assert(std::size(lasers) == LaserCatalog.size());
    for (unsigned i = 0; i < std::size(lasers); ++i)
    {
        if (id != lasers[i]) continue;
        ++(i ? p.bay.owned[i - 1] : p.owned);
        if (!stored)
        {
            if (!slotIndex(slot, "laser", spec.lasers, index) || fit.lasers[index]) return false;
            fit.lasers[index] = i + 1;
        }
        return gradeCopy(true, i + 1);
    }
    for (unsigned i = 0; i < GeneratorCatalog.size(); ++i)
    {
        if (id != GeneratorCatalog[i].id) continue;
        ++p.generators.owned[i];
        if (!stored)
        {
            if (!slotIndex(slot, "generator", spec.generators, index) ||
                fit.generators[index] != Generators::Empty) return false;
            fit.generators[index] = i;
        }
        return gradeCopy(false, i);
    }
    if (level) return false;
    if (id == "hst-1" || id == "hst-2")
    {
        const unsigned rack = id == "hst-1" ? 1 : 2;
        ++p.arms.owned[rack - 1];
        if (stored) return true;
        if (slot != "launcher1" || fit.rack) return false;
        fit.rack = rack;
        return true;
    }
    static constexpr std::string_view models[]{
        "rep-1", "rep-2", "repair-auto", "cargo-expander", "slot-cpu-1", "ammo-cpu", "generator-cpu"};
    static_assert(std::size(models) == 3 + Utilities::Catalog.size());
    const auto found = std::find(std::begin(models), std::end(models), id);
    if (found == std::end(models)) return false;
    const auto extra = unsigned(found - std::begin(models));
    if (extra < 3) ++p.kit.owned[extra];
    else ++p.utilities.owned[extra - 3];
    if (stored)
    {
        Utilities::store(p.controllers, extra, enabled, pulse);
        return true;
    }
    // Godot saves explicit slots, including holes. Junction can appear
    // after either occupant in the ledger. Validate capacity after all items.
    if (!slotIndex(slot, "extra", spec.extras + 2, index) || (extras[ship] & (1u << index))) return false;
    extras[ship] |= 1u << index;
    auto& utilities = p.utilities.hulls[ship];
    const unsigned bit = extra < 2 ? unsigned(Utilities::Robot) :
        extra == 2 ? unsigned(Utilities::Watchdog) : 1u << (extra - 3);
    if (utilities.occupied(fit.robot, fit.controller) & bit) return false;
    if (index >= spec.extras) utilities.expanded |= std::uint8_t(bit);
    if (extra >= 3)
    {
        utilities.fitted |= std::uint8_t(bit);
        if (spending && enabled) utilities.enabled |= std::uint8_t(bit);
        if (bit == Utilities::Ammo) utilities.pulse = std::uint8_t(pulse);
    }
    else if (extra == 2)
    {
        fit.controller = 1;
        fit.enabled = enabled;
    }
    else fit.robot = extra + 1;
    return true;
}

bool hunts(Reader& in, StationProfile& p)
{
    unsigned count;
    if (!in.tag("hunts") || !in.number(count) || count > Hunts::Limit) return false;
    // Godot accepts hunts outside the equipment sequence. Allocate local IDs
    // from the latest revision down, reserving any shipment's sequence.
    p.revision = (std::max)(p.revision, count + unsigned(p.shipment.sequence != 0));
    auto sequence = p.revision;
    for (unsigned i = 0; i < count; ++i)
    {
        std::string target;
        auto& run = Hunts::at(p, i);
        if (!in.tag("hunt") || !(in.source >> target) || !in.number(run.progress) ||
            !in.number(run.required) || !in.number(run.reward) || !in.number(run.research)) return false;
        const auto offer = std::find_if(std::begin(Hunts::Offers), std::end(Hunts::Offers),
            [&](const auto& entry) { return target == entry.target().model; });
        if (offer == std::end(Hunts::Offers)) return false;
        p.hunts.species[i] = offer->species;
        if (sequence == p.shipment.sequence) --sequence;
        run.run = sequence--;
    }
    return Hunts::valid(p);
}

const char* convert(std::istream& source, ProfileKind& kind, StationProfile& p)
{
    Reader in{source};
    p = {};
    std::string format, mode;
    if (!(source >> format >> mode) || (format != "rehearsal-v22" && format != "rehearsal-v21") ||
        (mode != "guest" && mode != "server") ||
        !in.number(p.credits) || !in.number(p.revision) || !in.number(p.premium) || p.premium > 1) return "pilot";
    kind = mode == "guest" ? ProfileKind::Offline : ProfileKind::Server;
    if (!in.tag("ammo") || !in.number(p.ammo) || !in.array(p.arms.pulse) ||
        !in.array(p.arms.rockets)) return "ammunition";
    for (std::size_t i = 0; i < p.gates.gates.size(); ++i)
    {
        auto& stock = p.gates.gates[i];
        unsigned signal;
        if (!in.tag("gate") || !in.tag(GalaxyGates::Catalog[i].key) || !in.number(stock.parts) ||
            !in.number(signal) || !in.number(stock.progress)) return "gate stock";
        stock.signal = static_cast<GalaxyGates::SignalState>(signal);
    }
    if (!p.gates.valid()) return "gate progress";
    auto& chart = p.expedition;
    if (!in.tag("expedition") || !in.number(chart.signals) || !in.number(chart.archive) ||
        !in.array(chart.legs) || !in.array(chart.repairs) || !in.number(chart.memories) || !chart.valid()) return "expedition";
    if (!in.tag("research") || !in.number(p.points) || !in.number(p.skills.resets) ||
        !in.array(p.skills.levels) || !p.skills.valid()) return "research";
    unsigned channel;
    if (!in.tag("story") || !in.number(p.campaign.step) || !in.number(p.campaign.progress) ||
        !in.number(channel) || channel > 2) return "story";
    p.campaign.channel = static_cast<Campaign::Channel>(channel);
    if (!p.campaign.valid()) return "campaign progress or ending";
    if (!in.tag("jobs") || !in.number(p.jobs.tracked) || !in.array(p.jobs.steps) ||
        !in.array(p.jobs.endings) || !p.jobs.valid()) return "Roll Call";
    unsigned initialized;
    if (!in.tag("industry") || !in.number(initialized) || initialized > 1 ||
        (initialized && !foundry(in, p))) return "Foundry stock, clock, carry, robots or build timing";

    auto& yard = p.yard;
    yard.owned = 0;
    unsigned count;
    if (!in.tag("fleet") || !in.model(yard.active) || !in.number(count) ||
        count > ShipCatalog.size()) return "fleet";
    for (unsigned i = 0; i < count; ++i)
    {
        std::uint32_t ship;
        if (!in.tag("ship") || !in.model(ship) || yard.owns(ship)) return "unknown or duplicate hull";
        yard.owned |= 1u << ship;
        auto& fit = yard.parked[ship];
        if (!in.array(fit.cargo)) return "cargo";
        for (auto& group : fit.boosts.groups)
            if (!in.number(group.resource) || !in.number(group.remaining) ||
                !in.number(group.elapsed)) return "boost";
        if (!fit.boosts.valid(p.revision)) return "boost or revision";
    }
    if (!yard.owns(Waymark) || !yard.owns(yard.active) || !yard.owns(yard.recipient))
        return "missing Waymark, active hull or shipment recipient";
    p.owned = 0;
    p.generators.owned.fill(0);
    std::array<unsigned, ShipCatalog.size()> extras{};
    if (!in.tag("items") || !in.number(count)) return "inventory";
    for (unsigned i = 0; i < count; ++i)
        if (!item(in, p, extras)) return "item model, specialization, location or conflicting slot";
    if (!p.shipment.valid(p.revision, shipHold(p, yard.recipient), p.foundry.lastUtc))
        return "shipment timing, capacity or sequence";
    ShipyardDetail::install(p, yard.parked[yard.active]);
    yard.parked[yard.active] = {};
    // Check the original revision budget before allocating local hunt IDs.
    if (!p.valid()) return "UE profile constraints (hold size or revision budget)";
    if (!hunts(in, p)) return "hunt board";
    if (!in.tag("end") || (source >> std::ws).peek() != std::char_traits<char>::eof()) return "trailing data";
    return nullptr;
}
}

int main()
{
    using namespace DorbitFlight;
    StationProfile profile, loaded;
    ProfileKind kind{};
    if (const auto* reason = Rehearsal::convert(std::cin, kind, profile))
    {
        std::cerr << "invalid or unsupported " << reason << '\n';
        return 1;
    }
    const ProfileFile file{"converted.profile", kind};
    if (file.create(profile) != StationResult::Ok || file.load(loaded) != StationResult::Ok ||
        std::memcmp(&profile, &loaded, sizeof(profile)) != 0)
    {
        std::cerr << "profile creation or read-back failed\n";
        return 2;
    }
    return 0;
}
