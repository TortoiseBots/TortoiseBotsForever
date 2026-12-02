#pragma once

#include "ObjectGuid.h"

#include <cstdint>

class Player;

namespace tbhost
{
namespace errands
{

void TickCapitalErrands(Player* bot, uint32_t diffMs);
// Answers a duel challenge from anyone (the core's Player::duel state) and drives the fight while a duel
// runs. Called for every in-world bot, with or without capital errands.
void TickDuelResponse(Player* bot);
bool HasActiveErrand(Player const* bot);
void ClearBotCapitalErrands(ObjectGuid const& botGuid);

// Items the bot could post on a faction auction house: uncommon or better, unsoulbound, and not a quest item, profession
// tool, food or drink. The travel chooser's auction-house errand reads it.
uint32_t AhSellableItemCount(Player* bot);

} // namespace errands
} // namespace tbhost
