#include "host/TbCoreGlue.h"
#include "host/gear/TbGearGen.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "DB2Stores.h"
#include "Bag.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SpellInfo.h"
#include "SpellMgr.h"

namespace
{
inline void LogGearIndexBuilt(uint32 count, long long elapsedMs)
{
    TC_LOG_INFO("server.loading", "TortoiseBots: gear index built ({} items in {} ms)", count, elapsedMs);
}
} // namespace

#include "host/gear/TbGearEnchantPure.h"
#include "host/gear/TbGearOrigin.h"
#include "host/gear/TbGearPoolPure.h"
#include "host/gear/TbGearSourceTier.h"
#include "host/gear/TbGearVarietyPure.h"
#include "host/TbAddonProfessions.h"
#include "host/TbSpecEnchant.h"
#include "playerbot/GuildOrderEnchants.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/RandomItemMgr.h"
#include "playerbot/policy/item/GearSetPolicy.h"
#include "runtime/GearSeedMixPolicy.h"
#include "runtime/GearSeedQualityPolicy.h"
#include "runtime/HireLifecycle.h"
#include "runtime/policy/provision/GearBlacklistPolicy.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <unordered_map>
#include <unordered_set>

namespace TortoiseBots
{
namespace gear
{
namespace
{

struct GearIndexState
{
    bool initialized = false;
    uint32 totalCount = 0;
    std::array<std::vector<ai::GearItemCandidate>, 18> bySlot;
    std::unordered_map<uint32, ai::GearItemCandidate> byId;
};

GearIndexState& Index()
{
    static GearIndexState s;
    return s;
}

bool EquipCandidateInSlot(Player* target, uint8 slot, uint32 itemId, std::string& outStatus, std::string& outCode,
    bool destroyReplaced = false)
{
    Item* existing = target->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
    if (existing && existing->GetEntry() == itemId)
    {
        outStatus = "kept";
        outCode.clear();
        return true;
    }

    // A contract kit is replaced, not stowed (`.bot regear` on a hire): the hire owns no loot, but the worn piece is
    // only destroyed once the new one is known to be equippable with the worn piece still in place, so a refusal never
    // leaves the slot empty.
    uint16 dest = 0;
    if (existing && destroyReplaced)
    {
        if (target->CanEquipNewItem(slot, dest, itemId, true) != EQUIP_ERR_OK)
        {
            outStatus = "refused";
            outCode = "core-refused";
            return false;
        }
        target->DestroyItem(existing->GetBagSlot(), existing->GetSlot(), true);
        existing = nullptr;
    }

    if (!existing)
    {
        InventoryResult const res = target->CanEquipNewItem(slot, dest, itemId, false);
        if (res != EQUIP_ERR_OK)
        {
            outStatus = "refused";
            outCode = "core-refused";
            return false;
        }
        Item* worn = target->EquipNewItem(dest, itemId, ItemContext::NONE, true);
        Item* check = target->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (worn && check && check->GetEntry() == itemId)
        {
            outStatus = "equipped";
            outCode.clear();
            return true;
        }
        outStatus = "refused";
        outCode = "core-refused";
        return false;
    }

    // Slot is occupied: move old item to bags via CanStoreNewItem + StoreNewItem + SwapItem; never destroy worn gear or pre-existing bag copies.
    InventoryResult const canSwap = target->CanEquipNewItem(slot, dest, itemId, true);
    if (canSwap != EQUIP_ERR_OK)
    {
        outStatus = "refused";
        outCode = "core-refused";
        return false;
    }

    ItemPosCountVec storeDest;
    if (target->CanStoreNewItem(NULL_BAG, NULL_SLOT, storeDest, itemId, 1) != EQUIP_ERR_OK)
    {
        outStatus = "refused";
        outCode = "bags-full";
        return false;
    }

    Item* fresh = target->StoreNewItem(storeDest, itemId, true, 0, GuidSet(), ItemContext::NONE);
    if (!fresh)
    {
        outStatus = "refused";
        outCode = "bags-full";
        return false;
    }

    ObjectGuid const freshGuid = fresh->GetGUID();
    uint16 swapDest = 0;
    if (target->CanEquipItem(slot, swapDest, fresh, true) != EQUIP_ERR_OK)
    {
        if (Item* created = target->GetItemByGuid(freshGuid))
            target->DestroyItem(created->GetBagSlot(), created->GetSlot(), true);
        outStatus = "refused";
        outCode = "core-refused";
        return false;
    }

    target->SwapItem(fresh->GetPos(), swapDest);
    Item* check = target->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
    if (check && check->GetEntry() == itemId)
    {
        outStatus = "equipped";
        outCode.clear();
        return true;
    }

    if (Item* created = target->GetItemByGuid(freshGuid))
        target->DestroyItem(created->GetBagSlot(), created->GetSlot(), true);
    outStatus = "refused";
    outCode = "core-refused";
    return false;
}

} // namespace

void InitGearIndex()
{
    auto const start = std::chrono::steady_clock::now();
    GearIndexState& idx = Index();
    for (auto& v : idx.bySlot)
        v.clear();
    idx.byId.clear();
    idx.totalCount = 0;

    ItemTemplateContainer const& store = ObjectMgr::instance()->GetItemTemplateStore();
    for (auto const& [id, tpl] : store)
    {
        if (!ai::IsClassicItemCandidate(id, tpl.GetRequiredExpansion(), tpl.GetQuality(), tpl.RandomBonusListTemplateId))
            continue;
        if (tpl.GetClass() != ITEM_CLASS_WEAPON && tpl.GetClass() != ITEM_CLASS_ARMOR)
            continue;

        ai::GearItemCandidate cand;
        cand.itemId = id;
        cand.requiredExpansion = tpl.GetRequiredExpansion();
        cand.randomBonusListTemplateId = tpl.RandomBonusListTemplateId;
        cand.allowableClass = tpl.GetAllowableClass();
        cand.itemLevel = static_cast<uint16>(tpl.GetBaseItemLevel());
        cand.requiredLevel = static_cast<uint8>(std::min<uint32>(tpl.GetBaseRequiredLevel(), 255u));
        cand.quality = static_cast<uint8>(tpl.GetQuality());
        cand.inventoryType = static_cast<uint8>(tpl.GetInventoryType());
        cand.itemClass = static_cast<uint8>(tpl.GetClass());
        cand.subClass = static_cast<uint8>(tpl.GetSubClass());
        cand.unique = (tpl.GetMaxCount() == 1);

        bool mapped = false;
        for (uint8 slot : ai::GearSetSlotOrder())
        {
            if (ai::InventoryTypeFitsSlot(cand.inventoryType, slot))
            {
                idx.bySlot[slot].push_back(cand);
                mapped = true;
            }
        }
        if (mapped)
        {
            idx.byId.emplace(id, cand);
            ++idx.totalCount;
        }
    }

    idx.initialized = true;
    auto const elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();
    LogGearIndexBuilt(idx.totalCount, elapsedMs);
}

uint32 GearIndexItemCount()
{
    if (!Index().initialized)
        InitGearIndex();
    return Index().totalCount;
}

std::vector<ai::GearItemCandidate> const& SlotCandidates(uint8 slot)
{
    if (!Index().initialized)
        InitGearIndex();
    static std::vector<ai::GearItemCandidate> const kEmpty;
    return slot < Index().bySlot.size() ? Index().bySlot[slot] : kEmpty;
}

ai::GearItemCandidate const* FindCandidate(uint32 itemId)
{
    if (!Index().initialized)
        InitGearIndex();
    auto const it = Index().byId.find(itemId);
    return it != Index().byId.end() ? &it->second : nullptr;
}

std::vector<GearAuditEntry> AuditGearIndex(uint32 level)
{
    if (!Index().initialized)
        InitGearIndex();

    uint32 const clampedLevel = std::clamp<uint32>(level, 1, 60);
    uint8 const maxQ = ai::TargetMaxQualityForLevel(clampedLevel);
    ai::GearLevelBracket const bracket = ai::LevelBracketForLevel(clampedLevel);

    std::vector<GearAuditEntry> out;
    for (uint8 slot : ai::GearSetSlotOrder())
    {
        uint32 count = 0;
        for (ai::GearItemCandidate const& c : Index().bySlot[slot])
        {
            if (c.quality <= maxQ &&
                TortoiseBots::GearEffectiveRequiredLevel(c.requiredLevel, c.itemLevel) <= bracket.maxRequiredLevel &&
                c.itemLevel >= bracket.minItemLevel &&
                c.itemLevel <= bracket.maxItemLevel)
            {
                ++count;
            }
        }
        out.push_back({ slot, count });
    }
    return out;
}

// The pieces the module itself put on the bot. They are the only origin the snapshot read-out can name (`source=spawn`);
// a piece a later top-up left in place keeps its record, and a replaced slot compares false and answers `unknown`.
static void NoteSpawnKit(Player* target, GearSetOutcome const& outcome)
{
    for (GearSlotResult const& slot : outcome.slots)
        if (slot.status == "equipped")
            if (Item* worn = target->GetItemByPos(INVENTORY_SLOT_BAG_0, slot.slot))
                origin::NoteKitPiece(target->GetGUID().GetCounter(), slot.slot, slot.itemId,
                    worn->GetGUID().GetCounter());
}

// The ammunition a ranged weapon needs against what the bags really hold: a gun with only arrows in the bags is a dud
// (auto shot never fires). A bot with no ammunition at all keeps the old free choice, so a seed is never left unarmed
// while its ammo is handed out.
struct BagAmmo
{
    bool arrows = false;
    bool bullets = false;
};

BagAmmo ReadBagAmmo(Player* target)
{
    BagAmmo ammo;
    if (!target)
        return ammo;
    auto checkItem = [&ammo](Item* item)
    {
        ItemTemplate const* tpl = item ? item->GetTemplate() : nullptr;
        if (!tpl || tpl->GetClass() != ITEM_CLASS_PROJECTILE)
            return;
        if (tpl->GetSubClass() == ITEM_SUBCLASS_ARROW)
            ammo.arrows = true;
        else if (tpl->GetSubClass() == ITEM_SUBCLASS_BULLET)
            ammo.bullets = true;
    };
    for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
    {
        Bag* container = target->GetBagByPos(bag);
        if (!container)
            continue;
        for (uint32 slot = 0; slot < container->GetBagSize(); ++slot)
            checkItem(container->GetItemByPos(static_cast<uint8>(slot)));
    }
    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
        checkItem(target->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
    return ammo;
}

bool RangedPickMatchesBagAmmo(ItemTemplate const* proto, BagAmmo const& ammo)
{
    if (!proto || proto->GetClass() != ITEM_CLASS_WEAPON)
        return true;
    uint32 const subClass = proto->GetSubClass();
    if (subClass == ITEM_SUBCLASS_WEAPON_GUN)
        return !ammo.arrows || ammo.bullets;
    if (subClass == ITEM_SUBCLASS_WEAPON_BOW || subClass == ITEM_SUBCLASS_WEAPON_CROSSBOW)
        return !ammo.bullets || ammo.arrows;
    return true;
}

GearSetOutcome TopUpGearForTarget(Player* target, uint32 levelArg, uint32 slotMask)
{
    GearSetOutcome outcome;
    if (!target)
    {
        outcome.errorCode = "no-such-player";
        outcome.errorDetail = "target is null";
        return outcome;
    }

    if (!Index().initialized)
        InitGearIndex();

    uint8 const playerClass = target->GetClass();
    uint32 specId = sRandomItemMgr.GetPlayerSpecId(target);
    if (!specId)
        specId = sRandomItemMgr.GetFallbackSpecId(playerClass);
    std::string const canonicalSpec = ai::CanonicalSpecName(playerClass, sRandomItemMgr.GetSpecName(specId));

    uint32 const level = levelArg > 0 ? std::clamp<uint32>(levelArg, 1, 60) : std::clamp<uint32>(target->GetLevel(), 1, 60);
    uint8 const maxQuality = ai::TargetMaxQualityForLevel(level);
    uint8 const minQuality = static_cast<uint8>(TortoiseBots::GearQualityFloor(level, false));
    // Gear of the bot's own level (TbGearPoolPure.h): item level = required level + 5 on Forever, so a level-15 bot
    // targets item level 12..20. A slot with nothing in the band widens down to its bracket floor.
    PoolIlvlWindow const win = PoolGearWindow(level, sPlayerbotAIConfig.randomGearMaxItemLevelAboveLevel,
        sPlayerbotAIConfig.randomGearMaxLevel);
    bool const canDualWield = target->CanDualWield();
    BagAmmo const bagAmmo = ReadBagAmmo(target);

    outcome.ok = true;
    outcome.specName = canonicalSpec;
    outcome.level = level;
    outcome.maxQuality = maxQuality;

    bool mainHandIsTwoHanded = false;
    if (Item* mainHand = target->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND))
        if (ItemTemplate const* tpl = mainHand->GetTemplate())
            mainHandIsTwoHanded = tpl->GetInventoryType() == INVTYPE_2HWEAPON;

    // A worn off-hand outside the mask is earned gear and stays: a two-hander may not replace the main hand either.
    bool const offhandIsReplaced = (slotMask & (1u << EQUIPMENT_SLOT_OFFHAND)) != 0;
    bool const keepWornOffhand = !offhandIsReplaced &&
        target->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND) != nullptr;

    std::vector<uint32> alreadyPicked;
    for (uint8 paired : { EQUIPMENT_SLOT_FINGER1, EQUIPMENT_SLOT_FINGER2, EQUIPMENT_SLOT_TRINKET1, EQUIPMENT_SLOT_TRINKET2 })
        if (Item* worn = target->GetItemByPos(INVENTORY_SLOT_BAG_0, paired))
            alreadyPicked.push_back(worn->GetEntry());

    for (uint8 slot : ai::GearSetSlotOrder())
    {
        if (!(slotMask & (1u << slot)))
            continue;

        GearSlotResult res;
        res.slot = slot;

        if (slot == EQUIPMENT_SLOT_OFFHAND && mainHandIsTwoHanded)
        {
            res.status = "refused";
            res.code = "two-hand";
            outcome.slots.push_back(res);
            ++outcome.failed;
            continue;
        }

        bool const allowTwoHand = slot != EQUIPMENT_SLOT_MAINHAND || !keepWornOffhand;
        uint32 curMin = win.minIlvl;
        std::vector<ai::GearItemCandidate> ranked;
        for (;;)
        {
            ranked = ai::FilterCandidatesForSlot(
                Index().bySlot[slot], playerClass, canonicalSpec, level, slot, maxQuality, canDualWield,
                mainHandIsTwoHanded, alreadyPicked);
            ranked.erase(std::remove_if(ranked.begin(), ranked.end(),
                [minQuality, curMin, &win, level](ai::GearItemCandidate const& c)
                {
                    return c.quality < minQuality || c.itemLevel < curMin || c.itemLevel > win.maxIlvl ||
                        !SourceGateAllowsAtLevel(c.itemId, level);
                }), ranked.end());
            if (!allowTwoHand)
                ranked.erase(std::remove_if(ranked.begin(), ranked.end(),
                    [](ai::GearItemCandidate const& c) { return c.inventoryType == INVTYPE_2HWEAPON; }), ranked.end());
            if (!ranked.empty())
                break;
            uint32 const widened = PoolWindowWidenedMin(curMin, ai::LevelBracketForLevel(level).minItemLevel);
            if (widened == curMin)
                break;
            curMin = widened;
        }

        if (ranked.empty())
        {
            res.status = "refused";
            res.code = "no-item";
            outcome.slots.push_back(res);
            ++outcome.failed;
            continue;
        }

        for (ai::GearItemCandidate& c : ranked)
            if (ItemTemplate const* tpl = sObjectMgr->GetItemTemplate(c.itemId))
            {
                ItemSpecType itSpec;
                c.score = sRandomItemMgr.CalculateStatWeight(playerClass, static_cast<uint8>(specId), tpl, itSpec);
            }
        ai::SortCandidatesForSlot(ranked);
        if (slot == EQUIPMENT_SLOT_RANGED)
            ranked.erase(std::remove_if(ranked.begin(), ranked.end(),
                [&bagAmmo](ai::GearItemCandidate const& c)
                {
                    return !RangedPickMatchesBagAmmo(sObjectMgr->GetItemTemplate(c.itemId), bagAmmo);
                }), ranked.end());

        bool equippedSlot = false;
        std::string lastFailCode = "no-item";
        for (ai::GearItemCandidate const& cand : ranked)
        {
            bool const twoHander = cand.inventoryType == INVTYPE_2HWEAPON;
            uint16 dest = 0;
            // The core's slot rules (proficiency, level, class, a two-hander taking the pair's off hand), with the
            // worn piece still in place. Only a passing candidate may spend it.
            if (target->CanEquipNewItem(slot, dest, cand.itemId, true) != EQUIP_ERR_OK)
                continue;

            Item* worn = target->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
            if (worn && worn->GetEntry() == cand.itemId)
            {
                res.itemId = cand.itemId;
                res.itemLevel = cand.itemLevel;
                res.score = cand.score;
                res.status = "kept";
                equippedSlot = true;
                alreadyPicked.push_back(cand.itemId);
                break;
            }

            // The top-up only touches empty or clearly outdated slots, so the worn piece is spent, not stowed: TB's
            // seed destroys it too, and a pool bot gets no saleable bag trash.
            if (worn)
            {
                target->DestroyItem(worn->GetBagSlot(), worn->GetSlot(), true);
                worn = nullptr;
            }
            if (slot == EQUIPMENT_SLOT_MAINHAND && twoHander)
            {
                if (Item* off = target->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND))
                    target->DestroyItem(off->GetBagSlot(), off->GetSlot(), true);
                if (target->CanEquipNewItem(slot, dest, cand.itemId, false) != EQUIP_ERR_OK)
                {
                    lastFailCode = "core-refused";
                    continue;
                }
            }

            Item* equipped = target->EquipNewItem(dest, cand.itemId, ItemContext::NONE, true);
            Item* check = target->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
            if (equipped && check && check->GetEntry() == cand.itemId)
            {
                res.itemId = cand.itemId;
                res.itemLevel = cand.itemLevel;
                res.score = cand.score;
                res.status = "equipped";
                equippedSlot = true;
                alreadyPicked.push_back(cand.itemId);
                if (slot == EQUIPMENT_SLOT_MAINHAND)
                    mainHandIsTwoHanded = twoHander;
                ApplyBotGearEnchant(target, check, slot);
                ++outcome.equipped;
                break;
            }

            lastFailCode = "core-refused";
            if (equipped)
                target->DestroyItem(equipped->GetBagSlot(), equipped->GetSlot(), true);
        }

        if (!equippedSlot)
        {
            res.status = "refused";
            res.code = lastFailCode;
            ++outcome.failed;
        }
        outcome.slots.push_back(res);
    }

    NoteSpawnKit(target, outcome);
    return outcome;
}

struct GearEnchantCandidate
{
    uint32 spellId = 0;
    uint32 enchantId = 0;
    uint32 slotMask = 0;
    uint32 minLevel = 0;
    int32 allowableClass = 0;
    uint8 requiredHireTier = 0;
    bool premium = false;
    bool combatFallback = false;
};

static bool IsCombatFallbackEnchant(uint32 enchantId)
{
    SpellItemEnchantmentEntry const* pEnchant = sSpellItemEnchantmentStore.LookupEntry(enchantId);
    if (!pEnchant)
        return false;
    for (int s = 0; s < 3; ++s)
    {
        switch (pEnchant->Effect[s])
        {
            case 1: // combat spell proc
            case 2: // weapon damage / scope
            case 4: // armor
            case 5: // stat / resistance
                return true;
            case 3: // equip spell
            {
                SpellInfo const* spellInfo = pEnchant->EffectArg[s]
                    ? sSpellMgr->GetSpellInfo(pEnchant->EffectArg[s], DIFFICULTY_NONE) : nullptr;
                if (!spellInfo)
                    continue;
                for (SpellEffectInfo const& eff : spellInfo->GetEffects())
                {
                    if (eff.Effect != SPELL_EFFECT_APPLY_AURA)
                        continue;
                    switch (eff.ApplyAuraName)
                    {
                        case SPELL_AURA_MOD_STAT:
                        case SPELL_AURA_MOD_RESISTANCE:
                        case SPELL_AURA_MOD_DAMAGE_DONE:
                        case SPELL_AURA_MOD_HEALING_DONE:
                        case SPELL_AURA_MOD_INCREASE_HEALTH:
                        case SPELL_AURA_MOD_INCREASE_ENERGY:
                        case SPELL_AURA_MOD_INCREASE_SPEED:
                        case SPELL_AURA_PROC_TRIGGER_SPELL:
                        case SPELL_AURA_PROC_TRIGGER_DAMAGE:
                        case SPELL_AURA_MOD_DODGE_PERCENT:
                        case SPELL_AURA_MOD_BLOCK_PERCENT:
                        case SPELL_AURA_MOD_WEAPON_CRIT_PERCENT:
                        case SPELL_AURA_MOD_HIT_CHANCE:
                        case SPELL_AURA_MOD_SPELL_HIT_CHANCE:
                        case SPELL_AURA_MOD_SPELL_CRIT_CHANCE:
                        case SPELL_AURA_MOD_CASTING_SPEED_NOT_STACK:
                        case SPELL_AURA_MOD_POWER_REGEN:
                        case SPELL_AURA_MOD_ATTACK_POWER:
                        case SPELL_AURA_MOD_RANGED_ATTACK_POWER:
                        case SPELL_AURA_MOD_RANGED_HASTE:
                        case SPELL_AURA_MELEE_SLOW:
                            return true;
                        case SPELL_AURA_MOD_SKILL:
                            if (eff.MiscValue == SKILL_DEFENSE)
                                return true;
                            break;
                        default:
                            break;
                    }
                }
                break;
            }
            default:
                break;
        }
    }
    return false;
}

static uint32 PermanentEnchantIdOfSpell(SpellInfo const* spell)
{
    if (!spell)
        return 0;
    for (SpellEffectInfo const& effect : spell->GetEffects())
        if (effect.Effect == SPELL_EFFECT_ENCHANT_ITEM && effect.MiscValue > 0)
            return uint32(effect.MiscValue);
    return 0;
}

// One-time catalogue of all Classic/Forever permanent enchants: both Enchanting
// (SKILL_ENCHANTING, including neck and off-hand frills) and non-Enchanting
// permanent enchant items (armor kits, scopes, shield spikes, arcanums,
// shoulder enchants).
static std::vector<GearEnchantCandidate> const& GearEnchantCatalogue()
{
    static std::vector<GearEnchantCandidate> const entries = []
    {
        std::vector<GearEnchantCandidate> out;
        std::unordered_set<uint32> seenSpells;

        auto const& trainerBySpell = TortoiseBots::professions::TrainerMinSkillBySpell();
        auto const& recipeBySpell = TortoiseBots::professions::RecipeItemBySpell();

        // 1. Classic Enchanting spells (skill 333).
        for (SkillLineAbilityEntry const* ability : sSkillLineAbilityStore)
        {
            if (!ability || ability->Spell <= 0 || !ability->SkillLine)
                continue;
            if (Player::GetClassicProfessionSkill(ability->SkillLine) != SKILL_ENCHANTING)
                continue;
            uint32 const spellId = uint32(ability->Spell);
            if (!seenSpells.insert(spellId).second)
                continue;

            SpellInfo const* spell = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
            if (!spell)
                continue;
            uint32 const enchantId = PermanentEnchantIdOfSpell(spell);
            if (!enchantId)
                continue;
            bool skipSpell = false;
            for (SpellEffectInfo const& eff : spell->GetEffects())
                if (eff.Effect == SPELL_EFFECT_CREATE_ITEM || eff.Effect == SPELL_EFFECT_SKILL_STEP)
                    skipSpell = true;
            if (skipSpell)
                continue;

            uint32 const slotMask = EnchantEquipSlotMaskForMasks(
                spell->EquippedItemClass, spell->EquippedItemSubClassMask, spell->EquippedItemInventoryTypeMask);
            if (!slotMask)
                continue;

            auto const trainerIt = trainerBySpell.find(spellId);
            auto const itemIt = recipeBySpell.find(spellId);
            ItemTemplate const* recipe = itemIt != recipeBySpell.end()
                ? sObjectMgr->GetItemTemplate(itemIt->second) : nullptr;
            bool const fromTrainer = trainerIt != trainerBySpell.end();
            uint32 const reqRepFaction = (!fromTrainer && recipe) ? recipe->GetRequiredReputationFaction() : 0u;
            uint32 reqSkill = TortoiseBots::GuildOrders::EnchantReqSkillCombine(
                fromTrainer, fromTrainer ? trainerIt->second : 0,
                recipe != nullptr, recipe ? recipe->GetRequiredSkillRank() : 0);
            // Starter bracer enchant (7418) is auto-learned at skill 1 with no trainer or recipe row.
            if (reqSkill == 0 && spellId == 7418)
                reqSkill = 1;
            if (reqSkill == 0)
                continue;

            GearEnchantCandidate cand;
            cand.spellId = spellId;
            cand.enchantId = enchantId;
            cand.slotMask = slotMask;
            cand.minLevel = EnchantMinLevelForSkill(reqSkill);
            cand.allowableClass = 0;
            cand.requiredHireTier = EnchantRequiredHireTier(spellId, reqRepFaction);
            cand.premium = IsPremiumEnchantSpell(spellId);
            cand.combatFallback = IsCombatFallbackEnchant(enchantId);
            out.push_back(cand);
        }

        // 2. Non-Enchanting permanent enchant items (armor kits, scopes, spikes, arcanums, shoulders).
        std::unordered_map<uint32, GearEnchantCandidate> itemEnchants;
        for (auto const& [itemId, tpl] : sObjectMgr->GetItemTemplateStore())
        {
            if (tpl.GetRequiredExpansion() != 0)
                continue;
            std::string const name = tpl.GetDefaultLocaleName();
            if (IsExcludedEnchantItemName(name))
                continue;
            uint32 const minLevel = NonEnchantingItemMinLevel(tpl.GetBaseRequiredLevel(), tpl.GetBaseItemLevel());
            if (minLevel == 0)
                continue;
            uint32 const reqRepFaction = tpl.GetRequiredReputationFaction();

            for (ItemEffectEntry const* eff : tpl.Effects)
            {
                if (!eff || eff->SpellID <= 0 || eff->TriggerType != ITEM_SPELLTRIGGER_ON_USE)
                    continue;
                uint32 const spellId = uint32(eff->SpellID);
                if (seenSpells.count(spellId))
                    continue;
                SpellInfo const* spell = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
                uint32 const enchantId = PermanentEnchantIdOfSpell(spell);
                if (!enchantId)
                    continue;
                uint32 const slotMask = EnchantEquipSlotMaskForMasks(
                    spell->EquippedItemClass, spell->EquippedItemSubClassMask, spell->EquippedItemInventoryTypeMask);
                if (!slotMask)
                    continue;

                uint8 const requiredHireTier = EnchantRequiredHireTier(spellId, reqRepFaction);
                auto it = itemEnchants.find(spellId);
                if (it == itemEnchants.end() || requiredHireTier < it->second.requiredHireTier ||
                    (requiredHireTier == it->second.requiredHireTier && minLevel < it->second.minLevel))
                {
                    GearEnchantCandidate cand;
                    cand.spellId = spellId;
                    cand.enchantId = enchantId;
                    cand.slotMask = slotMask;
                    cand.minLevel = minLevel;
                    cand.allowableClass = tpl.GetAllowableClass();
                    cand.requiredHireTier = requiredHireTier;
                    cand.premium = IsPremiumEnchantSpell(spellId);
                    cand.combatFallback = IsCombatFallbackEnchant(enchantId);
                    itemEnchants[spellId] = cand;
                }
            }
        }

        for (auto const& [spellId, cand] : itemEnchants)
            out.push_back(cand);

        return out;
    }();
    return entries;
}

static uint32 PickFallbackEnchantSpell(Player* target, Item* item, uint32 specId, uint8 slot,
    bool isHired, uint8 hireTier, uint8* outRequiredTier = nullptr)
{
    if (outRequiredTier)
        *outRequiredTier = 0;
    ItemTemplate const* proto = item->GetTemplate();
    if (!proto)
        return 0;
    uint32 const botLevel = target->GetLevel();
    uint8 const quality = uint8(proto->GetQuality());
    uint32 const minBotLevel = sPlayerbotAIConfig.minEnchantingBotLevel;
    if (botLevel < minBotLevel || quality < TortoiseBots::enchant::kQualityUncommon)
        return 0;

    uint8 const playerClass = target->GetClass();
    uint32 const classBit = playerClass > 0 ? (uint32(1u) << (playerClass - 1)) : 0u;
    uint32 bestSpell = 0;
    uint32 bestScore = 0;
    uint32 bestMinLevel = 0;
    uint8 bestRequiredTier = 0;

    for (GearEnchantCandidate const& entry : GearEnchantCatalogue())
    {
        if ((entry.slotMask & (uint32(1u) << slot)) == 0)
            continue;
        if (entry.allowableClass != 0 && entry.allowableClass != -1 && (uint32(entry.allowableClass) & classBit) == 0)
            continue;
        if (!FallbackEnchantAllowedWithPolicy(entry.minLevel, entry.premium, entry.requiredHireTier,
                botLevel, minBotLevel, quality, isHired, hireTier))
            continue;
        SpellInfo const* spell = sSpellMgr->GetSpellInfo(entry.spellId, DIFFICULTY_NONE);
        if (!spell || !item->IsFitToSpellRequirements(spell))
            continue;

        uint32 score = sRandomItemMgr.CalculateEnchantWeight(playerClass, static_cast<uint8>(specId), entry.enchantId);
        if (!score)
            score = sRandomItemMgr.CalculateProcEnchantWeight(playerClass, static_cast<uint8>(specId), entry.enchantId);
        if (FallbackEnchantRankBetter(score, entry.combatFallback, entry.minLevel, entry.spellId,
                bestScore, bestMinLevel, bestSpell))
        {
            bestScore = score;
            bestMinLevel = entry.minLevel;
            bestSpell = entry.spellId;
            bestRequiredTier = entry.requiredHireTier;
        }
    }
    if (outRequiredTier)
        *outRequiredTier = bestRequiredTier;
    return bestSpell;
}

// Applies a level- and quality-fitting permanent enchant to green-or-better
// gear for bots at or above minEnchantingBotLevel. Premium enchants land only
// on blue or epic items; reputation and raid enchants land only on hired
// mercenaries whose contract tier unlocks them. At level 60, prefers the armory
// spec table choice (TbSpecEnchant) when it passes those gates and fits the
// worn item (unless a hired mercenary's unlocked tier offers a tier enchant for
// the slot); otherwise falls back to the unified permanent-enchant catalogue so
// every enchantable slot receives a fitting enchant.
static void ApplySpecEnchant(Player* target, Item* item, uint32 specId, std::string const& spec, uint8 slot)
{
    ItemTemplate const* proto = item ? item->GetTemplate() : nullptr;
    if (!proto)
        return;
    uint8 const quality = uint8(proto->GetQuality());
    if (target->GetLevel() < sPlayerbotAIConfig.minEnchantingBotLevel ||
        quality < TortoiseBots::enchant::kQualityUncommon)
        return;

    bool const isHired = HireLifecycle::Instance().IsHired(target->GetGUID());
    uint8 const hireTier = isHired ? HireLifecycle::Instance().GearTier(target->GetGUID()) : 0u;

    uint32 spellId = 0;
    TortoiseBots::enchant::SpecEnchantDecision const choice = TortoiseBots::enchant::SpecEnchantFor(
        uint8(target->GetClass()), spec, slot, target->GetLevel(), quality);
    if (choice.verdict == TortoiseBots::enchant::SpecEnchantVerdict::Apply &&
        EnchantSpellPolicyAllowed(choice.spellId, 0, quality, isHired, hireTier))
    {
        if (SpellInfo const* preferred = sSpellMgr->GetSpellInfo(choice.spellId, DIFFICULTY_NONE))
            if (item->IsFitToSpellRequirements(preferred))
                spellId = choice.spellId;
    }
    if (!spellId)
        spellId = PickFallbackEnchantSpell(target, item, specId, slot, isHired, hireTier);
    else if (isHired && hireTier > 0)
    {
        uint8 fallbackTier = 0;
        uint32 const tierSpell = PickFallbackEnchantSpell(target, item, specId, slot, isHired, hireTier, &fallbackTier);
        if (tierSpell && fallbackTier > 0)
            spellId = tierSpell;
    }
    if (!spellId)
        return;
    SpellInfo const* spell = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!spell)
        return;
    if (!item->IsFitToSpellRequirements(spell))
        return;
    for (SpellEffectInfo const& effect : spell->GetEffects())
        if (effect.Effect == SPELL_EFFECT_ENCHANT_ITEM && effect.MiscValue > 0)
        {
            target->ApplyEnchantment(item, PERM_ENCHANTMENT_SLOT, false);
            item->SetEnchantment(PERM_ENCHANTMENT_SLOT, uint32(effect.MiscValue), 0, 0);
            target->ApplyEnchantment(item, PERM_ENCHANTMENT_SLOT, true);
            return;
        }
}

void ApplyBotGearEnchant(Player* target, Item* item, uint8 slot)
{
    if (!target || !item || item->GetEnchantmentId(PERM_ENCHANTMENT_SLOT) != 0)
        return;
    uint8 const playerClass = target->GetClass();
    uint32 specId = sRandomItemMgr.GetPlayerSpecId(target);
    if (!specId)
        specId = sRandomItemMgr.GetFallbackSpecId(playerClass);
    std::string const canonicalSpec = ai::CanonicalSpecName(playerClass, sRandomItemMgr.GetSpecName(specId));
    ApplySpecEnchant(target, item, specId, canonicalSpec, slot);
}

GearSetOutcome SeedGearForTarget(Player* target, uint32 levelArg)
{
    GearSetOutcome outcome;
    if (!target)
    {
        outcome.errorCode = "no-such-player";
        outcome.errorDetail = "target is null";
        return outcome;
    }

    if (!Index().initialized)
        InitGearIndex();

    uint32 const level = levelArg > 0 ? std::clamp<uint32>(levelArg, 1, 60)
                                      : std::clamp<uint32>(target->GetLevel(), 1, 60);
    if (!TortoiseBots::SpawnSeedReady(level))
    {
        outcome.errorCode = "below-level";
        outcome.errorDetail = "a spawn below level 5 keeps the starter outfit";
        return outcome;
    }

    uint8 const playerClass = target->GetClass();
    uint32 specId = sRandomItemMgr.GetPlayerSpecId(target);
    if (!specId)
        specId = sRandomItemMgr.GetFallbackSpecId(playerClass);
    std::string const canonicalSpec = ai::CanonicalSpecName(playerClass, sRandomItemMgr.GetSpecName(specId));

    // Gear of the bot's own level (TbGearPoolPure.h): item level = required level + 5 on Forever, so a level-15 bot
    // targets item level 12..20. A slot with nothing in the band widens down to its bracket floor.
    PoolIlvlWindow const win = PoolGearWindow(level, sPlayerbotAIConfig.randomGearMaxItemLevelAboveLevel,
        sPlayerbotAIConfig.randomGearMaxLevel);
    bool const canDualWield = target->CanDualWield();
    BagAmmo const bagAmmo = ReadBagAmmo(target);

    TortoiseBots::GearSeedQualityPlan const plan = TortoiseBots::SeedQualityPlan(level);
    uint8 const fallbackQuality = TortoiseBots::SeedFallbackQuality(plan.baseQuality);

    outcome.ok = true;
    outcome.specName = canonicalSpec;
    outcome.level = level;
    outcome.maxQuality = plan.upgradedQuality;

    bool mainHandIsTwoHanded = false;
    if (Item* mainHand = target->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND))
        if (ItemTemplate const* tpl = mainHand->GetTemplate())
            mainHandIsTwoHanded = tpl->GetInventoryType() == INVTYPE_2HWEAPON;

    auto rollBelow = [](uint32 bound) { return bound > 1 ? urand(0, bound - 1) : 0u; };

    // The slots that can actually wear the upgraded quality after every shared filter. The upgraded count is rolled
    // inside the band and spread over those slots, so no green or blue is spent on a slot that would stay empty.
    std::vector<uint32> upgradedEligible;
    for (uint8 slot : ai::GearSetSlotOrder())
    {
        std::vector<ai::GearItemCandidate> pool = ai::FilterCandidatesForSlot(
            Index().bySlot[slot], playerClass, canonicalSpec, level, slot, plan.upgradedQuality, canDualWield,
            mainHandIsTwoHanded);
        pool.erase(std::remove_if(pool.begin(), pool.end(),
            [&plan, &win, level](ai::GearItemCandidate const& c)
            {
                return c.quality < plan.baseQuality || c.itemLevel > win.maxIlvl ||
                    !SourceGateAllowsAtLevel(c.itemId, level) ||
                    GearBlacklistBlocks(sPlayerbotAIConfig.randomGearBlacklist, c.itemId);
            }), pool.end());
        if (!pool.empty())
            upgradedEligible.push_back(slot);
    }
    std::vector<uint32> const upgradedSlots = TortoiseBots::SeedChooseUpgradedSlots(upgradedEligible,
        TortoiseBots::SeedUpgradedSlotCount(plan, rollBelow), rollBelow);

    std::vector<uint32> alreadyPicked;
    for (uint8 slot : ai::GearSetSlotOrder())
    {
        bool const upgraded = std::find(upgradedSlots.begin(), upgradedSlots.end(), slot) != upgradedSlots.end();
        uint8 maxQuality = upgraded ? plan.upgradedQuality : plan.baseQuality;

        GearSlotResult res;
        res.slot = slot;

        if (slot == EQUIPMENT_SLOT_OFFHAND && mainHandIsTwoHanded)
        {
            res.status = "refused";
            res.code = "two-hand";
            outcome.slots.push_back(res);
            ++outcome.failed;
            continue;
        }

        auto fitting = [&](uint8 qualityCap, uint8 qualityFloor, uint32 minIlvl)
        {
            std::vector<ai::GearItemCandidate> out = ai::FilterCandidatesForSlot(
                Index().bySlot[slot], playerClass, canonicalSpec, level, slot, qualityCap, canDualWield,
                mainHandIsTwoHanded, alreadyPicked);
            out.erase(std::remove_if(out.begin(), out.end(),
                [qualityFloor, minIlvl, &win, level](ai::GearItemCandidate const& c)
                {
                    return c.quality < qualityFloor || c.itemLevel < minIlvl || c.itemLevel > win.maxIlvl ||
                        !SourceGateAllowsAtLevel(c.itemId, level) ||
                        GearBlacklistBlocks(sPlayerbotAIConfig.randomGearBlacklist, c.itemId);
                }), out.end());
            return out;
        };

        uint32 curMin = win.minIlvl;
        std::vector<ai::GearItemCandidate> ranked;
        for (;;)
        {
            ranked = fitting(maxQuality, plan.baseQuality, curMin);
            if (ranked.empty() && maxQuality > plan.baseQuality)
            {
                maxQuality = plan.baseQuality;   // the upgrade slot lost its candidate to an earlier pick
                ranked = fitting(maxQuality, plan.baseQuality, curMin);
            }
            if (ranked.empty() && fallbackQuality < plan.baseQuality)
            {
                // Nothing at the green floor: a level-20 slot takes white instead of staying empty.
                maxQuality = fallbackQuality;
                ranked = fitting(maxQuality, fallbackQuality, curMin);
            }
            if (!ranked.empty())
                break;
            uint32 const widened = PoolWindowWidenedMin(curMin, ai::LevelBracketForLevel(level).minItemLevel);
            if (widened == curMin)
                break;
            curMin = widened;
        }

        if (ranked.empty())
        {
            res.status = "refused";
            res.code = "no-item";
            outcome.slots.push_back(res);
            ++outcome.failed;
            continue;
        }

        for (ai::GearItemCandidate& c : ranked)
            if (ItemTemplate const* tpl = sObjectMgr->GetItemTemplate(c.itemId))
            {
                ItemSpecType itSpec;
                c.score = sRandomItemMgr.CalculateStatWeight(playerClass, static_cast<uint8>(specId), tpl, itSpec);
            }
        ai::SortCandidatesForSlot(ranked);
        if (slot == EQUIPMENT_SLOT_RANGED)
            ranked.erase(std::remove_if(ranked.begin(), ranked.end(),
                [&bagAmmo](ai::GearItemCandidate const& c)
                {
                    return !RangedPickMatchesBagAmmo(sObjectMgr->GetItemTemplate(c.itemId), bagAmmo);
                }), ranked.end());

        // Vary the look: the kit picks among the slot's best-fitting items, never always the single best one.
        std::vector<uint32> scores;
        scores.reserve(ranked.size());
        for (ai::GearItemCandidate const& c : ranked)
            scores.push_back(c.score);
        uint32 const window = TortoiseBots::SeedCandidatePickCount(scores);
        if (window > 1)
            std::rotate(ranked.begin(), ranked.begin() + rollBelow(window), ranked.begin() + window);

        bool equippedSlot = false;
        std::string lastFailCode = "no-item";
        for (ai::GearItemCandidate const& cand : ranked)
        {
            bool const twoHander = cand.inventoryType == INVTYPE_2HWEAPON;
            uint16 dest = 0;
            // The core's slot rules with the starter outfit still in place: only a passing candidate is spent.
            if (target->CanEquipNewItem(slot, dest, cand.itemId, true) != EQUIP_ERR_OK)
                continue;

            if (Item* worn = target->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            {
                ItemTemplate const* wornTpl = worn->GetTemplate();
                bool const wornTwoHander = wornTpl && wornTpl->GetInventoryType() == INVTYPE_2HWEAPON;
                target->DestroyItem(worn->GetBagSlot(), worn->GetSlot(), true);
                if (slot == EQUIPMENT_SLOT_MAINHAND && wornTwoHander)
                    if (Item* off = target->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND))
                        target->DestroyItem(off->GetBagSlot(), off->GetSlot(), true);
            }
            if (slot == EQUIPMENT_SLOT_MAINHAND && twoHander)
            {
                if (Item* off = target->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND))
                    target->DestroyItem(off->GetBagSlot(), off->GetSlot(), true);
                if (target->CanEquipNewItem(slot, dest, cand.itemId, false) != EQUIP_ERR_OK)
                {
                    lastFailCode = "core-refused";
                    continue;
                }
            }

            Item* equipped = target->EquipNewItem(dest, cand.itemId, ItemContext::NONE, true);
            Item* check = target->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
            if (equipped && check && check->GetEntry() == cand.itemId)
            {
                res.itemId = cand.itemId;
                res.itemLevel = cand.itemLevel;
                res.score = cand.score;
                res.status = "equipped";
                equippedSlot = true;
                alreadyPicked.push_back(cand.itemId);
                if (slot == EQUIPMENT_SLOT_MAINHAND)
                    mainHandIsTwoHanded = twoHander;
                ApplySpecEnchant(target, check, specId, canonicalSpec, slot);
                ++outcome.equipped;
                break;
            }

            lastFailCode = "core-refused";
            if (equipped)
                target->DestroyItem(equipped->GetBagSlot(), equipped->GetSlot(), true);
        }

        if (!equippedSlot)
        {
            res.status = "refused";
            res.code = lastFailCode;
            ++outcome.failed;
        }
        outcome.slots.push_back(res);
    }

    NoteSpawnKit(target, outcome);
    return outcome;
}

GearSetOutcome SetGearForTarget(Player* target, std::string const& specArg, uint32 levelArg, int32 qualityArg,
    VarietyContext const& variety, uint32 slotMask)
{
    GearSetOutcome outcome;
    if (!target)
    {
        outcome.errorCode = "no-such-player";
        outcome.errorDetail = "target is null";
        return outcome;
    }

    if (!Index().initialized)
        InitGearIndex();

    uint8 const playerClass = target->GetClass();
    uint32 specId = 0;
    std::string canonicalSpec;
    if (!specArg.empty())
    {
        canonicalSpec = ai::CanonicalSpecName(playerClass, specArg);
        specId = sRandomItemMgr.GetSpecIdFor(playerClass, canonicalSpec);
        if (!specId)
        {
            outcome.errorCode = "unknown-spec";
            outcome.errorDetail = specArg + " is not a spec for this class";
            return outcome;
        }
    }
    else
    {
        specId = sRandomItemMgr.GetPlayerSpecId(target);
        if (!specId)
            specId = sRandomItemMgr.GetFallbackSpecId(playerClass);
        canonicalSpec = ai::CanonicalSpecName(playerClass, sRandomItemMgr.GetSpecName(specId));
    }

    uint32 const level = levelArg > 0 ? std::clamp<uint32>(levelArg, 1, 60) : std::clamp<uint32>(target->GetLevel(), 1, 60);
    uint8 const maxQuality = ai::TargetMaxQualityForLevel(level, qualityArg);
    bool const canDualWield = target->CanDualWield();

    outcome.ok = true;
    outcome.specName = canonicalSpec;
    outcome.level = level;
    outcome.maxQuality = maxQuality;

    // Seed from the worn main hand when this pass may not replace it: a masked-out two-hander still rules out filling
    // the off hand. A main hand in the mask is decided by the draw below.
    bool mainHandIsTwoHanded = false;
    if ((slotMask & (uint32(1) << EQUIPMENT_SLOT_MAINHAND)) == 0)
        if (Item* mainHand = target->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND))
            if (ItemTemplate const* tpl = mainHand->GetTemplate())
                mainHandIsTwoHanded = tpl->GetInventoryType() == INVTYPE_2HWEAPON;
    std::vector<uint32> alreadyPicked;
    // The pieces of the masked-out slots are the kit's too: a ring they hold is no candidate for another slot.
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        if ((slotMask & (uint32(1) << slot)) == 0)
            if (Item* kept = target->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                alreadyPicked.push_back(kept->GetEntry());
    BagAmmo const bagAmmo = ReadBagAmmo(target);
    VarietyBudget varietyBudget;
    std::vector<uint16> varietyPickedIlvls;
    std::vector<uint16> varietyBaseIlvls;

    for (uint8 slot : ai::GearSetSlotOrder())
    {
        // A masked-out slot keeps what it wears: a hire's regear redraws its levelled slots without disturbing the
        // contract pieces the tier pass just placed.
        if ((slotMask & (uint32(1) << slot)) == 0)
            continue;
        GearSlotResult res;
        res.slot = slot;

        if (slot == 16 && mainHandIsTwoHanded)
        {
            // Unequip any existing off-hand to bags if possible when wearing a 2H weapon.
            if (Item* oldOh = target->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND))
                target->AutoUnequipOffhandIfNeed(true);
            res.status = "refused";
            res.code = "two-hand";
            outcome.slots.push_back(res);
            continue;
        }

        // Filter slot pool first, then score only fitting candidates.
        std::vector<ai::GearItemCandidate> ranked = ai::FilterCandidatesForSlot(
            Index().bySlot[slot], playerClass, canonicalSpec, level, slot, maxQuality, canDualWield, mainHandIsTwoHanded, alreadyPicked);
        ranked.erase(std::remove_if(ranked.begin(), ranked.end(),
            [level](ai::GearItemCandidate const& c) { return !SourceGateAllowsAtLevel(c.itemId, level); }), ranked.end());
        for (ai::GearItemCandidate& c : ranked)
        {
            if (ItemTemplate const* tpl = sObjectMgr->GetItemTemplate(c.itemId))
            {
                ItemSpecType itSpec;
                c.score = sRandomItemMgr.CalculateStatWeight(playerClass, static_cast<uint8>(specId), tpl, itSpec);
            }
        }
        ai::SortCandidatesForSlot(ranked);
        // The ranged pick follows the ammunition already in the bags: a bot carrying only arrows is never given a gun.
        if (slot == EQUIPMENT_SLOT_RANGED)
            ranked.erase(std::remove_if(ranked.begin(), ranked.end(),
                [&bagAmmo](ai::GearItemCandidate const& c)
                {
                    return !RangedPickMatchesBagAmmo(sObjectMgr->GetItemTemplate(c.itemId), bagAmmo);
                }), ranked.end());

        // At level 60, prepend preferred replacements from gear-replacements.csv when they fit.
        if (level == 60)
        {
            std::vector<uint32> const prefs = ai::PreferredReplacementsFor(playerClass, canonicalSpec, slot);
            std::vector<ai::GearItemCandidate> prefCandidates;
            for (uint32 prefId : prefs)
            {
                auto it = Index().byId.find(prefId);
                if (it == Index().byId.end())
                    continue;
                ai::GearItemCandidate cand = it->second;
                if (!SourceGateAllowsAtLevel(cand.itemId, level))
                    continue;
                if (!ai::CandidateFitsSlotPolicy(cand, playerClass, canonicalSpec, level, slot, maxQuality, canDualWield, mainHandIsTwoHanded))
                    continue;
                if (std::find(alreadyPicked.begin(), alreadyPicked.end(), cand.itemId) != alreadyPicked.end())
                    continue;
                if (ItemTemplate const* tpl = sObjectMgr->GetItemTemplate(cand.itemId))
                {
                    if (slot == EQUIPMENT_SLOT_RANGED && !RangedPickMatchesBagAmmo(tpl, bagAmmo))
                        continue;
                    ItemSpecType itSpec;
                    cand.score = sRandomItemMgr.CalculateStatWeight(playerClass, static_cast<uint8>(specId), tpl, itSpec);
                }
                prefCandidates.push_back(cand);
            }
            if (!prefCandidates.empty())
            {
                // Keep highest-tier fitting replacement first, then generated candidates.
                ranked.insert(ranked.begin(), prefCandidates.begin(), prefCandidates.end());
            }
        }

        // Varied companion gear (issue #26): after the list is final, take a hashed pick from the items that are as
        // good as the best one. Everything else stays behind it as the fallback for a core refusal.
        std::vector<VarietyItem> varietyItems;
        uint32 varietyBestScore = 0;
        size_t varietyPick = 0;
        if (variety.on && !ranked.empty())
        {
            varietyItems.reserve(ranked.size());
            for (ai::GearItemCandidate const& c : ranked)
            {
                ItemTemplate const* tpl = sObjectMgr->GetItemTemplate(c.itemId);
                varietyItems.push_back({ c.itemId, c.score, c.itemLevel, c.quality, tpl && tpl->GetItemSet() != 0 });
            }
            varietyBestScore = varietyItems[0].score;
            std::vector<size_t> const set = VarietyCandidateSet(varietyItems, kVarietyIlvlBand,
                kVarietyScorePercent, false);
            varietyPick = ChooseVaried(varietyItems, set, target->GetGUID().GetCounter(), slot, variety.salt,
                varietyBudget);
            if (varietyPick > 0)
                std::rotate(ranked.begin(), ranked.begin() + std::ptrdiff_t(varietyPick),
                    ranked.begin() + std::ptrdiff_t(varietyPick + 1));
        }

        if (variety.on && variety.regear && !varietyItems.empty())
        {
            Item* worn = target->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
            if (worn)
            {
                uint32 wornScore = 0;
                if (ItemTemplate const* tpl = sObjectMgr->GetItemTemplate(worn->GetEntry()))
                {
                    ItemSpecType itSpec;
                    wornScore = sRandomItemMgr.CalculateStatWeight(playerClass, static_cast<uint8>(specId), tpl, itSpec);
                }
                if (!RegearReplaces(true, worn->GetEntry(), wornScore, varietyBestScore,
                        varietyItems[varietyPick].itemId))
                {
                    res.itemId = worn->GetEntry();
                    res.status = "kept";
                    outcome.slots.push_back(res);
                    continue;
                }
            }
        }

        bool equippedSlot = false;
        std::string lastFailCode = "no-item";
        for (ai::GearItemCandidate const& cand : ranked)
        {
            uint16 dest = 0;
            if (target->CanEquipNewItem(slot, dest, cand.itemId, true) != EQUIP_ERR_OK)
                continue;

            std::string status, code;
            if (EquipCandidateInSlot(target, slot, cand.itemId, status, code, variety.destroyReplaced))
            {
                res.itemId = cand.itemId;
                res.itemLevel = cand.itemLevel;
                res.score = cand.score;
                res.status = status;
                equippedSlot = true;
                alreadyPicked.push_back(cand.itemId);
                // Follow the main hand both ways: a redraw from a two-hander to a one-hander frees the off hand.
                if (slot == EQUIPMENT_SLOT_MAINHAND)
                    mainHandIsTwoHanded = cand.inventoryType == INVTYPE_2HWEAPON;
                if (Item* check = target->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                    ApplySpecEnchant(target, check, specId, canonicalSpec, slot);
                ++outcome.equipped;
                if (variety.on && !varietyItems.empty())
                {
                    VarietyItem picked = varietyItems[0];
                    for (VarietyItem const& vi : varietyItems)
                        if (vi.itemId == cand.itemId)
                        {
                            picked = vi;
                            break;
                        }
                    VarietyCommit(varietyBudget, varietyItems[0], picked);
                    varietyPickedIlvls.push_back(picked.itemLevel);
                    varietyBaseIlvls.push_back(varietyItems[0].itemLevel);
                }
                break;
            }
            if (code == "bags-full")
            {
                lastFailCode = "bags-full";
                break;
            }
            if (lastFailCode == "no-item" && !code.empty())
                lastFailCode = code;
        }

        if (!equippedSlot)
        {
            res.status = "refused";
            res.code = lastFailCode;
            ++outcome.failed;
        }
        outcome.slots.push_back(res);
    }

    if (variety.on)
    {
        outcome.avgIlvlX10 = MeanItemLevelX10(varietyPickedIlvls.data(), varietyPickedIlvls.size());
        outcome.baseAvgIlvlX10 = MeanItemLevelX10(varietyBaseIlvls.data(), varietyBaseIlvls.size());
    }

    return outcome;
}

} // namespace gear
} // namespace TortoiseBots

#endif
