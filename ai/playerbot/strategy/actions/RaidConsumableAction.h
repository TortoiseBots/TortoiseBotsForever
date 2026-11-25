// Raid consumables for bots (issue #22 round 2): the action that keeps one due consumable up, paid the way the bot's own
// mode says (the host decides that per bot, TbRaidConsumables.h):
//   mode 1 (items)  the item the bags already hold, through the legacy UseItemIdAction: nothing is bought, mailed, crafted,
//                   stored or created, and a category the bot has no item for is simply skipped;
//   mode 2 (free)   a triggered cast of one checked index row's spell (RaidConsApplyFreeCompat -> host ApplyFree), no item.
//
// What may be used is the host's due list, never a guess: a category that is held, or that a held flask or elixir covers, is
// not on it, so nothing is ever applied over the other slot. The bot's state is gated here too (alive, out of combat, not
// mid-cast; the due list already refuses those), and the trigger's 3 s interval bounds the whole thing for a forty-bot raid.
//
// Turtle twin: ai/cmangos-compat-raidcons.h answers mode 0 and no due categories, so this action is never possible there.
#pragma once
#include "playerbot/PlayerbotAI.h"

#include "UseItemAction.h"

namespace ai
{
    class RaidConsumableAction : public UseItemIdAction
    {
    public:
        RaidConsumableAction(PlayerbotAI* ai) : UseItemIdAction(ai, "raid consumable") {}

        bool isPossible() override;
        bool isUseful() override;

    protected:
        bool Execute(Event& event) override;
        uint32 GetItemId() override;

    private:
        // Fills `selectedItem` with the bag item mode 1 would drink; true when there is something to do now (mode 2: a due
        // category exists, the index choice is the host's own at cast time).
        bool Pick();

        uint32 selectedItem = 0;
    };
}
