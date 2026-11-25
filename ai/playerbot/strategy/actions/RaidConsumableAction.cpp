#include "playerbot/playerbot.h"
#include "RaidConsumableAction.h"
#include "playerbot/TbCompatRaidCons.h"
#include "playerbot/policy/raid/RaidConsumablePolicy.h"

using namespace ai;

bool RaidConsumableAction::Pick()
{
    selectedItem = 0;
    if (!bot || !bot->IsAlive() || bot->IsInCombat() || bot->IsNonMeleeSpellCasted(false, false, true))
        return false;

    ai::raidcons::Mode mode = ai::raidcons::Mode::Off;
    if (!ai::raidcons::ModeFromInt(RaidConsModeForCompat(bot), mode) || mode == ai::raidcons::Mode::Off)
        return false;

    // The host owns the due list (it already refuses the feature off, the wrong map, death, combat and a group without a
    // real player), so the action never restates a rule: a category that is held, or that a held flask or elixir covers,
    // is not on it.
    std::vector<int> const due = RaidConsDueCompat(bot);
    if (due.empty())
        return false;
    if (mode == ai::raidcons::Mode::Free)
        return true;
    for (int category : due)
    {
        uint32 const item = RaidConsBagItemForCompat(bot, category);
        if (item)
        {
            selectedItem = item;
            return true;
        }
    }
    return false;
}

bool RaidConsumableAction::isPossible()
{
    if (!Pick())
        return false;
    // Mode 1: the legacy item checks still apply (an on-use spell, the bot's level and skill, a cooldown), so an item the
    // core would refuse is never attempted every three seconds. Mode 2 has no item: the host's checked row decides.
    return selectedItem ? UseItemIdAction::isPossible() : true;
}

bool RaidConsumableAction::isUseful()
{
    // Every category the host calls due is one the ticket wants kept up, so a possible use is a wanted one. The legacy
    // item checks that guard ordered use (the skip list, guild-order stock) do not apply to upkeep.
    return Pick();
}

uint32 RaidConsumableAction::GetItemId()
{
    return selectedItem;
}

bool RaidConsumableAction::Execute(Event& event)
{
    if (!Pick())
        return false;

    ai::raidcons::Mode mode = ai::raidcons::Mode::Off;
    if (!ai::raidcons::ModeFromInt(RaidConsModeForCompat(bot), mode))
        return false;

    if (mode == ai::raidcons::Mode::Free)
    {
        // The first category the host accepts: ApplyFree re-checks the bot's own mode, the state and the due row, and
        // casts only a row of the checked index. A category with no row for this role, level or main hand is refused
        // there without a log line (a weapon slot with no weapon is the usual case).
        for (int category : RaidConsDueCompat(bot))
            if (RaidConsApplyFreeCompat(bot, category))
                return true;
        return false;
    }

    if (!selectedItem)
        return false;
    return UseItemIdAction::Execute(event);
}
