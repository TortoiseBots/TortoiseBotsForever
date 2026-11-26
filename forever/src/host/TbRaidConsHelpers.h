// Raid-consumable answers the action needs in its own terms: the categories still due for the bot, the bag/weapon use of
// one category, and the two ways to pay for a buff, with the category index checked here (the engine hands out ints).
#pragma once

#include <string>
#include <vector>

#include "Player.h"

#include "ai/playerbot/policy/raid/RaidConsumablePolicy.h"
#include "host/TbRaidConsumables.h"

namespace tbhost
{
namespace raidcons
{

inline bool Valid(int category)
{
    return category >= 0 && category < static_cast<int>(ai::raidcons::Category::Count);
}

// The categories due: only where a real player is in the group, and only the ones the index has a row for.
inline std::vector<int> DueCategories(Player* bot)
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

inline ai::raidcons::BagUse BagUseFor(Player* bot, int category)
{
    if (!Valid(category))
        return {};
    return TortoiseBots::raidcons::BagUseFor(bot, static_cast<ai::raidcons::Category>(category));
}

inline bool ApplyFree(Player* bot, int category)
{
    if (!Valid(category))
        return false;
    return TortoiseBots::raidcons::ApplyFree(bot, static_cast<ai::raidcons::Category>(category));
}

}
}
