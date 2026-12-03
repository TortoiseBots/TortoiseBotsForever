#pragma once

// The farm leg's planned zone: a herb, ore or skinning order whose source
// does not grow next to the bot walks to the nearest planned zone on its own
// continent, works the spawns there, and moves on when the zone runs dry, is
// outgrown or a farm rule sends it on. The node itself is still gathered by
// the 150-yard search (tbhost::prof::StartGatherNearest); a skin zone is
// hunted with the bot's own grind, and the corpse-loot gate lets the kill's
// grey loot be taken so the skin can follow. This leg only decides where to
// stand and keeps the engine's travel target on the zone.
//
// World thread only: the order tick calls it (StepTravel) and the order
// store clears it on logout/stop. The plan is a memory lookup
// (ai::BuildGuildOrderSourceIndex at boot); no database read per tick.

#include <cstdint>
#include <string>

class Player;
class PlayerbotAI;

namespace tbhost
{
namespace guild_order_farm
{

// True when the item has a farm zone the order can walk to: at least one
// usable source zone on the bot's continent. Used by CanFarm so a farm order
// with a remote plan waits for the trip instead of ending no-source.
bool HasFarmPlan(Player* bot, uint32_t itemId);

// True when the source planner has a zone this bot can work the item in at
// its own level, skills and team, whether or not it holds an order now. The
// sub-order scan asks this of an idle candidate: HasFarmPlan also needs the
// bot to be running the trip already, which an idle candidate never is.
bool CanFarmItem(Player* bot, uint32_t itemId);

// One tick of the leg: pick the zone (or the next spawn point of it), write
// it on the order row and point the engine's travel target at it. Returns
// false with a reason when there is nowhere to walk (or no plan at all).
// `true` means the trip is being walked or is already where it should be.
bool StepTravel(Player* bot, uint32_t botGuidLow, uint32_t itemId, std::string& outReason);

// Three deaths in the zone the bot stands in move the order to the next plan
// entry, called from the farm step before it recovers or gathers: the travel
// step alone only saw the rule when no node was in reach. True when the zone
// moved, so the caller reports the move and waits a tick.
bool DeathMovesFarmZone(Player* bot, uint32_t botGuidLow, uint32_t itemId);

// Whether an order trip may move this bot: a free bot travels, a companion
// is lent the trip, a stay/guard (or a wander leash under a player) refuses.
bool CanDriveFarmTrip(PlayerbotAI* ai);

// Lend a companion the order trip: "travel once" plus a lifted follow row
// (given back by RestoreLiftedFollow when the order is over). True when
// "travel once" was added here, so the caller takes it back with its trip.
bool LendTripMovement(Player* bot, PlayerbotAI* ai);

// The leg ended (order stopped, delivered, cancelled, or another supply leg
// owns the bot): drop the travel target and the per-bot trip state.
void ClearTrip(Player* bot);

// Give back the follow row an order trip lifted, once the order is over. The
// bot manager's per-bot pass calls it before the order tick; cheap while no
// row was lifted.
void RestoreLiftedFollow(Player* bot);

// The bot left the world (its brain is gone already): forget the trip state
// without touching the engine.
void ForgetTrip(uint32_t botGuidLow);

// The zone the bot stands in (0 when unknown), the same area-to-zone rule the
// source index uses, so a farm point's zone and the bot's zone compare.
uint32_t BotFarmZoneId(Player* bot);

// True while the bot's farm trip works a skin or drop spot and the bot stands
// at the spot: the free AI then hunts the order's own creatures around it
// instead of whatever mob happens to be near. Read once per grind pick.
bool OrderPreyHuntActive(Player* bot);

// A failed local node search (the errand ended with no item in the bags).
// One such miss sends the next tick to the planned zone instead of the same
// spot, so a node in sight that the bot cannot work does not hold the order.
void NoteGatherMiss(uint32_t botGuidLow, uint32_t itemId);

// True when the local 150-yard search should be skipped: its last attempts
// failed and the leg should travel to the planned zone instead.
bool LocalGatherBlocked(uint32_t botGuidLow, uint32_t itemId);

// A node was worked: the local search is trusted again.
void NoteGatherLanded(uint32_t botGuidLow, uint32_t itemId);

// A path failure for a farm point counts against the zone only once the bot
// stands in that zone and works it: a failure while travelling there says
// nothing about the zone's spots and must not move the leg on.
bool RecordsPointFailure(Player* bot, uint32_t pointZoneId);

// The plan is exhausted with no zone reached (or every entry proved
// unreachable): end the order as `cant`/`noprogress` with a log line, instead
// of walking the same plan forever while the row reads `working`.
void GiveUpFarmLeg(Player* bot, uint32_t botGuidLow, uint32_t itemId);

} // namespace guild_order_farm
} // namespace tbhost
