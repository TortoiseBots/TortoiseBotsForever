// The auction-house decisions the bot's own policies make, carried out on the host seam: selling an item or a commodity
// stack as the sell policy decided, buying a listing or a commodity amount as the buy policy decided, and the trade-good
// reservation (a reagent its professions or an open guild order needs stays out of the auction house).
#pragma once

#include <string>

#include "Player.h"

#include "host/TbHostAuction.h"
#include "host/TbHostGuild.h"
#include "host/TbHostGuildOrders.h"
#include "host/TbHostProfession.h"
#include "playerbot/policy/ah/AhBuyPolicy.h"
#include "playerbot/policy/ah/AhSellPolicy.h"

namespace tbhost
{
namespace ah
{

inline bool PostFromDecision(Player* bot, Creature* auctioneer, Item* item, uint32 count,
    ai::AhSellDecision const& decision, std::string* failReason = nullptr)
{
    if (!decision.shouldPost)
        return false;
    if (decision.kind == ai::AhPostKind::Commodity)
        return PostCommodity(bot, auctioneer, item, count, decision.unitPrice, decision.runTimeMinutes, failReason);
    if (decision.kind == ai::AhPostKind::Item)
        return PostItem(bot, auctioneer, item, decision.minBid, decision.buyoutPrice, decision.runTimeMinutes, failReason);
    return false;
}

inline bool BuyFromDecision(Player* bot, Creature* auctioneer, AhListingView const& listing,
    ai::AhBuyDecision const& decision, std::string* failReason = nullptr)
{
    if (!decision.shouldBuy)
        return false;
    if (decision.isCommodity)
        return BuyCommodity(bot, auctioneer, listing.itemId, decision.buyQuantity, failReason);
    return BuyItem(bot, auctioneer, listing.auctionId, decision.totalPrice, failReason);
}

inline bool IsTradeGoodReserved(Player const* bot, uint32 itemId, uint32 itemClass)
{
    bool const neededByProf = prof::IsReagentForBotProfessions(bot, itemId);
    bool const neededByOrder = guild_orders::IsItemNeededByGuildOrder(guild::GetGuildId(bot), itemId);
    return ai::ShouldReserveTradeGood(itemId, itemClass, neededByProf, neededByOrder);
}

}
}
