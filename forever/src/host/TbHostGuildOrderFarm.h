#pragma once

// The farm leg's planned zone: a herb or ore order whose node does not grow
// next to the bot walks to the nearest planned zone on its own continent,
// works the spawns there, and moves on when the zone runs dry, is outgrown or
// a farm rule sends it on. The node itself is still gathered by the 150-yard
// search (tbhost::prof::StartGatherNearest); this leg only decides where to
// stand and keeps the engine's travel target on the zone.
//
// World thread only: the order tick calls it (StepTravel) and the order
// store clears it on logout/stop. The plan is a memory lookup
// (ai::BuildGuildOrderSourceIndex at boot); no database read per tick.

#include <cstdint>
#include <string>

class Player;

namespace tbhost
{
namespace guild_order_farm
{

// True when the item has a farm zone the order can walk to: at least one
// usable node zone on the bot's continent. Used by CanFarm so a farm order
// with a remote plan waits for the trip instead of ending no-source.
bool HasFarmPlan(Player* bot, uint32_t itemId);

// One tick of the leg: pick the zone (or the next spawn point of it), write
// it on the order row and point the engine's travel target at it. Returns
// false with a reason when there is nowhere to walk (or no plan at all).
// `true` means the trip is being walked or is already where it should be.
bool StepTravel(Player* bot, uint32_t botGuidLow, uint32_t itemId, std::string& outReason);

// The leg ended (order stopped, delivered, cancelled, or another supply leg
// owns the bot): drop the travel target and the per-bot trip state.
void ClearTrip(Player* bot);

// The bot left the world (its brain is gone already): forget the trip state
// without touching the engine.
void ForgetTrip(uint32_t botGuidLow);

// The zone's level for the outgrown rule (0 when unknown).
int32_t ZoneLevel(uint32_t zoneId);

} // namespace guild_order_farm
} // namespace tbhost
