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

// Only a row a player can buy with gold makes an item a shop item. An
// extended cost asks for currency or marks, and a player condition gates the
// row (reputation, class, a quest), so neither is stock on every shop's shelf.
inline bool VendorRowSellsForGold(bool isItemRow, uint32_t extendedCost, uint32_t playerConditionId)
{
    return isItemRow && extendedCost == 0 && playerConditionId == 0;
}

// A farm order defers to its mail only once the attachment can be taken and a
// mailbox is in reach. Player mail can sit in transit for an hour; waiting on
// it would park the order instead of gathering.
inline bool FarmDefersToMail(bool mailDeliverable, bool mailboxReachable)
{
    return mailDeliverable && mailboxReachable;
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

// A banker leg gets a few trips, then the listing is refused the bank: a
// refused rank right, a spent daily limit or a bank the bot cannot path to
// does not change between ticks, and the auctioneer is out of reach for the
// whole walk, so an unbounded leg sends the bot back and forth forever.
inline constexpr uint32_t kBankerTopUpTrips = 3;
// One walk longer than this did not arrive: count the trip as failed.
inline constexpr uint64_t kBankerTopUpWalkMs = 90 * 1000;

inline bool BankerTopUpGivesUp(uint32_t failedTrips)
{
    return failedTrips >= kBankerTopUpTrips;
}

inline bool BankerWalkOutOfTime(uint64_t nowMs, uint64_t startedMs)
{
    return startedMs != 0 && nowMs - startedMs >= kBankerTopUpWalkMs;
}

// Guild gold may fund only an order whose giver held the guild withdraw-gold
// right when the order was created AND still holds it now: giving orders needs
// officer notes, while spending the bank's money is a separate rank right, and
// a demotion or a departure must stop the draw at the next banker visit. The
// order must also carry a `gold=` cap: that cap is the giver's own bound on
// what the bot may spend from the bank, even when the giver's rank allows only
// a small daily withdrawal.
inline bool GuildGoldFundsOrder(bool bankGoldEnabled, bool giverCanWithdraw, bool giverStillMayWithdraw,
    bool hasGoldCap)
{
    return bankGoldEnabled && giverCanWithdraw && giverStillMayWithdraw && hasGoldCap;
}

// Guild copper a banker visit could add for the order: zero unless every
// funding rule holds, the cap still has room and the bank has money.
inline uint64_t GuildGoldDrawableAmount(bool giverCanWithdraw, bool giverStillMayWithdraw, bool hasGoldCap,
    uint32_t capRemaining, uint32_t guildHeld, uint64_t bankMoney)
{
    if (!giverCanWithdraw || !giverStillMayWithdraw || !hasGoldCap)
        return 0;
    uint64_t const room = capRemaining > guildHeld ? capRemaining - guildHeld : 0;
    return room < bankMoney ? room : bankMoney;
}

// Mail that may supply an order: not deleted and no cash on delivery. Taking
// a COD attachment charges the bot the sender's price, so such a mail is never
// the order's supply.
inline bool MailOffersOrderItem(uint8_t mailState, uint32_t cod, uint32_t mailItemId, uint32_t orderItemId)
{
    return mailState != 2 && cod == 0 && mailItemId == orderItemId;
}

// A banker leg that moved nothing is left alone for a while: a refused rank
// right, a spent daily limit or an empty bank does not change between two
// ticks, and the next listing must not send the bot walking again.
inline constexpr uint32_t kBankTopUpCooldownMs = 10 * 60 * 1000;

inline bool BankTopUpCoolingDown(uint64_t nowMs, uint64_t failedMs)
{
    return failedMs != 0 && nowMs - failedMs < kBankTopUpCooldownMs;
}

// Split one purchase across guild gold in hand first, then the bot's own
// purse, recording only the bot's own spend in `ownSpent`.
inline void ApplyOrderPurchase(uint32_t copper, uint32_t& guildHeld, uint32_t& ownSpent)
{
    uint32_t const fromGuild = GuildGoldShare(copper, guildHeld);
    guildHeld -= fromGuild;
    uint32_t const fromOwn = copper - fromGuild;
    ownSpent = (fromOwn > std::numeric_limits<uint32_t>::max() - ownSpent)
        ? std::numeric_limits<uint32_t>::max() : ownSpent + fromOwn;
}

// Return `deposited` copper of held guild gold to the bank: reduce both held
// and withdrawn (saturated) so refunded copper never counts as spent.
inline void ApplyGuildGoldRefund(uint32_t deposited, uint32_t& guildWithdrawn, uint32_t& guildHeld)
{
    uint32_t const repaid = deposited < guildHeld ? deposited : guildHeld;
    guildHeld -= repaid;
    guildWithdrawn = guildWithdrawn > repaid ? guildWithdrawn - repaid : 0;
}

// Whether the active order may refund its held guild gold now. Cancelled stubs,
// finished orders, and orders not currently holding a pending auction purchase
// reservation are refundable; funds withdrawn for a pending buy stay reserved.
inline bool RefundAllowedForOrder(bool hasOrder, bool cancelled, bool finished,
    bool orderWorking, bool auctionPurchasePending)
{
    if (!hasOrder)
        return false;
    if (cancelled || finished)
        return true;
    return !orderWorking || !auctionPurchasePending;
}

// Purse copper available to repay prior debts without dipping into guild gold
// currently reserved for an active auction purchase.
inline uint32_t AvailableRefundCash(uint64_t purseCopper, uint64_t reservedHeldCopper)
{
    if (purseCopper <= reservedHeldCopper)
        return 0;
    uint64_t const avail = purseCopper - reservedHeldCopper;
    uint64_t const maxU32 = std::numeric_limits<uint32_t>::max();
    return uint32_t(avail > maxU32 ? maxU32 : avail);
}

// True when an incoming order write replaces a distinct prior order or
// cancelled stub rather than updating the existing row in place.
inline bool IsOrderReplacement(uint64_t existingCreatedAt, uint32_t existingItemId, uint8_t existingType,
    uint32_t existingGuildId, bool existingCancelled,
    uint64_t newCreatedAt, uint32_t newItemId, uint8_t newType,
    uint32_t newGuildId, bool newCancelled)
{
    if (newCreatedAt == 0 || newCreatedAt != existingCreatedAt)
        return true;
    if (newItemId != existingItemId || newType != existingType || newGuildId != existingGuildId)
        return true;
    if (existingCancelled && !newCancelled)
        return true;
    return false;
}

} // namespace guild_order_supply
} // namespace tbhost
