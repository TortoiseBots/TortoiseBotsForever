#pragma once

// Craft for hire: the bot's plan is set by the whispered `craft` action
// (strategy/actions/SetCraftAction.cpp); this service runs the trade legs the
// plan cannot do on its own: take every reagent from the player, cast the
// recipe, then hand the finished item over against the fee.
//
// World thread only, from BotMgr's per-bot pass. The decisions are
// ai/playerbot/policy/profession/CraftHirePolicy.h; this pair only reads the
// core and runs the effects.

#include "ObjectGuid.h"

#include <cstdint>

class Player;

namespace tbhost
{
namespace crafthire
{

// The whisper action set or replaced a plan: the next BotMgr pass starts the
// reagent leg. Called on the world thread by the action.
void NotePlan(Player* bot, std::uint32_t requesterGuidLow);

// The plan is gone (reset, replaced, logged out): no trade leg may outlive it.
void ForgetPlan(Player* bot);
void Forget(ObjectGuid bot);

// One pass over an active plan: open/accept the reagent trade, advance the
// cast, then hand the item over for the fee.
void Tick(Player* bot);

// True while a trade window or the cast keeps the bot in place: BotMgr pauses
// the engine brain so movement does not fight the service.
bool HasActiveErrand(Player* bot);

} // namespace crafthire
} // namespace tbhost
