
#include "playerbot/playerbot.h"
#include "ItemForSpellValue.h"
#include "playerbot/ServerFacade.h"
#include "host/TbSpellHelpers.h"
#include "Containers.h"

using namespace ai;

#ifndef WIN32
inline int strcmpi(const char* s1, const char* s2)
{
    for (; *s1 && *s2 && (toupper(*s1) == toupper(*s2)); ++s1, ++s2);
    return *s1 - *s2;
}
#endif

Item* ItemForSpellValue::Calculate()
{
    uint32 spellid = atoi(qualifier.c_str());
    if (!spellid)
        return NULL;

    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellid, DIFFICULTY_NONE);
    if (!spellInfo)
        return NULL;

    Item* itemForSpell = NULL;
    Player* trader = bot->GetTrader();
    if (trader)
    {
        itemForSpell = trader->GetTradeData()->GetItem(TRADE_SLOT_NONTRADED);
        if (itemForSpell && itemForSpell->IsFitToSpellRequirements(spellInfo))
            return itemForSpell;
    }

    Player* master = ai->GetMaster();
    if (master)
    {
        trader = master->GetTrader();
        if (trader)
        {
            itemForSpell = trader->GetTradeData()->GetItem(TRADE_SLOT_NONTRADED);
            if (itemForSpell && itemForSpell->IsFitToSpellRequirements(spellInfo))
                return itemForSpell;
        }
    }

    // Workaround as some spells have no item mask (e.g. shaman weapon enhancements)
    if (!strcmpi(TbSpellHelpers::SpellName(spellInfo), "rockbiter weapon") ||
            !strcmpi(TbSpellHelpers::SpellName(spellInfo), "flametongue weapon") ||
            !strcmpi(TbSpellHelpers::SpellName(spellInfo), "frostbrand weapon") ||
            !strcmpi(TbSpellHelpers::SpellName(spellInfo), "windfury weapon"))
    {
        itemForSpell = GetItemFitsToSpellRequirements(EQUIPMENT_SLOT_MAINHAND, spellInfo);
        if (itemForSpell && GetItemProtoCompat(itemForSpell)->Class == ITEM_CLASS_WEAPON)
            return itemForSpell;

        itemForSpell = GetItemFitsToSpellRequirements(EQUIPMENT_SLOT_OFFHAND, spellInfo);
        if (itemForSpell && GetItemProtoCompat(itemForSpell)->Class == ITEM_CLASS_WEAPON)
            return itemForSpell;

        return NULL;
    }

    if (!(spellInfo->Targets & TARGET_FLAG_ITEM))
        return NULL;

    if (!strcmpi(TbSpellHelpers::SpellName(spellInfo), "disenchant"))
        return NULL;

    std::vector<uint32> slots;

    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; slot++)
    {
        slots.push_back(slot);
    }

    Trinity::Containers::RandomShuffle(slots.begin(), slots.end());

    for( auto& slot : slots )
    {
        itemForSpell = GetItemFitsToSpellRequirements(slot, spellInfo);
        if (itemForSpell)
            return itemForSpell;
    }

    std::vector<Item*> items;

    for (auto& item : AI_VALUE2(std::list<Item*>, "inventory items", "all"))
        items.push_back(item);

    Trinity::Containers::RandomShuffle(items.begin(), items.end());

    for(auto& item: items)
    {
        if (GetItemFitsToSpellRequirements(item, spellInfo))
            return item;
    }

    return NULL;
}

Item* ItemForSpellValue::GetItemFitsToSpellRequirements(Item* itemForSpell, SpellInfo const* spellInfo)
{
    if (!itemForSpell)
        return nullptr;

    uint32 const effect0 = spellInfo->GetEffects().empty() ? 0u : spellInfo->GetEffects()[0].Effect;
    if(effect0 != SPELL_EFFECT_ENCHANT_ITEM && itemForSpell->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT))
        return NULL;

    if (effect0 == SPELL_EFFECT_ENCHANT_ITEM && itemForSpell->GetEnchantmentId(PERM_ENCHANTMENT_SLOT) &&  urand(0,5))
        return NULL;

    if (itemForSpell->IsFitToSpellRequirements(spellInfo))
        return itemForSpell;

    return NULL;
}

Item* ItemForSpellValue::GetItemFitsToSpellRequirements(uint8 slot, SpellInfo const* spellInfo)
{
    Item* const itemForSpell = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
    return GetItemFitsToSpellRequirements(itemForSpell, spellInfo);
}
