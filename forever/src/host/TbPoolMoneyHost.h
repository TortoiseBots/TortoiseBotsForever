// The pool money top-up's host answers: whether a bot belongs to the random pool, whether its purse belongs to a player,
// the level marker the top-up keeps per bot, and what its next class-trainer visit costs
// (host/TbHostPoolMoney.cpp).
#pragma once

#include "Define.h"

class Player;

namespace tbs_poolmoney
{
bool IsPoolBot(Player* bot);
bool IsHired(Player* bot);
uint32 LastLevel(Player* bot);
void MarkLevel(Player* bot, uint32 level);
uint32 NextClassTrainerCost(Player* bot);
}
