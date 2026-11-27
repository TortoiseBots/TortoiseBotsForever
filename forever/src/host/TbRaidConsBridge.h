// ForeverCore side of the both-core helpers for the raid consumables (issue #22): the mode of one bot, the item of one
// category already in its bags, and the free-mode cast of one category, as the engine-side files ask them. Turtle side:
// ai/cmangos-compat-raidcons.h (every answer inert).
//
// The host module is the one owner of the config, the checked table and the casts (host/TbRaidConsumables.h); these inline
// functions are only the names the engine's side uses, so a Turtle build reads the same call sites as no-ops instead of
// needing a second implementation. The category is the policy's Category number (ai/playerbot/policy/raid/
// RaidConsumablePolicy.h), not a row: a free cast is always chosen from the host's checked index.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "host/TbRaidConsumables.h"

// The mode of this bot: 0 off, 1 items, 2 free (ai/playerbot/policy/raid/RaidConsumablePolicy.h).
inline int RaidConsModeForCompat(Player* bot)
{
    return static_cast<int>(TortoiseBots::raidcons::ModeFor(bot));
}

// Mode 1: the item of that category already in the bot's bags and the equipped item its use goes on (a weapon row: the
// main hand, whose weapon must be of the family the row names; every other category: no target). No item is 0 with a null
// target. Never creates an item.
inline ai::raidcons::BagUse RaidConsBagUseForCompat(Player* bot, int category)
{
    if (category < 0 || category >= static_cast<int>(ai::raidcons::Category::Count))
        return {};
    return TortoiseBots::raidcons::BagUseFor(bot, static_cast<ai::raidcons::Category>(category));
}

// Mode 2: a triggered cast of one checked index row's spell for that category (a weapon row: on the main-hand item). False
// when the bot's mode is not Free, the map or the bot's state refuses, the category is held, the index has no row for the
// bot's role and category at its level, or the core refused the cast.
inline bool RaidConsApplyFreeCompat(Player* bot, int category)
{
    if (category < 0 || category >= static_cast<int>(ai::raidcons::Category::Count))
        return false;
    return TortoiseBots::raidcons::ApplyFree(bot, static_cast<ai::raidcons::Category>(category));
}

// The categories due on this bot now, as the policy's Category numbers, in the table's order (the host's MissingCategories:
// feature on, the map gate, alive, out of combat, a role, the row's level and no aura of the category held), and only in a
// group that holds a real player: a raid of bots alone is not the ticket (host GroupHasRealPlayer). The brain's trigger and
// action ask this; the `.tb state` read-outs keep their round-1 answer and do not consult the group.
inline std::vector<int> RaidConsDueCompat(Player* bot)
{
    std::vector<int> due;
    if (!TortoiseBots::raidcons::GroupHasRealPlayer(bot))
        return due;
    for (std::string const& word : TortoiseBots::raidcons::MissingCategories(bot))
    {
        ai::raidcons::Category category = ai::raidcons::Category::Count;
        if (ai::raidcons::CategoryFromWord(word, category))
            due.push_back(static_cast<int>(category));
    }
    return due;
}
