// The pool gear top-up's host answers: whether a bot belongs to the random pool, whether its kit was paid for by a player,
// and the level marker the top-up keeps per bot (host/TbHostPoolGear.cpp).
#pragma once

#include "Define.h"

class Player;

namespace tbs_poolgear
{
bool IsPoolBot(Player* bot);
bool IsHired(Player* bot);
uint32 LastLevel(Player* bot);
void MarkLevel(Player* bot, uint32 level);
uint32 TopUp(Player* bot, uint32 level);
}
