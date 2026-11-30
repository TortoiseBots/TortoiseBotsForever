#pragma once

#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/ValueMacros.h"
#include "playerbot/strategy/values/ItemUsageValue.h"

// The one write path for a per-item pin: the `force item usage` value the sell, equip and loot-roll
// decisions already read (ItemUsageValue.cpp). The cached `item usage` entry was computed with the old
// pin, so it is dropped here; without that the next sell or equip check would still see the old answer.

namespace ai
{

// `onlyIfNone` keeps an existing pin: auto-equip uses it to protect a piece the player already chose.
inline bool SetForceItemUsageIfChanged(PlayerbotAI* ai, uint32 itemId, ForceItemUsage usage, bool onlyIfNone)
{
    if (!ai || !itemId)
        return false;
    AiObjectContext* context = ai->GetAiObjectContext();
    if (!context)
        return false;
    ForceItemUsage const current = AI_VALUE2_EXISTS(ForceItemUsage, "force item usage", itemId, ForceItemUsage::FORCE_USAGE_NONE);
    if (onlyIfNone && current != ForceItemUsage::FORCE_USAGE_NONE)
        return false;
    if (current == usage)
        return false;
    SET_AI_VALUE2(ForceItemUsage, "force item usage", itemId, usage);
    RESET_AI_VALUE2(ItemUsage, "item usage", ItemQualifier(itemId).GetQualifier());
    return true;
}

// The item form also drops the cache entry for that exact instance, random property and enchant included.
inline bool SetForceItemUsageIfChanged(PlayerbotAI* ai, Item* item, ForceItemUsage usage, bool onlyIfNone)
{
    if (!ai || !item || !item->GetTemplate())
        return false;
    if (!SetForceItemUsageIfChanged(ai, item->GetEntry(), usage, onlyIfNone))
        return false;
    AiObjectContext* context = ai->GetAiObjectContext();
    RESET_AI_VALUE2(ItemUsage, "item usage", ItemQualifier(item).GetQualifier());
    return true;
}

}  // namespace ai
