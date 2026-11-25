// Raid consumables for bots (issue #22 round 2): the trigger that fires when the table says one of the bot's categories is
// due. The due answer is the host's own (`.tb state consmiss=` asks the same list): feature on, a raid map (a dungeon with
// the key, never a battleground), alive, out of combat, a role, the level of the row, no aura of the category held, a held
// flask covering both elixirs and a held elixir keeping the flask away, and a group that holds a real player. Round 1 owns
// every one of those rules (ai/playerbot/policy/raid/RaidConsumablePolicy.h + forever/src/host/TbRaidConsumables.cpp); the
// trigger never restates them.
//
// The three-second interval is the spec's "one action per 3 s per bot" and what bounds a forty-bot raid: at most forty cheap
// due scans in any three seconds, not one per engine tick. The answer is a category list, so no state is kept here.
//
// Turtle twin: TbCompatRaidCons.h resolves to ai/cmangos-compat-raidcons.h there, whose RaidConsDueCompat answers no
// categories, so the trigger never fires on that core.
#pragma once
#include <vector>

#include "playerbot/TbCompatRaidCons.h"
#include "playerbot/strategy/Trigger.h"

namespace ai
{
    class RaidConsumableDueTrigger : public Trigger
    {
    public:
        RaidConsumableDueTrigger(PlayerbotAI* ai) : Trigger(ai, "raid consumable due", 3) {}

        bool IsActive() override
        {
            return bot && !RaidConsDueCompat(bot).empty();
        }
    };
}
