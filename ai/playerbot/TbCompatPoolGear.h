#pragma once
#include "TbCompat_PoolGear.h"

// The pool identity on its own, for the other organic gear decisions that only
// need to know whether the bot is a pool bot (EquipUpgradesAction).
inline bool IsPoolBotCompat(Player* bot)
{
    return PoolGearTopUpIsPoolBotCompat(bot);
}
