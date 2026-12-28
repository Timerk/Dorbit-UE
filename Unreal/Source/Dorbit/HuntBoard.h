#pragma once

#include "MapOneContacts.h"
#include "SectorRoutes.h"
#include <algorithm>
#include <iterator>

namespace DorbitFlight::Hunts
{
// Dorbit 8f50b76e, hunting_contracts.gd. Offer order also determines
// payment priority when several completed runs compete for wallet space.
struct Offer
{
    Species species;
    std::uint32_t map, required, reward, research;

    constexpr const ContactStats& target() const { return ContactCatalog[std::uint32_t(species)]; }
};

inline constexpr Offer Offers[] = {
    {Species::Scout,      0, 3,    900, 1},
    {Species::Sentinel,   0, 2,   4500, 2},
    {Species::Heavy,      0, 1,  30000, 4},
    {Species::Skirmisher, 1, 4,   6000, 2},
    {Species::Raider,     1, 2,  10500, 3},
    {Species::Marauder,   2, 4,  18000, 3},
    {Species::Warden,     2, 2,  31000, 4},
    {Species::Ravager,    3, 3,  42000, 4},
    {Species::Overlord,   3, 2,  60000, 5},
    {Species::Needle,     SectorRoutes::LastLight, 3,  72000, 5},
    {Species::Grafter,    SectorRoutes::LastLight, 2,  85000, 5},
    {Species::Custodian,  SectorRoutes::LastLight, 1, 100000, 6}
};
constexpr int Count = int(std::size(Offers)), Limit = 3;
constexpr bool listed(Species species)
{
    for (const auto& entry : Offers)
        if (entry.species == species) return true;
    return false;
}

constexpr bool validOffers()
{
    for (int i = 0; i < Count; ++i)
    {
        const auto& entry = Offers[i];
        const auto* roster = sectorContacts(entry.map);
        if (!roster || unsigned(entry.species) >= std::size(ContactCatalog)) return false;
        bool found = false;
        for (const auto& contact : *roster) found |= contact.species == entry.species;
        if (!found) return false;
        for (int j = 0; j < i; ++j)
            if (Offers[j].species == entry.species) return false;
    }
    return true;
}
static_assert(validOffers() && Offers[1].species == Species::Sentinel);
static_assert(unsigned(StationAction::AcceptOffer) + Count == unsigned(StationAction::AbandonOffer));
static_assert(unsigned(StationAction::AbandonOffer) + Count - 1 == unsigned(StationAction::LastOffer));

constexpr const Offer& offer(StationAction action)
{
    if (action == StationAction::AcceptHunt || action == StationAction::AbandonHunt) return Offers[1];
    const auto first = acceptHunt(action) ? StationAction::AcceptOffer : StationAction::AbandonOffer;
    return Offers[unsigned(action) - unsigned(first)];
}

// The accepting station revision is the run ID. Keep the agreed terms
// across balance changes, including old completed runs awaiting payment.
struct Run
{
    std::uint32_t run = 0, progress = 0, required = 0, reward = 0, research = 0;

    bool ready() const { return run && progress == required; }
    bool valid(std::uint32_t revision) const
    {
        if (!run) return !progress && !required && !reward && !research;
        return run <= revision && required >= 1 && required <= 1000 && progress <= required &&
            reward >= 1 && reward <= ProfileLimit && research <= 1000;
    }
};

// Slot zero keeps its five words in place on disk and on the wire. Append
// these fields to both records. Zero-initialized species means Sentinel,
// so a v2-v15 hunt needs no translation or recalculation of its terms.
struct Slots
{
    std::array<Species, Limit> species{};
    std::array<Run, Limit - 1> more{};
};
static_assert(unsigned(Species::Sentinel) == 0 && sizeof(Run) == 20 && sizeof(Slots) == 52);

template<class Owner>
inline auto& at(Owner& owner, int index)
{
    return index ? owner.hunts.more[index - 1] : owner.hunt;
}

template<class Owner>
inline auto find(Owner& owner, Species species) -> decltype(&owner.hunt)
{
    for (int i = 0; i < Limit; ++i)
        if (owner.hunts.species[i] == species && at(owner, i).run) return &at(owner, i);
    return nullptr;
}

template<class Owner>
inline int count(const Owner& owner)
{
    int active = 0;
    for (int i = 0; i < Limit; ++i) active += at(owner, i).run != 0;
    return active;
}

template<class Owner>
inline bool valid(const Owner& owner)
{
    for (int i = 0; i < Limit; ++i)
    {
        const auto& terms = at(owner, i);
        const auto kind = owner.hunts.species[i];
        if (!terms.valid(owner.revision) || !listed(kind)) return false;
        if (!terms.run && kind != Species::Sentinel) return false;
        if (!terms.run) continue;
        for (int j = 0; j < i; ++j)
            if (at(owner, j).run && (owner.hunts.species[j] == kind || at(owner, j).run == terms.run)) return false;
    }
    return true;
}

enum class Result { Ok, Active, Full, Missing, Changed };

template<class Owner>
inline Result transact(Owner& owner, StationAction action, std::uint32_t sequence, std::uint32_t run)
{
    if (!acceptHunt(action) && !abandonHunt(action)) return Result::Changed;
    const auto& selected = offer(action);
    if (acceptHunt(action))
    {
        if (find(owner, selected.species)) return Result::Active;
        for (int i = 0; i < Limit; ++i)
            if (!at(owner, i).run)
            {
                at(owner, i) = {sequence, 0, selected.required, selected.reward, selected.research};
                owner.hunts.species[i] = selected.species;
                return Result::Ok;
            }
        return Result::Full;
    }
    for (int i = 0; i < Limit; ++i)
    {
        auto& current = at(owner, i);
        if (!current.run || owner.hunts.species[i] != selected.species) continue;
        if (current.run != run) return Result::Changed;
        current = {};
        owner.hunts.species[i] = {};
        return Result::Ok;
    }
    return Result::Missing;
}

template<class Owner>
inline bool settle(Owner& owner)
{
    bool pending = false;
    for (int i = 0; i < Limit; ++i) pending |= at(owner, i).ready();
    if (!pending) return false;
    bool paid = false;
    for (const auto& entry : Offers)
        for (int i = 0; i < Limit; ++i)
        {
            auto& current = at(owner, i);
            if (owner.hunts.species[i] != entry.species || !current.ready() ||
                owner.credits > ProfileLimit - current.reward) continue;
            owner.credits += current.reward;
            owner.points = (std::min)(1000000u, owner.points + current.research);
            current = {};
            owner.hunts.species[i] = {};
            paid = true;
        }
    return paid;
}

struct Board
{
    int selected = 0;
    void move(int delta) { selected = (selected + Count + delta) % Count; }
    template<class Owner>
    void nextActive(const Owner& owner)
    {
        for (int i = 0; i < Count; ++i)
        {
            move(1);
            if (find(owner, Offers[selected].species)) break;
        }
    }

    std::uint32_t action(bool abandon) const
    {
        return unsigned(abandon ? StationAction::AbandonOffer : StationAction::AcceptOffer) + selected;
    }
};
}
