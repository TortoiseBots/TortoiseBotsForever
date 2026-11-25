// Raid consumables for bots (issue #22 round 2): the action that keeps one due consumable up, paid the way the bot's own
// mode says (the host decides that per bot, TbRaidConsumables.h):
//   mode 1 (items)  the item the bags already hold, used through the legacy item path: nothing is bought, mailed, crafted,
//                   stored or created, and a category the bot has no item for is simply skipped. A weapon row's item is a
//                   temporary weapon enchantment, used ON the equipped main hand (the host hands the weapon as the cast's
//                   item target, as a player's client sends it), never at nothing;
//   mode 2 (free)   a triggered cast of one checked index row's spell (RaidConsApplyFreeCompat -> host ApplyFree), no item.
//
// What may be used is the host's due list, never a guess: a category that is held, or that a held flask or elixir covers, is
// not on it, so nothing is ever applied over the other slot. The bot's state is gated here too (alive, out of combat, not
// mid-cast; the due list already refuses those), and the trigger's 3 s interval bounds the whole thing for a forty-bot raid.
// A use the core refuses waits on one named cooldown (RefusedUseRetry), so a refusal is not repeated every trigger.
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
        // Fills the selection with the bag item mode 1 would use (and the equipped item its use goes on) or, in mode 2, true
        // when a due category is not waiting on a refused-use cooldown. False when there is nothing to do now.
        bool Pick();

        // The named retry cooldown of one refused use: keyed by the item id (mode 1) or the category (mode 2), so a refused
        // use is not attempted again on every trigger.
        bool RetryReady(int category, uint32 itemId) const;
        void RetryRefused(int category, uint32 itemId);

        uint32 selectedItem = 0;
        Item* selectedTarget = nullptr;
        int selectedCategory = -1;
    };
}
