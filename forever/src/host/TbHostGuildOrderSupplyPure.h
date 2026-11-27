#pragma once

// Rules the guild-order host applies before a bot travels or spends: when a
// farm order is refused up front, which purchase guild gold pays, and what an
// order may still spend under its cap. Free of core and database types on
// purpose: exercised standalone in forever/tools/test_guild_order_supply.cpp.

#include <cstdint>
#include <limits>

namespace tbhost
{
namespace guild_order_supply
{

// A shop item is refused for farm orders: an item a regular shop sells
// without a stock limit has no wild source worth the trip, and a farm order
// never buys. An item some vendor sells in limited stock stays farmable.
inline bool RefuseFarmShopItem(bool soldByShop, bool limitedStock)
{
    return soldByShop && !limitedStock;
}

// What the order may still spend: its cap less what it already paid, own
// gold plus guild gold (withdrawn and no longer in hand). An order without a
// cap has no limit.
inline uint32_t OrderCapRemaining(bool hasGoldCap, uint32_t goldCap, uint32_t ownSpent,
    uint32_t guildWithdrawn, uint32_t guildHeld)
{
    if (!hasGoldCap)
        return std::numeric_limits<uint32_t>::max();
    uint64_t const guildSpent = guildWithdrawn > guildHeld ? guildWithdrawn - guildHeld : 0;
    uint64_t const spent = uint64_t(ownSpent) + guildSpent;
    return spent >= goldCap ? 0u : uint32_t(goldCap - spent);
}

// Guild gold pays first: the part of a price the gold in hand covers.
inline uint32_t GuildGoldShare(uint32_t price, uint32_t guildHeld)
{
    return price < guildHeld ? price : guildHeld;
}

// What to withdraw before a planned buy: only the part of the price the gold
// in hand does not cover, and never more than the cap could still consume
// (the cap counts spending, not what the bot still carries).
inline uint32_t GuildGoldWithdrawPlan(uint32_t plannedCost, uint32_t guildHeld, uint32_t capRemaining)
{
    if (plannedCost <= guildHeld)
        return 0;
    uint32_t const want = plannedCost - guildHeld;
    uint32_t const allowed = capRemaining > guildHeld ? capRemaining - guildHeld : 0;
    return want < allowed ? want : allowed;
}

// One bank top-up per listing: after a visit that moved nothing, the buy goes
// ahead with the bot's own gold instead of walking banker -> auction forever.
inline bool GuildGoldTopUpAllowed(uint32_t auctionId, uint32_t triedAuctionId, uint32_t wanted,
    bool bankGoldEnabled)
{
    return bankGoldEnabled && wanted > 0 && auctionId != 0 && auctionId != triedAuctionId;
}

// A banker leg that moved nothing is left alone for a while: a refused rank
// right, a spent daily limit or an empty bank does not change between two
// ticks, and the next listing must not send the bot walking again.
inline constexpr uint32_t kBankTopUpCooldownMs = 10 * 60 * 1000;

inline bool BankTopUpCoolingDown(uint64_t nowMs, uint64_t failedMs)
{
    return failedMs != 0 && nowMs - failedMs < kBankTopUpCooldownMs;
}

} // namespace guild_order_supply
} // namespace tbhost
