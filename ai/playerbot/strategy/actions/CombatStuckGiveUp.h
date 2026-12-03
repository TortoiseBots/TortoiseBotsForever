#pragma once
#include <string>

class Player;
class PlayerbotAI;

namespace ai
{
    // The one combat-stuck give-up: blacklist the ordered hostile (guid, five minutes) and drop the combat order with it,
    // so target selection and the grind pick steer elsewhere. A corpse (loot it), the bot itself and a target the bot has
    // genuinely damaged are left alone. `extra` is appended to the logged ReachGiveUp reason (e.g. "|nodmg=301").
    // Returns true when it gave up. Defined in UnstuckAction.cpp beside the order clear it owns; called by the unstuck
    // action and by CombatStuckTrigger, which polls even when a wedged action owns every tick.
    bool GiveUpCombatStuckTarget(PlayerbotAI* ai, Player* bot, std::string const& extra = std::string());
}
