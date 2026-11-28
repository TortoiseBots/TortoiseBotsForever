#pragma once

// The seller's listing prices on ForeverCore (ported from TB runtime/AhBotPricing.cpp): the TB pricing rules in
// runtime/policy/ah/AhBotPricingPolicy.h, configured from the `AiPlayerbot.AhBot.*` price keys. World thread only.

#include "runtime/policy/ah/AhBotPricingPolicy.h"

#include <cstdint>

struct ItemTemplate;

namespace tbhost
{
namespace ahbot
{

struct ListingPrice
{
    std::uint32_t bid = 0;
    std::uint32_t buyout = 0;
};

class Pricing
{
public:
    static Pricing& Instance();

    void Reload();
    void MarkStale() { m_loaded = false; }

    std::uint32_t StackSizeFor(ItemTemplate const* proto) const;
    ListingPrice PriceFor(ItemTemplate const* proto, std::uint32_t count) const;
    // TB's buyer fair value of one unit (`Buyer.AcceptablePriceModifier` applied); 0 for no template.
    std::uint64_t BuyerFairValuePerUnit(ItemTemplate const* proto) const;

private:
    Pricing() = default;

    void EnsureLoaded() const;

    mutable ai::AhBotPricingConfig m_config;
    mutable bool m_loaded = false;
};

} // namespace ahbot
} // namespace tbhost
