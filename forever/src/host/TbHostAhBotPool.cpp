// The seller's item pool on ForeverCore (TBF #304, ported from TB runtime/AhBotItemPool.cpp, itself ported
// from mod-ah-bot-plus AuctionHouseBot.cpp@f6858329): the TB rules in runtime/policy/ah/AhBotItemPoolPolicy.h
// decide a candidate, this file feeds them this core's data.
//
// Where TB read Turtle phase tables, a phase never comes from anywhere here: ForeverCore has no content
// phases, so every item is phase 0 and `AiPlayerbot.AhBot.RespectContentPhase` cannot hide one. Everything
// else keeps TB's shape: obtainable = loot, a vendor or a profession recipe, no grey, no bind-on-pickup or
// quest or account binding, no conjured/limited-duration/money-loot item, no vendor-unlimited staple.
#include "host/TbCoreGlue.h"
#include "host/TbHostAhBotPool.h"


#include "playerbot/PlayerbotAIConfig.h"
#include "runtime/policy/ah/AhBotItemPoolPolicy.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>

// The prelude's sLog is its printf proxy, which TC_LOG_*'s `Log* logInstance = sLog;` cannot take; put the core's
// logger back for this file's own lines.
#undef sLog
#define sLog Log::instance()

namespace tbhost
{
namespace ahbot
{
namespace
{

ai::AhBotItemFilterConfig BuildFilterConfig()
{
    ai::AhBotItemFilterConfig cfg;
    PlayerbotAIConfig const& aiCfg = sPlayerbotAIConfig;

    cfg.itemLevelRestrictEnabled = aiCfg.ahBotListedItemLevelRestrictEnabled;
    cfg.useCraftedItemForItemLevel = aiCfg.ahBotListedItemLevelRestrictUseCrafted;
    cfg.minItemLevel = aiCfg.ahBotListedItemLevelMin;
    cfg.maxItemLevel = aiCfg.ahBotListedItemLevelMax;
    ai::AhBotParseNumberListToSet(cfg.itemLevelExceptions, aiCfg.ahBotListedItemLevelExceptionItemIds);

    cfg.itemIdRestrictEnabled = aiCfg.ahBotListedItemIdRestrictEnabled;
    cfg.minItemId = aiCfg.ahBotListedItemIdMin;
    cfg.maxItemId = aiCfg.ahBotListedItemIdMax;
    ai::AhBotParseNumberListToSet(cfg.itemIdExceptions, aiCfg.ahBotListedItemIdExceptionItemIds);

    cfg.equipLevelRestrictEnabled = aiCfg.ahBotEquipLevelRestrictEnabled;
    cfg.minRequiredLevel = aiCfg.ahBotEquipLevelMin;
    cfg.maxRequiredLevel = aiCfg.ahBotEquipLevelMax;
    ai::AhBotParseNumberListToSet(cfg.equipLevelExceptions, aiCfg.ahBotEquipLevelExceptionItemIds);

    cfg.disabledItemTextFilter = aiCfg.ahBotDisabledItemTextFilter;
    cfg.disabledRecipeProducedFilterEnabled = aiCfg.ahBotDisabledRecipeProducedItemFilterEnabled;
    ai::AhBotParseClassSubClassMap(cfg.disabledRecipeProducedClassSubClasses,
        aiCfg.ahBotDisabledRecipeProducedItemClassSubClasses);
    ai::AhBotParseNumberListToSet(cfg.disabledItems, aiCfg.ahBotDisabledInvalidItemIds);
    ai::AhBotParseNumberListToSet(cfg.disabledItems, aiCfg.ahBotDisabledCustomItemIds);

    cfg.respectContentPhase = aiCfg.ahBotRespectContentPhase;
    cfg.contentPhase = 0;

    return cfg;
}

// Every loot table the core fills from this world database. Item entries are those whose ItemType is 0;
// reference entries point at another template and contribute their own items when that table is scanned.
void CollectLootItems(std::unordered_set<uint32_t>& items)
{
    static char const* const kTables[] = {
        "creature_loot_template", "disenchant_loot_template", "fishing_loot_template",
        "gameobject_loot_template", "item_loot_template", "mail_loot_template",
        "milling_loot_template", "pickpocketing_loot_template", "prospecting_loot_template",
        "reference_loot_template", "skinning_loot_template", "spell_loot_template",
    };
    for (char const* table : kTables)
    {
        std::string const sql = std::string("SELECT `Item` FROM `") + table + "` WHERE `ItemType` = 0 AND `Item` > 0";
        if (auto result = WorldQueryCompat(sql.c_str()))
        {
            do
            {
                uint32_t const itemId = result->Fetch()[0].GetUInt32();
                if (itemId)
                    items.insert(itemId);
            } while (result->NextRow());
        }
    }
}

// Vendor stock: every vendored item is obtainable; maxcount 0 is unlimited stock, which TB never lists.
void CollectVendorItems(std::unordered_set<uint32_t>& items, std::unordered_set<uint32_t>& unlimited)
{
    if (auto result = WorldQueryCompat("SELECT `item`, `maxcount` FROM `npc_vendor` WHERE `item` > 0"))
    {
        do
        {
            Field* fields = result->Fetch();
            uint32_t const itemId = fields[0].GetUInt32();
            bool const unlimitedStock = fields[1].GetUInt32() == 0;
            items.insert(itemId);
            if (unlimitedStock)
                unlimited.insert(itemId);
        } while (result->NextRow());
    }
}

void CollectQuestRewards(std::unordered_set<uint32_t>& items)
{
    for (auto const& pair : sObjectMgr->GetQuestTemplates())
    {
        Quest const* quest = pair.second.get();
        if (!quest)
            continue;
        for (uint32_t itemId : quest->RewardItemId)
            if (itemId)
                items.insert(itemId);
        for (uint32_t itemId : quest->RewardChoiceItemId)
            if (itemId)
                items.insert(itemId);
    }
}

// A profession or secondary-skill spell that creates an item (Lesser Magic Wand, a potion, a bolt of cloth):
// the core's own AHBot treats these as obtainable because no loot or vendor table names them.
void CollectCraftedItems(std::unordered_set<uint32_t>& items, std::unordered_set<uint32_t>& crafted)
{
    for (SkillLineAbilityEntry const* ability : sSkillLineAbilityStore)
    {
        SkillLineEntry const* skillLine = sSkillLineStore.LookupEntry(ability->SkillLine);
        if (!skillLine || (skillLine->CategoryID != SKILL_CATEGORY_PROFESSION && skillLine->CategoryID != SKILL_CATEGORY_SECONDARY))
            continue;

        SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(ability->Spell, DIFFICULTY_NONE);
        if (!spellInfo)
            continue;

        for (SpellEffectInfo const& effect : spellInfo->GetEffects())
        {
            if (!effect.IsEffect(SPELL_EFFECT_CREATE_ITEM) || !effect.ItemType)
                continue;
            items.insert(effect.ItemType);
            crafted.insert(effect.ItemType);
        }
    }
}

// TB reads the 1.12 bonding values in its policy; this core spells the account bindings differently.
uint32_t LegacyBondingFor(ItemBondingType bonding)
{
    switch (bonding)
    {
        case BIND_NONE:      return 0;
        case BIND_ON_ACQUIRE: return ai::kAhBotBindWhenPickedUp;
        case BIND_ON_EQUIP:  return 2;
        case BIND_ON_USE:    return 3;
        case BIND_QUEST:     return ai::kAhBotBindQuestItem;
        case BIND_UNUSED_1:  return ai::kAhBotBindQuestItem1;
        case BIND_UNUSED_2:  return ai::kAhBotBindAccount;
        default:             return ai::kAhBotBindAccount;
    }
}

uint32_t PickRoll(uint64_t limit)
{
    if (limit <= 1)
        return 0;
    uint32_t const bounded = static_cast<uint32_t>(std::min<uint64_t>(limit - 1, UINT32_MAX));
    return static_cast<uint32_t>(urand(0, bounded));
}

} // namespace

ItemPool& ItemPool::Instance()
{
    static ItemPool instance;
    return instance;
}

void ItemPool::Load()
{
    auto const started = std::chrono::steady_clock::now();

    std::unordered_set<uint32_t> obtainableItems;
    std::unordered_set<uint32_t> vendorItems;
    std::unordered_set<uint32_t> unlimitedVendorItems;
    std::unordered_set<uint32_t> craftedItems;
    CollectLootItems(obtainableItems);
    CollectVendorItems(vendorItems, unlimitedVendorItems);
    obtainableItems.insert(vendorItems.begin(), vendorItems.end());
    CollectQuestRewards(obtainableItems);
    CollectCraftedItems(obtainableItems, craftedItems);

    ai::AhBotItemFilterConfig const filterCfg = BuildFilterConfig();

    std::unordered_map<uint32_t, uint32_t> multipliedItemIds;
    ai::AhBotParseItemValuePairs(multipliedItemIds, sPlayerbotAIConfig.ahBotListMultipliedItemIds);

    ai::AhBotItemPoolTable nextTable;
    for (auto const& entry : sObjectMgr->GetItemTemplateStore())
    {
        ItemTemplate const* proto = &entry.second;
        uint32_t const itemId = proto->GetId();
        if (!itemId)
            continue;

        ai::AhBotItemFacts facts;
        facts.itemId = itemId;
        facts.itemClass = proto->GetClass();
        facts.itemSubClass = proto->GetSubClass();
        facts.name = proto->GetName(LOCALE_enUS);
        facts.quality = proto->GetQuality();
        facts.flags = proto->HasFlag(ITEM_FLAG_CONJURED) ? ai::kAhBotItemFlagConjured : 0;
        facts.extraFlags = 0;    // no 1.12 "not obtainable" bit exists in this core's templates
        facts.buyPrice = proto->GetBuyPrice();
        facts.sellPrice = proto->GetSellPrice();
        facts.itemLevel = proto->GetBaseItemLevel();
        facts.requiredLevel = uint32_t(std::max<int32>(0, proto->GetBaseRequiredLevel()));
        facts.containerSlots = proto->GetContainerSlots();
        facts.bonding = LegacyBondingFor(proto->GetBonding());
        facts.duration = proto->GetDuration();
        facts.minMoneyLoot = proto->MinMoneyLoot;
        facts.isTransmogClone = false;
        facts.isObtainable = obtainableItems.count(itemId) != 0;
        facts.isSoldByUnlimitedVendor = unlimitedVendorItems.count(itemId) != 0;
        facts.isProducedByRecipe = craftedItems.count(itemId) != 0;
        facts.contentPhase = 0;

        if (ai::AhBotIsItemCandidate(facts, filterCfg))
            nextTable.AddCandidate(itemId, facts.itemClass, facts.quality);
    }

    nextTable.SetPhaseStats(1, 0);
    nextTable.BuildProportions(sPlayerbotAIConfig.ahBotListProportions, multipliedItemIds);

    m_table = std::move(nextTable);
    m_vendorItems = std::move(vendorItems);
    m_loaded = true;

    auto const elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started).count();
    if (m_table.TotalProportionWeight() == 0)
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: AhBot item pool loaded {} candidates in {} ms, but the total list proportion weight is 0 (AiPlayerbot.AhBot.ListProportions)",
            m_table.CandidateCount(), elapsedMs);
    else
        TC_LOG_INFO("tortoisebots", "TortoiseBots: AhBot item pool loaded {} candidates (proportion weight {}) in {} ms",
            m_table.CandidateCount(), m_table.TotalProportionWeight(), elapsedMs);
}

uint32_t ItemPool::PickItem() const
{
    if (!m_loaded)
        return 0;
    return m_table.Pick([](uint64_t limit) { return PickRoll(limit); });
}

std::string ItemPool::Status() const
{
    if (!m_loaded)
        return "not loaded";
    return m_table.GetStatus();
}

} // namespace ahbot
} // namespace tbhost
