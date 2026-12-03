#pragma once

// Delivery travel leg for a guild order: a bot that holds the order's amount
// (or the bagful it hands in) but stands away from any guild bank or mailbox
// walks to the nearest delivery point on its own continent. The hand-in
// itself stays with IDeliveryProvider::Deliver once a point is in reach; this
// leg only chooses the walk, so a farm order filled in the wild can still
// deliver instead of ending no-source.
//
// World thread only: the order tick calls it, and the order store clears it on
// logout/stop. The candidate points come from the travel manager's
// destination map (built once at boot); the per-tick work is distance checks.

#include <cstdint>
#include <string>

class Player;

namespace tbhost
{
namespace guild_order_deliver
{

// True when the guild has a bought tab the bot's live rank may deposit into.
// The delivery provider and the leg both read it, so the row only chooses a
// banker when the deposit can actually land.
bool HasUsableBankTab(Player* bot, uint64_t guildId);

// One tick of the leg: start or keep the walk to a delivery point. True while
// the bot is on its way (or stands at its point and the next tick hands in).
// False with a reason when no bank or mailbox exists on the bot's continent.
bool StepTravel(Player* bot, uint32_t botGuidLow, uint64_t guildId, uint32_t itemId,
    std::string& outReason);

// The leg ended (order stopped, delivered, cancelled, or another leg owns the
// bot): drop the travel target and the per-bot trip state.
void ClearTrip(Player* bot);

// The bot left the world: forget the trip state without touching the engine.
void ForgetTrip(uint32_t botGuidLow);

} // namespace guild_order_deliver
} // namespace tbhost
