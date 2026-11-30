#include "playerbot/playerbot.h"
#include "CraftValues.h"
#include "ItemUsageValue.h"

#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/policy/rpg/TownRoleplayPolicy.h"
#include "host/TbSpellHelpers.h"

using namespace ai;

// The recipes the bot knows: a spell whose first effect creates an item. The item is what "should craft" weighs and
// what a bench's spell focus is matched against.
std::vector<uint32> CraftSpellsValue::Calculate()
{
    std::vector<uint32> spellIds;

    for (auto const& entry : bot->GetSpellMap())
    {
        uint32 const spellId = entry.first;
        if (entry.second.state == PLAYERSPELL_REMOVED || entry.second.disabled || TbSpellHelpers::IsPassive(spellId))
            continue;

        SpellInfo const* pSpellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
        if (!pSpellInfo || pSpellInfo->GetEffects().empty())
            continue;

        if (pSpellInfo->GetEffects()[0].Effect != SPELL_EFFECT_CREATE_ITEM)
            continue;

        for (SpellEffectInfo const& effect : pSpellInfo->GetEffects())
        {
            if (effect.Effect == SPELL_EFFECT_CREATE_ITEM && effect.ItemType)
            {
                spellIds.push_back(spellId);
                break;
            }
        }
    }

    return spellIds;
}

uint32 HasReagentsForValue::Calculate()
{
    uint32 const spellId = stoi(getQualifier());

    SpellInfo const* pSpellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!pSpellInfo)
        return 0;

    // The item cheat mints class reagents, not craft reagents, so the answer stays 1 here and the craft gate itself
    // (CanCraftSpellValue) checks the bags a craft can actually spend.
    if (ai->HasCheat(BotCheatMask::item))
        return 1;

    uint32 craftCount = 9999;
    for (uint8 i = 0; i < MAX_SPELL_REAGENTS; ++i)
    {
        if (pSpellInfo->ReagentCount[i] <= 0 || pSpellInfo->Reagent[i] <= 0)
            continue;

        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(pSpellInfo->Reagent[i]);
        if (!proto)
            return 0;

        uint32 const count = AI_VALUE2(uint32, "item count", ChatHelper::formatItem(proto));
        if (count < uint32(pSpellInfo->ReagentCount[i]))
            return 0;

        if (craftCount > count / uint32(pSpellInfo->ReagentCount[i]))
            craftCount = count / uint32(pSpellInfo->ReagentCount[i]);
    }

    return craftCount;
}

bool CanCraftSpellValue::Calculate()
{
    uint32 const spellId = stoi(getQualifier());

    SpellInfo const* pSpellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!pSpellInfo)
        return false;

    if (ai->HasCheat(BotCheatMask::item))
    {
        for (uint8 i = 0; i < MAX_SPELL_REAGENTS; ++i)
        {
            if (pSpellInfo->ReagentCount[i] > 0 && pSpellInfo->Reagent[i] > 0 &&
                !bot->HasItemCount(pSpellInfo->Reagent[i], pSpellInfo->ReagentCount[i]))
                return false;
        }

        return true;
    }

    return AI_VALUE2(uint32, "has reagents for", spellId) > 0;
}

bool ShouldCraftSpellValue::Calculate()
{
    uint32 const spellId = stoi(getQualifier());

    if (SpellGivesSkillUp(spellId, bot))
        return true;

    SpellInfo const* pSpellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!pSpellInfo)
        return false;

    for (SpellEffectInfo const& effect : pSpellInfo->GetEffects())
    {
        uint32 const itemId = effect.ItemType;
        if (!itemId)
            continue;

        bool needItem = false;
        switch (AI_VALUE2_LAZY(ItemUsage, "item usage", std::to_string(itemId)))
        {
            case ItemUsage::ITEM_USAGE_EQUIP:
            case ItemUsage::ITEM_USAGE_BAD_EQUIP:
            case ItemUsage::ITEM_USAGE_QUEST:
            case ItemUsage::ITEM_USAGE_USE:
            case ItemUsage::ITEM_USAGE_FORCE_NEED:
                needItem = true;
                break;
            case ItemUsage::ITEM_USAGE_SKILL:
            case ItemUsage::ITEM_USAGE_AMMO:
            case ItemUsage::ITEM_USAGE_DISENCHANT:
            case ItemUsage::ITEM_USAGE_AH:
            case ItemUsage::ITEM_USAGE_BROKEN_AH:
            case ItemUsage::ITEM_USAGE_VENDOR:
            case ItemUsage::ITEM_USAGE_FORCE_GREED:
                needItem = !ai->HasCheat(BotCheatMask::item);
                break;
            default:
                break;
        }

        if (needItem)
            return true;
    }

    return false;
}

bool ShouldCraftSpellValue::SpellGivesSkillUp(uint32 spellId, Player* bot)
{
    if (!bot)
        return false;

    SkillLineAbilityMapBounds const bounds = sSpellMgr->GetSkillLineAbilityMapBounds(spellId);
    for (auto it = bounds.first; it != bounds.second; ++it)
    {
        SkillLineAbilityEntry const* ability = it->second;
        if (!ability)
            continue;

        uint32 const line = ability->SkillupSkillLineID ? uint32(ability->SkillupSkillLineID) : uint32(ability->SkillLine);
        if (!line)
            continue;

        uint32 const skillLine = Player::GetClassicProfessionSkill(line);
        if (rpgtown::CraftRaisesSkill(bot->GetPureSkillValue(skillLine), bot->GetPureMaxSkillValue(skillLine),
                uint32(ability->TrivialSkillLineRankHigh)))
            return true;
    }

    return false;
}
