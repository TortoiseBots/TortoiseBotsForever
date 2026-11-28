#include "playerbot/playerbot.h"
#include "RaidConsumableAction.h"
#include "host/TbRaidConsHelpers.h"
#include "playerbot/policy/raid/RaidConsumablePolicy.h"

using namespace ai;

namespace
{
// One refused use's cooldown key: the named prefix plus the item (mode 1) or the category word (mode 2).
std::string RetryKey(ai::raidcons::Category category, uint32 itemId)
{
    if (itemId)
        return std::string(ai::raidcons::kRefusedUseRetryKey) + std::to_string(itemId);
    return std::string(ai::raidcons::kRefusedUseRetryKey) + ai::raidcons::CategoryWord(category);
}
}

bool RaidConsumableAction::RetryReady(int category, uint32 itemId) const
{
    ai::raidcons::RefusedUseRetry retry;
    retry.readyAt = static_cast<uint32>(context->GetValue<int32>("manual int",
        RetryKey(static_cast<ai::raidcons::Category>(category), itemId))->Get());
    return retry.Ready(WorldTimer::getMSTime());
}

void RaidConsumableAction::RetryRefused(int category, uint32 itemId)
{
    ai::raidcons::RefusedUseRetry retry;
    retry.Refused(WorldTimer::getMSTime());
    context->GetValue<int32>("manual int", RetryKey(static_cast<ai::raidcons::Category>(category), itemId))->Set(
        static_cast<int32>(retry.readyAt));
}

bool RaidConsumableAction::Pick()
{
    selectedItem = 0;
    selectedTarget = nullptr;
    selectedCategory = -1;
    if (!bot || !bot->IsAlive() || bot->IsInCombat() || bot->IsNonMeleeSpellCast(false, false, true))
        return false;

    ai::raidcons::Mode mode = ai::raidcons::Mode::Off;
    if (!ai::raidcons::ModeFromInt(static_cast<int>(TortoiseBots::raidcons::ModeFor(bot)), mode) || mode == ai::raidcons::Mode::Off)
        return false;

    // The host owns the due list (it already refuses the feature off, the wrong map, death, combat and a group without a
    // real player), so the action never restates a rule: a category that is held, or that a held flask or elixir covers,
    // is not on it.
    std::vector<int> const due = tbhost::raidcons::DueCategories(bot);
    if (due.empty())
        return false;
    if (mode == ai::raidcons::Mode::Free)
    {
        // A category whose last free cast the core refused waits on its cooldown; another due category still gets its turn.
        for (int category : due)
            if (RetryReady(category, 0))
                return true;
        return false;
    }
    for (int category : due)
    {
        // The host also picks the target: a weapon row's item is used ON the main hand (and only when the row fits it), so
        // the cast can never run with no item target while the category stays due.
        ai::raidcons::BagUse const use = tbhost::raidcons::BagUseFor(bot, category);
        if (!use.item || !RetryReady(category, use.item))
            continue;
        selectedItem = use.item;
        selectedTarget = use.target;
        selectedCategory = category;
        return true;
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
    if (!ai::raidcons::ModeFromInt(static_cast<int>(TortoiseBots::raidcons::ModeFor(bot)), mode))
        return false;

    if (mode == ai::raidcons::Mode::Free)
    {
        // The first category the host accepts: ApplyFree re-checks the bot's own mode, the state and the due row, and
        // casts only a row of the checked index. A category with no row for this role, level or main hand is refused
        // there without a log line (a weapon slot with no weapon is the usual case).
        for (int category : tbhost::raidcons::DueCategories(bot))
        {
            if (!RetryReady(category, 0))
                continue;
            if (tbhost::raidcons::ApplyFree(bot, category))
                return true;
            RetryRefused(category, 0);
        }
        return false;
    }

    if (!selectedItem)
        return false;
    MakeVerbose(event.GetOwner() != nullptr);
    // The item target is the equipped main hand for a weapon row, exactly as a player's client sends it; with no target the
    // core refuses the enchant. A refusal starts the named cooldown, so it is not repeated on the next trigger.
    if (UseItem(event.GetOwner(), selectedItem, selectedTarget))
        return true;
    RetryRefused(selectedCategory, selectedItem);
    return false;
}
