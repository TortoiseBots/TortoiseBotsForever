// TBF #575: the reagent-count answer ("has reagents for").
//
// The full build's CraftValues.cpp is not on the slice list (its other values
// `craft spells`, `enchant spells`, `can craft spell`, `should craft spell`
// stay unregistered and answer through the missing-key guard), so only the
// one answer the compiled party-buff upgrade and greater-buff trigger read is
// ported here. The arithmetic lives in policy/item/ReagentCountPolicy.h.

#include "playerbot/playerbot.h"
#include "playerbot/policy/item/ReagentCountPolicy.h"
#include "playerbot/strategy/values/CraftValues.h"

#include <cstdlib>

using namespace ai;

uint32 HasReagentsForValue::Calculate()
{
    if (ai->HasCheat(BotCheatMask::item))
        return TortoiseBots::ReagentCount::kUnlimitedCasts;

    // The debug value dump can create this key with a text qualifier; a
    // throwing parse would take the worldserver down, so a bad id answers 0.
    uint32 const spellId = uint32(std::strtoul(getQualifier().c_str(), nullptr, 10));
    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!spellInfo)
        return 0;

    // Fixed buffer: the loop below runs on every read and must not allocate.
    TortoiseBots::ReagentCount::ReagentStock stocks[MAX_SPELL_REAGENTS];
    uint32 stockCount = 0;
    for (uint8 i = 0; i < MAX_SPELL_REAGENTS; ++i)
    {
        if (spellInfo->ReagentCount[i] <= 0 || spellInfo->Reagent[i] <= 0)
            continue;

        ItemTemplate const* reagentTemplate = sObjectMgr->GetItemTemplate(spellInfo->Reagent[i]);
        if (!reagentTemplate)
            return 0;

        uint32 const held = AI_VALUE2(uint32, "item count", ChatHelper::formatItem(reagentTemplate));
        stocks[stockCount].needed = uint32(spellInfo->ReagentCount[i]);
        stocks[stockCount].held = held;
        ++stockCount;
    }

    return TortoiseBots::ReagentCount::AffordableCasts(stocks, stockCount);
}
