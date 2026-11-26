#pragma once
#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/Value.h"
#include "playerbot/strategy/NamedObjectContext.h"

namespace ai
{
    class ItemQualifier
    {
    public:
        ItemQualifier() : itemId(0), enchantId(0), randomPropertyId(0), proto(nullptr) {}
        ItemQualifier(uint32 itemId, int32 randomPropertyId = 0, uint32 enchantId = 0) : itemId(itemId), randomPropertyId(randomPropertyId), enchantId(enchantId), proto(nullptr) {}
        ItemQualifier(Item* item) : itemId(item->GetTemplate()->GetId()), enchantId(item->GetEnchantmentId(PERM_ENCHANTMENT_SLOT)), randomPropertyId(ItemRandomPropertyIdCompat(item)), proto(item->GetTemplate()) {}
        ItemQualifier(LootItem* item) : itemId(item->itemid), enchantId(0), randomPropertyId(ItemRandomPropertyIdCompat(*item)), proto(nullptr) {}
        ItemQualifier(AuctionEntry* auction) : itemId(auction->itemTemplate), enchantId(0), randomPropertyId(0), proto(nullptr) {}
        // Penqle AuctionEntry exposes template/guid; item instance carries random properties.
        ItemQualifier(std::string qualifier);

        uint32 GetId() { return itemId; }
        uint32 GetEnchantId() { return enchantId; }
        int32 GetRandomPropertyId() { return randomPropertyId; }
        operator bool() const { return itemId != 0; }

        bool operator==(const ItemQualifier& qualifier) const { return itemId == qualifier.itemId && enchantId == qualifier.enchantId && randomPropertyId == qualifier.randomPropertyId; }

        std::string GetLinkQualifier() { return std::to_string(itemId) + ":" + std::to_string(enchantId) + ":" + std::to_string(randomPropertyId) + ":0"; }
        std::string GetQualifier() { return std::to_string(itemId) + ((enchantId || randomPropertyId) ? ":" + std::to_string(enchantId) + ":" + std::to_string(randomPropertyId) : ""); }

        ItemTemplate const* GetTemplate() { if (!proto) proto = sObjectMgr->GetItemTemplate(itemId); return proto; }
        ItemPrototype const* GetProto() { return tbcompat::ItemProto(GetTemplate()); }
    private:
        uint32 itemId;
        uint32 enchantId;
        int32 randomPropertyId;
        ItemTemplate const* proto;
    };

    enum class ItemUsage : uint8
    {
        ITEM_USAGE_NONE = 0,
        ITEM_USAGE_EQUIP = 1,
        ITEM_USAGE_BAD_EQUIP = 2,
        ITEM_USAGE_BROKEN_EQUIP = 3,
        ITEM_USAGE_QUEST = 4,
        ITEM_USAGE_SKILL = 5,
        ITEM_USAGE_USE = 6,
        ITEM_USAGE_GUILD_TASK = 7,
        ITEM_USAGE_DISENCHANT = 8,
        ITEM_USAGE_AH = 9,
        ITEM_USAGE_BROKEN_AH = 10,
        ITEM_USAGE_KEEP = 11,
        ITEM_USAGE_VENDOR = 12,
        ITEM_USAGE_AMMO = 13,
        ITEM_USAGE_FORCE_NEED = 14,
        ITEM_USAGE_FORCE_GREED = 15
    };

    enum class ForceItemUsage : uint8
    {
        FORCE_USAGE_NONE = 0,  //Normal usage.
        FORCE_USAGE_KEEP = 1,  //Do not sell item.
        FORCE_USAGE_EQUIP = 2, //Equip item if no other forced equipped.
        FORCE_USAGE_GREED = 3,  //Get more and greed for rolls.
        FORCE_USAGE_NEED = 4,   //Get more and need for rolls.
        FORCE_USAGE_BAG = 5     //Keep in bags, never equip.
    };

    class ItemUsageValue : public CalculatedValue<ItemUsage>, public Qualified
    {
    public:
        static bool IsCraftingTool(uint32 itemId);
        ItemUsageValue(PlayerbotAI* ai, std::string name = "item usage") : CalculatedValue<ItemUsage>(ai, name), Qualified() {}
        virtual ItemUsage Calculate() override;

        static ItemUsage QueryItemUsageForEquip(ItemQualifier& itemQualifier, Player* bot);
        // Gear the bot can use once it levels up (within kFutureUpgradeLevels)
        // and that would then beat what it wears: kept, and NEEDed in rolls.
        static bool IsFutureUpgrade(ItemQualifier& itemQualifier, Player* bot);
        // Equipment slots an item may legitimately occupy, primary first.
        // Core FindEquipSlot(NULL_SLOT, swap=true) only ever reports slots[0]
        // once every eligible slot is full, so a ring/trinket pair or a
        // dual-wield hand can never be reached through it. item may be null
        // for an item not yet in the player's bags (loot, vendor).
        static std::vector<uint8> GetEquipSlotCandidates(Player* bot, Item* item, ItemTemplate const* proto);
        // Slot the item should be compared against and equipped into: the
        // first empty candidate, else the candidate whose item is weakest (an
        // off-spec weapon counts as weakest so the spec transition can replace
        // it). NULL_SLOT when core accepts no slot.
        static uint8 GetPreferredEquipSlot(Player* bot, Item* item, ItemTemplate const* proto);
        static uint8 GetPreferredEquipSlot(Player* bot, Item* item, ItemPrototype const* proto) { return GetPreferredEquipSlot(bot, item, GetItemTemplateCompat(proto)); }
        static uint32 GetSmallestBagSize(Player* bot);
        static std::string ReasonForNeed(ItemUsage usage, ItemQualifier qualifier = ItemQualifier(), uint32 count = 1, Player* bot = nullptr);
        static uint32 GetAhDepositCost(ItemTemplate const* proto, uint32 count = 1);
        static uint32 GetAhDepositCost(ItemPrototype const* proto, uint32 count = 1) { return GetAhDepositCost(GetItemTemplateCompat(proto), count); }
        static Item* CurrentItem(ItemTemplate const* proto, Player* bot);
        static Item* CurrentItemInSlot(ItemTemplate const* proto, Player* bot);
        static Item* CurrentItemInSlot(ItemPrototype const* proto, Player* bot) { return CurrentItemInSlot(GetItemTemplateCompat(proto), bot); }
        static uint32 ItemCreatedFrom(uint32 wantItemId);
        static bool IsNeededForQuest(Player* player, uint32 itemId, bool ignoreInventory = false);
    private:
        bool IsItemNeededForSkill(ItemTemplate const* proto);
        bool IsItemUsefulForSkill(ItemTemplate const* proto);
        bool IsItemNeededForUsefullCraft(ItemTemplate const* proto, bool checkAllReagents);
        float BetterStacks(ItemTemplate const* proto, std::string usageType = "");

#ifdef GenerateBotHelp
        virtual std::string GetHelpName() { return "item usage"; } //Must equal iternal name
        virtual std::string GetHelpTypeName() { return "item"; }
        virtual std::string GetHelpDescription()
        {
            return "This value gives the reason why a bot finds an item useful.\n"
                "Based on this value bots will equip/unequip/need/greed/loot/destroy/sell/ah/craft items.";
        }
        virtual std::vector<std::string> GetUsedValues() { return { "bag space", "force item usage", "inventory items", "item count" }; }
#endif
    private:
        //crafting/gathering/secondary profession material (reagent) ids
        //<professtion skill id, set of reagent item ids>
        static std::unordered_map<uint32, std::unordered_set<uint32>> m_reagentItemIdsForCraftingSkills;
        //flat for quick checks
        static std::unordered_set<uint32> m_allReagentItemIdsForCraftingSkills;
        static std::vector<uint32> m_allReagentItemIdsForCraftingSkillsVector;

        static std::unordered_map<uint32, std::vector<std::pair<uint32, uint32>>> m_craftingReagentItemIdsForCraftableItem;

        static std::unordered_set<uint32> m_allItemIdsSoldByAnyVendors;
        static std::unordered_set<uint32> m_itemIdsSoldByAnyVendorsWithLimitedMaxCount;
        static std::unordered_set<uint32> m_itemIdsSoldByAnyVendorsWithoutLimit;

        static double GetLevelPriceMultiplier(ItemTemplate const* proto);

    public:
        static float CurrentStacks(PlayerbotAI* ai, ItemTemplate const* proto);
        static float CurrentStacks(PlayerbotAI* ai, ItemPrototype const* proto) { return CurrentStacks(ai, GetItemTemplateCompat(proto)); }
        static std::vector<uint32> SpellsUsingItem(uint32 itemId, Player* bot);

        static bool IsHpFoodOrDrink(ItemTemplate const* proto);
        static bool IsManaFoodOrDrink(ItemTemplate const* proto);
        static bool IsHealingPotion(ItemTemplate const* proto);
        static bool IsManaPotion(ItemTemplate const* proto);
        static bool IsBandage(ItemTemplate const* proto);
        static bool IsAntiVenom(ItemTemplate const* proto);

        static uint32 GetRecipeSpell(ItemTemplate const* proto);
        static uint32 GetRecipeSpell(ItemPrototype const* proto) { return GetRecipeSpell(GetItemTemplateCompat(proto)); }

        static void PopulateProfessionReagentIds();
        static void PopulateReagentItemIdsForCraftableItemIds();
        static void PopulateSoldByVendorItemIds();

        static std::vector<uint32> GetAllReagentItemIdsForCraftingSkillsVector();
        static std::vector<std::pair<uint32, uint32>> GetAllReagentItemIdsForCraftingItem(ItemTemplate const* proto);

        static bool IsItemSoldByAnyVendor(ItemTemplate const* proto);
        static bool IsItemSoldByAnyVendor(ItemPrototype const* proto) { return IsItemSoldByAnyVendor(GetItemTemplateCompat(proto)); }
        static bool IsItemSoldByAnyVendorButHasLimitedMaxCount(ItemTemplate const* proto);
        static bool IsItemSoldByAnyVendorButHasLimitedMaxCount(ItemPrototype const* proto) { return IsItemSoldByAnyVendorButHasLimitedMaxCount(GetItemTemplateCompat(proto)); }
        static bool IsItemSoldByAnyVendorWithoutLimit(ItemTemplate const* proto);

        static bool IsItemUsedBySkill(ItemTemplate const* proto, uint32 skillType);
        static bool IsItemUsedToCraftAnything(ItemTemplate const* proto);

        /*
        * Median buyout price for current listings of the item on AH
        */
        static uint32 GetAHMedianBuyoutPricePerItem(ItemTemplate const* proto, Player* bot = nullptr);
        static uint32 GetAHListingLowestBuyoutPricePerItem(ItemTemplate const* proto, Player* bot = nullptr);
        static bool AreCurrentAHListingsTooCheap(ItemTemplate const* proto);
        static bool IsMoreProfitableToSellToAHThanToVendor(ItemTemplate const* proto, Player* bot);
        static bool IsMoreProfitableToSellToAHThanToVendor(ItemPrototype const* proto, Player* bot) { return IsMoreProfitableToSellToAHThanToVendor(GetItemTemplateCompat(proto), bot); }
        static bool IsWorthBuyingFromVendorToResellAtAH(ItemTemplate const* proto, bool isLimitedSupply);
        static bool IsWorthBuyingFromVendorToResellAtAH(ItemPrototype const* proto, bool isLimitedSupply) { return IsWorthBuyingFromVendorToResellAtAH(GetItemTemplateCompat(proto), isLimitedSupply); }
        static bool IsWorthBuyingFromAhToResellAtAH(ItemTemplate const* proto, uint32 totalCost, uint32 itemCount);
        static bool IsWorthBuyingFromAhToResellAtAH(ItemPrototype const* proto, uint32 totalCost, uint32 itemCount) { return IsWorthBuyingFromAhToResellAtAH(GetItemTemplateCompat(proto), totalCost, itemCount); }

        static uint32 GetItemBaseValue(ItemTemplate const* proto, uint8 maxReagentLevel = 5);

        /*
        * bots buy at this price
        */
        static uint32 GetBotBuyPrice(ItemTemplate const* proto, Player* bot);
        static uint32 GetBotBuyPrice(ItemPrototype const* proto, Player* bot) { return GetBotBuyPrice(GetItemTemplateCompat(proto), bot); }
        /*
        * bots sell at this price
        */
        static uint32 GetBotSellPrice(ItemTemplate const* proto, Player* bot);
        static uint32 GetBotSellPrice(ItemPrototype const* proto, Player* bot) { return GetBotSellPrice(GetItemTemplateCompat(proto), bot); }
        static uint32 GetBotAHSellMinPrice(ItemTemplate const* proto);
        static uint32 GetBotAHSellMaxPrice(ItemTemplate const* proto);
        static uint32 GetCraftingFee(ItemTemplate const* proto);

        static uint32 DesiredPricePerItem(Player* bot, ItemTemplate const* proto, uint32 count, uint32 priceModifier);
        static uint32 DesiredPricePerItem(Player* bot, const ItemPrototype* proto, uint32 count, uint32 priceModifier) { return DesiredPricePerItem(bot, GetItemTemplateCompat(proto), count, priceModifier); }
    };

    class ForceItemUsageValue : public ManualSetValue<ForceItemUsage>, public Qualified
    {
    public:
        ForceItemUsageValue(PlayerbotAI* ai, std::string name = "force item usage") : ManualSetValue<ForceItemUsage>(ai, ForceItemUsage::FORCE_USAGE_NONE, name), Qualified() {}

#ifdef GenerateBotHelp
        virtual std::string GetHelpName() { return "force item usage"; } //Must equal iternal name
        virtual std::string GetHelpTypeName() { return "item"; }
        virtual std::string GetHelpDescription()
        {
            return "This value overrides some reasons why a bot finds an item useful\n"
                "Based on this value bots will no longer sell/ah/destroy/unequip items.";
        }
        virtual std::vector<std::string> GetUsedValues() { return {}; }
#endif

        virtual std::string Save() override { return (uint8)value ? std::to_string((uint8)value) : "?"; }
        virtual bool Load(std::string force) override { if (!force.empty()) value = ForceItemUsage(stoi(force)); return !force.empty(); }
    };
}
