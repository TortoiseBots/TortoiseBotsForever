#pragma once
#include "playerbot/ServerFacade.h"
#include "host/TbItemTemplateHelpers.h"
#include "../../runtime/PlayerbotAIStorage.h" // Headless storage, not Player::GetPlayerbotAI
#include "values/ItemUsageValue.h"
#include "../../runtime/GuildOrderStore.h"
#include "../../runtime/GuildOrderDisenchantPolicy.h"

#include <algorithm>

char * strstri (const char* str1, const char* str2);

namespace ai
{
    // True when the item is reserved for the bot's unfinished guild order and
    // must never be consumed (eaten, drunk, bandaged, potion): the order item
    // itself, the current supply item, a craft-order reagent through the
    // bot's known recipes, or a disenchant service item or result waiting
    // for the mailbox. A set lookup in the store, safe on any thread
    // (the world-thread market service posts through here), and it always
    // protects the live order and supply items even before the map-thread
    // refresh recomputed the set. Mirrors the ITEM_USAGE_GUILD_TASK gate in
    // ItemUsageValue so the eat/drink/potion pickers agree with it.
    inline bool GuildOrderConsumesItem(Player* bot, uint32 itemId)
    {
        return TortoiseBots::GuildOrders::IsOrderProtectedItem(bot, itemId) ||
            TortoiseBots::GuildOrders::DisenchantRowsHoldItem(
                TortoiseBots::GuildOrders::DisenchantQueued(bot->GetGUID().GetCounter()), itemId);
    }
    class IterateItemsVisitor
    {
    public:
        IterateItemsVisitor() {}

        virtual bool Visit(Item* item) = 0;
    };

    class FindItemVisitor : public IterateItemsVisitor {
    public:
        FindItemVisitor() : IterateItemsVisitor(), result(0) {}

        virtual bool Visit(Item* item) override
        {
            if (!Accept(item ? item->GetTemplate() : nullptr) && !Accept(item))
                return true;

            result.push_back(item);
            return true;
        }

        std::list<Item*>& GetResult() { return result; }

    protected:
        virtual bool Accept(ItemTemplate const* proto) = 0;
        virtual bool Accept(Item* item) { return false; };

    private:
        std::list<Item*> result;
    };

    class FindAllItemVisitor : public FindItemVisitor {
    public:
        FindAllItemVisitor() : FindItemVisitor() {}

        virtual bool Accept(ItemTemplate const* proto) override { return true; };
    };

    class FindUsableItemVisitor : public FindItemVisitor {
    public:
        FindUsableItemVisitor(Player* bot) : FindItemVisitor()
        {
            this->bot = bot;
        }

        virtual bool Visit(Item* item) override
        {
            if (bot->CanUseItem(item->GetTemplate()) == EQUIP_ERR_OK)
                return FindItemVisitor::Visit(item);

            return true;
        }

    protected:
        Player* bot;
    };


    class FindItemsByQualityVisitor : public IterateItemsVisitor
    {
    public:
        FindItemsByQualityVisitor(uint32 quality, int count) : IterateItemsVisitor()
        {
            this->quality = quality;
            this->count = count;
        }

        virtual bool Visit(Item* item) override
        {
            if (item->GetTemplate()->GetQuality() != quality)
                return true;

            if (result.size() >= (size_t)count)
                return false;

            result.push_back(item);
            return true;
        }

        std::list<Item*>& GetResult()
        {
            return result;
        }

    private:
        uint32 quality;
        int count;
        std::list<Item*> result;
    };

    class FindItemsToTradeByQualityVisitor : public FindItemsByQualityVisitor
    {
    public:
        FindItemsToTradeByQualityVisitor(uint32 quality, int count) : FindItemsByQualityVisitor(quality, count) {}

        virtual bool Visit(Item* item) override
        {
            if (item->IsSoulBound())
                return true;

            return FindItemsByQualityVisitor::Visit(item);
        }
    };

    class FindItemsByClassVisitor : public IterateItemsVisitor
    {
    public:
        FindItemsByClassVisitor(uint32 itemClass, uint32 itemSubClass)
            : IterateItemsVisitor(), itemClass(itemClass), itemSubClass(itemSubClass) {}

        virtual bool Visit(Item* item) override
        {
            if (item->GetTemplate()->GetClass() != itemClass || item->GetTemplate()->GetSubClass() != itemSubClass)
                return true;

            result.push_back(item);
            return true;
        }

        std::list<Item*>& GetResult()
        {
            return result;
        }

    private:
        uint32 itemClass;
        uint32 itemSubClass;
        std::list<Item*> result;
    };

    class FindItemsToTradeByClassVisitor : public IterateItemsVisitor
    {
    public:
        FindItemsToTradeByClassVisitor(uint32 itemClass, uint32 itemSubClass, int count)
            : IterateItemsVisitor(), count(count), itemClass(itemClass), itemSubClass(itemSubClass) {}

        virtual bool Visit(Item* item) override
        {
            if (item->IsSoulBound())
                return true;

            if (item->GetTemplate()->GetClass() != itemClass || item->GetTemplate()->GetSubClass() != itemSubClass)
                return true;

            if (result.size() >= (size_t)count)
                return false;

            result.push_back(item);
            return true;
        }

        std::list<Item*>& GetResult()
        {
            return result;
        }

    private:
        uint32 itemClass;
        uint32 itemSubClass;
        int count;
        std::list<Item*> result;
    };

    class QueryItemCountVisitor : public IterateItemsVisitor
    {
    public:
        QueryItemCountVisitor(uint32 itemId)
        {
            count = 0;
            this->itemId = itemId;
        }

        virtual bool Visit(Item* item) override
        {
            if (item->GetTemplate()->GetId() == itemId)
                count += item->GetCount();

            return true;
        }

        int GetCount() { return count; }

    protected:
        int count;
        uint32 itemId;
    };


    class QueryNamedItemCountVisitor : public QueryItemCountVisitor
    {
    public:
        QueryNamedItemCountVisitor(std::string name) : QueryItemCountVisitor(0)
        {
            this->name = name;
        }

        virtual bool Visit(Item* item) override
        {
            ItemTemplate const* proto = item->GetTemplate();
            if (proto && proto->GetDefaultLocaleName() && proto->GetDefaultLocaleName()[0] == '\0' && strstri(proto->GetDefaultLocaleName(), name.c_str()))
                count += item->GetCount();

            return true;
        }

    private:
        std::string name;
    };

    class FindNamedItemVisitor : public FindItemVisitor {
    public:
        FindNamedItemVisitor(Player* bot, std::string name) : FindItemVisitor()
        {
            this->name = name;
        }

        virtual bool Accept(ItemTemplate const* proto) override
        {
            return proto && proto->GetDefaultLocaleName() && proto->GetDefaultLocaleName()[0] != '\0' && strstri(proto->GetDefaultLocaleName(), name.c_str());
        }

    private:
        std::string name;
    };

    class FindItemByIdVisitor : public FindItemVisitor {
    public:
        FindItemByIdVisitor(uint32 id) : FindItemVisitor()
        {
            this->id = id;
        }

        virtual bool Accept(ItemTemplate const* proto) override
        {
            return proto->GetId() == id;
        }

    private:
        uint32 id;
    };

    class FindItemByIdsVisitor : public FindItemVisitor {
    public:
        FindItemByIdsVisitor(ItemIds ids) : FindItemVisitor()
        {
            this->ids = ids;
        }

        virtual bool Accept(ItemTemplate const* proto) override
        {
            return ids.find(proto->GetId()) != ids.end();
        }

    private:
        ItemIds ids;
    };

    class FindItemBySlotVisitor : public FindItemVisitor {
    public:
        FindItemBySlotVisitor(Player* bot, uint32 slot) : FindItemVisitor()
        {
            this->bot = bot;
            this->slot = slot;
        }

        virtual bool Accept(ItemTemplate const* proto) override
        {
            (void)proto;
            (void)bot;
            return slot == NULL_SLOT;
        }

    private:
        uint32 slot;
        Player* bot;
    };

    class ListItemsVisitor : public IterateItemsVisitor
    {
    public:
        ListItemsVisitor() : IterateItemsVisitor() {}

        std::map<uint32, int> items;
        std::map<uint32, bool> soulbound;

        virtual bool Visit(Item* item) override
        {
            uint32 id = item->GetTemplate()->GetId();

            if (items.find(id) == items.end())
                items[id] = 0;

            items[id] += item->GetCount();
            soulbound[id] = item->IsSoulBound();
            return true;
        }
    };

    class ItemCountByQuality : public IterateItemsVisitor
    {
    public:
        ItemCountByQuality() : IterateItemsVisitor()
        {
            for (uint32 i = 0; i < MAX_ITEM_QUALITY; ++i)
                count[i] = 0;
        }

        virtual bool Visit(Item* item) override
        {
            count[item->GetTemplate()->GetQuality()]++;
            return true;
        }

    public:
        std::map<uint32, int> count;
    };


    class FindPotionVisitor : public FindUsableItemVisitor
    {
    public:
        FindPotionVisitor(Player* bot, uint32 effectId) : FindUsableItemVisitor(bot), effectId(effectId) {}

        virtual bool Accept(ItemTemplate const* proto) override
        {
            // Turtle 1.18.1 stores combat potions under subclass 0
            // (ITEM_SUBCLASS_CONSUMABLE), not 1 (POTION): every mana/healing
            // potion in the world DB (13444 Major Mana, 13446 Major Healing,
            // ...) is class 0 / subclass 0. The donor's 1-or-3 filter matched
            // nothing here, so "mana potion" never found a bag item and
            // GetRandomPotion seeded nothing (live: 0 potion uses). Accept
            // subclass 0 too; the spell-effect loop below still restricts to
            // true heal/energize items, so food/scrolls cannot slip in.
            if (proto->GetClass() == ITEM_CLASS_CONSUMABLE && (proto->GetSubClass() == ITEM_SUBCLASS_CONSUMABLE || proto->GetSubClass() == ITEM_SUBCLASS_POTION || proto->GetSubClass() == ITEM_SUBCLASS_FLASK))
            {
                for (ItemEffectEntry const* effect : proto->Effects)
                {
                    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(tbhost::GetItemEffectSpellId(effect), DIFFICULTY_NONE);
                    if (!spellInfo)
                        continue;

                    for (size_t i = 0, n = std::min<size_t>(3, spellInfo->GetEffects().size()); i < n; ++i)
                    {
                        SpellEffectInfo const& eff = spellInfo->GetEffects()[i];
                        // Only self mana counts as energize (see BuildPotionCache).
                        if (eff.Effect == effectId &&
                            (effectId != SPELL_EFFECT_ENERGIZE ||
                             (eff.MiscValue == POWER_MANA && eff.TargetA.GetTarget() == TARGET_UNIT_CASTER)))
                            return !GuildOrderConsumesItem(bot, proto->GetId());
                    }
                }
            }
            return false;
        }

    private:
        uint32 effectId;
    };

    class FindFoodVisitor : public FindUsableItemVisitor
    {
    public:
        FindFoodVisitor(Player* bot, uint32 spellCategory, bool conjured = false) : FindUsableItemVisitor(bot)
        {
            this->spellCategory = spellCategory;
            this->conjured = conjured;
        }

        virtual bool Accept(ItemTemplate const* proto) override
        {
            if (proto->GetClass() != ITEM_CLASS_CONSUMABLE ||
                (proto->GetSubClass() != ITEM_SUBCLASS_CONSUMABLE && proto->GetSubClass() != ITEM_SUBCLASS_FOOD_DRINK) ||
                tbhost::GetItemEffectCategory(tbhost::GetItemEffectBySlot(proto, 0)) != spellCategory ||
                (conjured && !proto->IsConjuredConsumable()))
                return false;
            return !GuildOrderConsumesItem(bot, proto->GetId());
        }

    private:
        uint32 spellCategory;
        bool conjured;
    };

    class FindMountVisitor : public FindUsableItemVisitor
    {
    public:
        FindMountVisitor(Player* bot) : FindUsableItemVisitor(bot) {}

        virtual bool Accept(ItemTemplate const* proto) override
        {
            for (ItemEffectEntry const* effect : proto->Effects)
            {
                uint32 const spellId = tbhost::GetItemEffectSpellId(effect);
                if (spellId == 26656)
                    return true;

                SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
                if (!spellInfo)
                    return false;

                for (size_t i = 0, n = std::min<size_t>(3, spellInfo->GetEffects().size()); i < n; ++i)
                {
                    if (spellInfo->GetEffects()[i].ApplyAuraName == SPELL_AURA_MOUNTED)
                        return true;
                }
            }

            return false;
        }

    private:
        uint32 effectId;
    };

    class FindPetVisitor : public FindUsableItemVisitor
    {
    public:
        FindPetVisitor(Player* bot) : FindUsableItemVisitor(bot) {}

        virtual bool Accept(ItemTemplate const* proto) override
        {
            if (proto->GetClass() == ITEM_CLASS_MISCELLANEOUS)
            {
                for (ItemEffectEntry const* effect : proto->Effects)
                {
                    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(tbhost::GetItemEffectSpellId(effect), DIFFICULTY_NONE);
                    if (!spellInfo)
                        return false;

                    // ForeverCore has no summon-critter effect, so no item is a pet item.
                    tbcompat::Unported(tbcompat::Feature::Companions);
                }
            }
            return false;
        }

    };

    class FindAmmoVisitor : public FindUsableItemVisitor
    {
    public:
        FindAmmoVisitor(Player* bot, uint32 weaponType) : FindUsableItemVisitor(bot)
        {
            this->weaponType = weaponType;
        }

        virtual bool Accept(ItemTemplate const* proto) override
        {
            if (proto->GetClass() == ITEM_CLASS_PROJECTILE)
            {
                uint32 subClass = 0;
                switch (weaponType)
                {
                case ITEM_SUBCLASS_WEAPON_GUN:
                    subClass = ITEM_SUBCLASS_BULLET;
                    break;
                case ITEM_SUBCLASS_WEAPON_BOW:
                case ITEM_SUBCLASS_WEAPON_CROSSBOW:
                    subClass = ITEM_SUBCLASS_ARROW;
                    break;
                }

                if (!subClass)
                    return false;

                if (proto->GetSubClass() == subClass)
                    return true;
            }

            if (weaponType == ITEM_SUBCLASS_WEAPON_THROWN && proto->GetSubClass() == ITEM_SUBCLASS_WEAPON_THROWN)
                return true;

            return false;
        }
    private:
        uint32 weaponType;
    };

    // Every Tortoise thrown weapon in the bags (class 2, subclass 16),
    // whatever the tier. Used by the server-managed thrown upgrade ladder
    // (Issue #401): strictly worse tiers are retired when the level tier
    // is known.
    class FindThrownVisitor : public FindUsableItemVisitor
    {
    public:
        FindThrownVisitor(Player* bot) : FindUsableItemVisitor(bot) {}

        virtual bool Accept(ItemTemplate const* proto) override
        {
            return proto->GetClass() == ITEM_CLASS_WEAPON &&
                proto->GetSubClass() == ITEM_SUBCLASS_WEAPON_THROWN;
        }
    };

    class FindQuestItemVisitor : public FindUsableItemVisitor
    {
    public:
        FindQuestItemVisitor(Player* bot) : FindUsableItemVisitor(bot) {}
        virtual bool Accept(ItemTemplate const* proto) override
        {
            if (proto->GetClass() == ITEM_CLASS_QUEST)
            {
                return true;
            }
            return false;
        }
    };

    class FindOpenItemVisitor : public FindUsableItemVisitor
    {
    public:
        FindOpenItemVisitor(Player* bot) : FindUsableItemVisitor(bot) {}

        virtual bool Accept(ItemTemplate const* proto) override { return false; }

        virtual bool Accept(Item* item) override
        {
            ItemTemplate const* proto = item->GetTemplate();

            if (!proto->HasFlag(ITEM_FLAG_HAS_LOOT))
                return false;

            for (ItemEffectEntry const* effect : proto->Effects)
            {
                if (tbhost::GetItemEffectSpellId(effect) > 0)
                    return false;
            }

            if (proto->GetLockID())
                return false;

            return true;
        }
    };

    class FindRecipeVisitor : public FindUsableItemVisitor
    {
    public:
        FindRecipeVisitor(Player* bot, SkillType skill = SKILL_NONE) : FindUsableItemVisitor(bot), skill(skill) {};

        virtual bool Accept(ItemTemplate const* proto) override
        {
            if (proto->GetClass() == ITEM_CLASS_RECIPE)
            {
                if (skill == SKILL_NONE)
                    return true;

                switch (proto->GetSubClass())
                {
                case ITEM_SUBCLASS_LEATHERWORKING_PATTERN:
                    return skill == SKILL_LEATHERWORKING;
                case ITEM_SUBCLASS_TAILORING_PATTERN:
                    return skill == SKILL_TAILORING;
                case ITEM_SUBCLASS_ENGINEERING_SCHEMATIC:
                    return skill == SKILL_ENGINEERING;
                case ITEM_SUBCLASS_BLACKSMITHING:
                    return skill == SKILL_BLACKSMITHING;
                case ITEM_SUBCLASS_COOKING_RECIPE:
                    return skill == SKILL_COOKING;
                case ITEM_SUBCLASS_ALCHEMY_RECIPE:
                    return skill == SKILL_ALCHEMY;
                case ITEM_SUBCLASS_FIRST_AID_MANUAL:
                    return skill == SKILL_FIRST_AID;
                case ITEM_SUBCLASS_ENCHANTING_FORMULA:
                    return skill == SKILL_ENCHANTING;
                case ITEM_SUBCLASS_FISHING_MANUAL:
                    return skill == SKILL_FISHING;
                }
            }
            return false;
        }
    private:
        SkillType skill;
    };

    class FindItemUsageVisitor : public FindItemVisitor
    {
    public:
        FindItemUsageVisitor(Player* bot, ItemUsage usage = ItemUsage::ITEM_USAGE_NONE) : FindItemVisitor(), bot(bot), usage(usage) { context = PlayerbotAIStorage::Instance().GetAI(bot)->GetAiObjectContext();};

        void SetUsage(ItemUsage newUsage = ItemUsage::ITEM_USAGE_NONE) { usage = newUsage; }

        virtual bool Accept(ItemTemplate const* proto) override { return false; }

        virtual bool Accept(Item* item) override
        {
            if (AI_VALUE2_LAZY(ItemUsage, "item usage", ItemQualifier(item).GetQualifier()) == usage)
                return true;

            return false;
        }
    private:
        Player* bot;
        AiObjectContext* context;
        ItemUsage usage;
    };

    class FindVendorItemsVisitor : public FindItemVisitor
    {
    public:
        FindVendorItemsVisitor(Player* bot, bool includeAH) : FindItemVisitor(), bot(bot), includeAH(includeAH) { context = PlayerbotAIStorage::Instance().GetAI(bot)->GetAiObjectContext(); };

        virtual bool Accept(ItemTemplate const* proto) override { return false; }

        virtual bool Accept(Item* item) override
        {
            ItemUsage usage = AI_VALUE2_LAZY(ItemUsage, "item usage", ItemQualifier(item).GetQualifier());
            if (usage == ItemUsage::ITEM_USAGE_VENDOR)
                return true;

            if (includeAH && (usage == ItemUsage::ITEM_USAGE_AH || usage == ItemUsage::ITEM_USAGE_BROKEN_AH))
                return true;

            if (usage == ItemUsage::ITEM_USAGE_NONE && item->GetTemplate()->GetSellPrice())
                return true;

            return false;
        }
    private:
        Player* bot;
        AiObjectContext* context;
        bool includeAH;
    };
}
