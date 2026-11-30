#pragma once

// The child record a placed sub-order becomes. Core-free so the parent link,
// root-giver carry and type choice stay tested without a world
// (forever/tools/test_guild_order_sub_orders.cpp).
#include "runtime/GuildOrderContract.h"

#include <cstdint>

namespace tbhost
{
namespace guild_order_sub
{

using TortoiseBots::GuildOrders::OrderRecord;
using TortoiseBots::GuildOrders::OrderState;
using TortoiseBots::GuildOrders::OrderType;

inline OrderRecord BuildSubOrderRecord(OrderRecord const& parent, uint32_t childBotGuidLow,
    uint32_t itemId, uint32_t count, bool canMake)
{
    OrderRecord child;
    child.botGuidLow = childBotGuidLow;
    child.guildId = parent.guildId;
    child.giverGuidLow = parent.botGuidLow;
    child.parentBotGuidLow = parent.botGuidLow;
    child.rootGiverGuidLow = parent.rootGiverGuidLow ? parent.rootGiverGuidLow : parent.giverGuidLow;
    child.type = canMake ? OrderType::Craft : OrderType::Farm;
    child.itemId = itemId;
    child.amount = count;
    child.state = OrderState::Working;
    return child;
}

} // namespace guild_order_sub
} // namespace tbhost
