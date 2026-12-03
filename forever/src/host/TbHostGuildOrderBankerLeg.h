#pragma once

// The auction-funded banker trip a guild-order buy step keeps between ticks.
// The auctioneer is out of the bot's reach for the whole walk to the guild
// banker, so a buy step that checks the auctioneer first sends the bot back
// before it ever reaches the bank: the leg lives here, is resumed before that
// check, and is bounded, so a rank right, a spent daily limit, an empty bank
// or a banker the bot cannot path to ends the trip instead of walking the bot
// between the two forever.

#include "host/TbHostGuildOrderSupplyPure.h"

#include "ObjectGuid.h"

#include <cstdint>

class Player;

namespace tbhost
{
namespace guild_orders
{

// An auction-funded guild-gold top-up walks to a banker this close only: the
// auctioneer the buy came from must stay in reach afterwards, and a guild bank
// across the city would strand the bot between the two. Capital vaults stand
// up to ~120 yd from their auction counter (Stormwind), so 80 yd never found one.
inline constexpr float kBankerLegSearchYd = 150.0f;

enum class BankerLegResult : uint8_t
{
    NoLeg,     // nothing pending and nothing to start (nothing to withdraw)
    Walking,   // the trip continues: this tick belongs to the leg
    Withdrawn, // copper moved into the bot's purse; the leg is over
    GaveUp,    // the trip budget is spent; the leg is over
};

struct BankerLegTick
{
    BankerLegResult result = BankerLegResult::NoLeg;
    uint32_t auctionId = 0;   // the listing the leg funds
    uint32_t copper = 0;      // Withdrawn: copper moved
    uint32_t failedTrips = 0; // GaveUp: trips that ended without gold
    ObjectGuid bankerGuid;    // Withdrawn: the banker the copper came from
};

// True while a leg runs for this bot.
bool HasBankerLeg(uint32_t botGuidLow);
uint32_t BankerLegAuctionId(uint32_t botGuidLow);
// Drop the leg: the order was cancelled, the right went away or the bot left
// the world.
void ForgetBankerLeg(uint32_t botGuidLow);

// Start the leg for `auctionId` (a leg for another listing restarts it) and
// run one tick: walk to the guild banker, then withdraw the part of
// `plannedCost` the bot does not hold yet, never past `capRemaining`.
BankerLegTick StartBankerLeg(uint32_t botGuidLow, Player* bot, uint32_t auctionId,
    uint32_t plannedCost, uint32_t heldGuildGold, uint32_t capRemaining, uint64_t nowMs);

// One tick of the leg already running; its stored planned cost decides the
// withdrawal.
BankerLegTick ResumeBankerLeg(uint32_t botGuidLow, Player* bot, uint32_t heldGuildGold,
    uint32_t capRemaining, uint64_t nowMs);

} // namespace guild_orders
} // namespace tbhost
