#pragma once

// The world half of guild-order sub-orders: the once-per-tick placement drain
// that turns queued requests into child rows on eligible guild bots, and the
// parent's collection of a delivered child from the guild bank. The queue,
// branch rules and need-list bookkeeping live in
// TbHostGuildOrderSubOrderStore.h so they stay testable without a world.
//
// World thread only (the bot manager's pass and the order tick).
#include <cstdint>

class Player;

namespace tbhost
{
namespace guild_order_sub
{

// Once per world tick, from BotMgr::Update: notify parents of children that
// ended, then place due requests. A no-op while no request is due.
void Tick();

enum class DeliveryPull : uint8_t
{
    None,      // nothing delivered and uncollected
    Collected, // the parent took one delivery into its bags
    Walking,   // the parent is on its way to the guild banker
    Blocked,   // the bank holds no reachable copy, or the rank refused it
};

// Called from the parent's craft step before it plans reagents: a finished
// child's output sits in the guild bank, and the parent withdraws it through
// the core's own bank handler so the craft can use it.
DeliveryPull CollectDeliveredSubOrderItems(Player* parent, uint32_t parentBotGuidLow);

} // namespace guild_order_sub
} // namespace tbhost
