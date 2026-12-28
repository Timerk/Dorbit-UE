#pragma once

#include "TradeWire.h"

namespace DorbitFlight
{
// Client-only selections. Keep the draft across a partner edit, but never
// carry selections or a delayed withdrawal into a replacement invitation.
struct TradeDraft
{
    TradeOffer offer{};
    TradeToken token{}, closing{};
    TradeToken displayed{};
    std::uint32_t displayedVersion = 0;
    std::uint32_t invitation = 0, selected = 0, model = 0;
    bool open = false;

    void refresh(const TradeView& view)
    {
        if (token != view.token || view.confirmed)
        {
            token = view.token;
            offer = view.own;
            model = 0;
        }
        if (!selected || std::find(view.candidates.begin(), view.candidates.end(), selected) == view.candidates.end())
            selected = view.candidates.front();
    }

    void close(const TradeView& view, std::uint32_t pendingInvite)
    {
        open = false;
        displayed = {};
        closing = view.token;
        invitation = pendingInvite;
    }

    bool withdraw(const TradeView& view)
    {
        const bool match = view.partner && (view.token == closing ||
            (invitation && invitation == view.invitation));
        closing = {};
        invitation = 0;
        return match;
    }

    void adjust(bool add, std::uint32_t available)
    {
        if (!model || model > TradeModels) return;
        auto& items = offer.items;
        const auto end = items.begin() + offer.size();
        if (add && end != items.end() && offer.count(model) < available)
        {
            *end = std::uint8_t(model);
            std::sort(items.begin(), end + 1);
        }
        if (!add)
        {
            const auto found = std::find(items.begin(), end, model);
            if (found != end)
            {
                std::move(found + 1, end, found);
                *(end - 1) = 0;
            }
        }
    }

    bool canConfirm(const TradeView& view) const
    {
        return open && view.joined && !view.confirmed && token == view.token &&
            displayed == view.token && displayedVersion == view.version && offer == view.own &&
            (!offer.empty() || !view.other.empty());
    }

    void presented(const TradeView& view)
    {
        displayed = view.token;
        displayedVersion = view.version;
    }
};
}
