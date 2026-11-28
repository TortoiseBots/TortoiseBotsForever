#include "playerbot/playerbot.h"
#include "host/TbBackpackSlots.h"
#include "BudgetValues.h"
#include "ItemUsageValue.h"
#include "MountValues.h"
#include "host/TbAltBotHelpers.h"
#include "host/TbTownActionHelpers.h"

using namespace ai;

namespace
{
// An item's durability and its maximum.
uint32 ItemDurability(Item const* item) { return *item->m_itemData->Durability; }
uint32 ItemMaxDurability(Item const* item) { return *item->m_itemData->MaxDurability; }

// The cost column of the durability cost table for an item class/subclass: weapons in rows 0..20, armour in 21..30.
uint8 ItemSubClassToDurabilityMultiplierId(uint32 itemClass, uint32 itemSubClass)
{
    switch (itemClass)
    {
        case ITEM_CLASS_WEAPON: return uint8(itemSubClass);
        case ITEM_CLASS_ARMOR:  return uint8(itemSubClass + 21);
        default: break;
    }
    return 0;
}

uint32 DurabilityCostMultiplier(DurabilityCostsEntry const* dcost, uint32 itemClass, uint32 itemSubClass)
{
    uint32 const idx = ItemSubClassToDurabilityMultiplierId(itemClass, itemSubClass);
    if (idx < 21)
        return dcost->WeaponSubClassCost[idx];
    uint32 const armorIdx = idx - 21;
    if (armorIdx < 8)
        return dcost->ArmorSubClassCost[armorIdx];
    return 0;
}

// The quality multiplier of the durability cost table.
float DurabilityQualityMod(DurabilityQualityEntry const* dQualitymodEntry)
{
    return dQualitymodEntry->Data;
}
}

uint32 RepairCostValue::RepairCost(const Item* item, bool fullCost)
{
    uint32 maxDurability = ItemMaxDurability(item);
    if (!maxDurability)
        return 0;

    uint32 curDurability = ItemDurability(item);

    uint32 LostDurability = maxDurability;

    if (!fullCost)
    {
        LostDurability = LostDurability - curDurability;

        if (LostDurability == 0)
            return 0;
    }

    ItemTemplate const* ditemProto = item->GetTemplate();

    DurabilityCostsEntry const* dcost = sDurabilityCostsStore.LookupEntry(ditemProto->GetBaseItemLevel());
    if (!dcost)
        return 0;

    uint32 dQualitymodEntryId = (ditemProto->GetQuality() + 1) * 2;
    DurabilityQualityEntry const* dQualitymodEntry = sDurabilityQualityStore.LookupEntry(dQualitymodEntryId);
    if (!dQualitymodEntry)
        return 0;

    uint32 dmultiplier = DurabilityCostMultiplier(dcost, ditemProto->GetClass(), ditemProto->GetSubClass());

    return uint32(LostDurability * dmultiplier * double(DurabilityQualityMod(dQualitymodEntry)));
}

uint32 RepairCostValue::Calculate()
{
    uint32 TotalCost = 0;
    for (uint8 i = EQUIPMENT_SLOT_START; i < TortoiseBots::BackpackSlotEnd(bot); ++i)
    {
        uint16 pos = ((INVENTORY_SLOT_BAG_0 << 8) | i);

        Item* item = bot->GetItemByPos(pos);

        if (!item)
            continue;

        TotalCost += RepairCost(item);
    }

    return TotalCost;
}

uint32 MaxGearRepairCostValue::Calculate()
{
    uint32 TotalCost = 0;
    for (uint8 i = EQUIPMENT_SLOT_START; i < TortoiseBots::BackpackSlotEnd(bot); ++i)
    {
        uint16 pos = ((INVENTORY_SLOT_BAG_0 << 8) | i);
        Item* item = bot->GetItemByPos(pos);

        if (!item)
            continue;

        uint32 maxDurability = ItemMaxDurability(item);
        if (!maxDurability)
            continue;

        uint32 curDurability = ItemDurability(item);

        if (i >= EQUIPMENT_SLOT_END && curDurability >= maxDurability) //Only count items equiped or already damanged.
            continue;

        TotalCost += RepairCost(item, true);
    }

    return TotalCost;
}

uint32 MinRepairCostValue::Calculate()
{
    std::vector<uint8> importantSlots = { EQUIPMENT_SLOT_MAINHAND , EQUIPMENT_SLOT_RANGED, EQUIPMENT_SLOT_OFFHAND };
    uint32 brokenCost = 0;
    bool anyBroken = false;
    for (uint32 slot : importantSlots)
    {
        uint16 pos = ((INVENTORY_SLOT_BAG_0 << 8) | slot);
        Item* item = bot->GetItemByPos(pos);

        if (!item)
            continue;

        uint32 maxDurability = ItemMaxDurability(item);
        if (!maxDurability)
            continue;

        uint32 curDurability = ItemDurability(item);

        if (curDurability > 0)
            continue;

        anyBroken = true;
        brokenCost += RepairCost(item); //Every broken weapon slot: the repair fixes all of them first.
    }

    if (anyBroken)
        return brokenCost;

    return RepairCostValue::Calculate();
}



uint32 MoneyNeededForValue::Calculate()
{
    NeedMoneyFor needMoneyFor = NeedMoneyFor(stoi(getQualifier()));

    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
    AiObjectContext* context = ai->GetAiObjectContext();

    uint32 moneyWanted = 0;

    uint32 level = bot->GetLevel();

    switch (needMoneyFor)
    {
    case NeedMoneyFor::none:
        moneyWanted = 0;
        break;
    case NeedMoneyFor::repair:
        //Random pool bots free-repair every tick (default RndBotCheats include
        //"repair"), so reserving the gear's repair price would be money they can
        //never spend - it would only shrink free money for everything saved after
        //repair (ammo, ah, guild, spells). Reserve nothing for them; bots that
        //actually pay for repairs keep the full-price reserve.
        moneyWanted = ai->HasCheat(BotCheatMask::repair) ? 0 : AI_VALUE(uint32, "max repair cost");
        break;
    case NeedMoneyFor::ammo:
        moneyWanted = (bot->GetClass() == CLASS_HUNTER) ? (level * level * level) / 10 : 0; //Or level^3 (1s @ lvl10, 30s @ lvl30, 2g @ lvl60, 5g @ lvl80): Todo replace (should be best ammo buyable x 8 stacks cost)
        break;
    case NeedMoneyFor::spells:
        moneyWanted = AI_VALUE2(uint32, "train cost", TRAINER_TYPE_CLASS);
        break;
    case NeedMoneyFor::travel:
        moneyWanted = bot->isTaxiCheater() ? 0 : 1500; //15s for traveling half a continent. Todo: Add better calculation (Should be ???)
        break;
    case NeedMoneyFor::gear:
        moneyWanted = level * level * level; //Or level^3 (10s @ lvl10, 3g @ lvl30, 20g @ lvl60, 50g @ lvl80): Todo replace (Should be ~total cost of all >green gear equiped)
        break;
    case NeedMoneyFor::consumables:
        moneyWanted = (level * level * level) / 10; //Or level^3 (1s @ lvl10, 30s @ lvl30, 2g @ lvl60, 5g @ lvl80): Todo replace (Should be best food/drink x 2 stacks cost)
        break;
    case NeedMoneyFor::guild:
        if (ai->HasStrategy("guild", BotState::BOT_STATE_NON_COMBAT))
        {
            if (bot->GetGuildId() && bot->GetLevel() > 20)
                moneyWanted = AI_VALUE2(uint32, "item count", chat->formatQItem(5976)) ? 0 : 10000; //1g (tabard)
            else if (bot->GetLevel() > 10)
                moneyWanted = AI_VALUE2(uint32, "item count", chat->formatQItem(5863)) ? 0 : 1000; //10s (guild charter)
        }
        break;
    case NeedMoneyFor::skilltraining:
        moneyWanted = AI_VALUE2(uint32, "train cost", TRAINER_TYPE_TRADESKILLS);
        break;
    case NeedMoneyFor::tradeskill:
        moneyWanted = (level * level * level); //Or level^3 (10s @ lvl10, 3g @ lvl30, 20g @ lvl60, 50g @ lvl80): Todo replace (Should be buyable reagents that combined allow crafting of usefull items)
        break;
    case NeedMoneyFor::ah:
    {
        //Save deposit needed for all items the bot wants to AH.
        uint32 time;
        time = 8 * HOUR;
        float totalDeposit = 0;
        for (auto item : AI_VALUE2(std::list<Item*>, "inventory items", "usage " + std::to_string((uint8)ItemUsage::ITEM_USAGE_AH)))
        {
            float deposit = float(item->GetTemplate()->GetSellPrice() * item->GetCount() * (time / MIN_AUCTION_TIME));

            deposit = deposit * 15 * 3.0f / 100.0f;

            float min_deposit = float(WorldU32ConfigW2(CONFIG_UINT32_AUCTION_DEPOSIT_MIN));

            if (deposit < min_deposit)
                deposit = min_deposit;

            deposit *= WorldFloatConfigW2(RATE_AUCTION_DEPOSIT);

            totalDeposit += deposit;
        }

        for (auto item : AI_VALUE2(std::list<Item*>, "inventory items", "usage " + std::to_string((uint8)ItemUsage::ITEM_USAGE_BROKEN_AH)))
        {
            float deposit = float(item->GetTemplate()->GetSellPrice() * item->GetCount() * (time / MIN_AUCTION_TIME));

            deposit = deposit * 15 * 3.0f / 100.0f;

            float min_deposit = float(WorldU32ConfigW2(CONFIG_UINT32_AUCTION_DEPOSIT_MIN));

            if (deposit < min_deposit)
                deposit = min_deposit;

            deposit *= WorldFloatConfigW2(RATE_AUCTION_DEPOSIT);

            totalDeposit += deposit;

            uint32 maxDurability = ItemMaxDurability(item);
            if (!maxDurability)
                continue;

            uint32 curDurability = ItemDurability(item);

            uint32 LostDurability = maxDurability - curDurability;

            if (LostDurability == 0)
                continue;

            ItemTemplate const* ditemProto = item->GetTemplate();

            DurabilityCostsEntry const* dcost = sDurabilityCostsStore.LookupEntry(ditemProto->GetBaseItemLevel());
            if (!dcost)
                continue;

            uint32 dQualitymodEntryId = (ditemProto->GetQuality() + 1) * 2;
            DurabilityQualityEntry const* dQualitymodEntry = sDurabilityQualityStore.LookupEntry(dQualitymodEntryId);
            if (!dQualitymodEntry)
                continue;

            uint32 dmultiplier = DurabilityCostMultiplier(dcost, ditemProto->GetClass(), ditemProto->GetSubClass());
            uint32 costs = uint32(LostDurability * dmultiplier * double(DurabilityQualityMod(dQualitymodEntry)));

            totalDeposit += costs;
        }

        return totalDeposit;
        break;
    }
    case NeedMoneyFor::mount:
    {
        uint32 maxMountSpeed = 0;

        moneyWanted = AI_VALUE2(uint32, "train cost", TRAINER_TYPE_MOUNTS);

        // Bot-aware speed: a turtle rider with riding 75/150 counts as
        // 60/100 in the mount budget, so it stops saving for a mount it
        // already outruns.
        uint32 riderSpeed = MountValue::GetRiderMountSpeed(bot);
        for (auto& mount : AI_VALUE(std::vector<MountValue>, "mount list"))
        {
            if (mount.GetSpeedFor(bot, riderSpeed) > maxMountSpeed)
            {
                maxMountSpeed = mount.GetSpeedFor(bot, riderSpeed);
            }
        }

        const uint8 basicRidingLevel = 40;
        const uint8 epicRidingLevel = 60;
        const uint32 basicMountCost = 40 * GOLD;
        const uint32 epicMountCost = 1000 * GOLD;

        if (level >= basicRidingLevel && maxMountSpeed < 59)
                moneyWanted += basicMountCost;
        if (level >= epicRidingLevel && maxMountSpeed < 99)
                moneyWanted += epicMountCost;
        break;
    }
    }

    return moneyWanted;
};

uint32 TotalMoneyNeededForValue::Calculate()
{
    NeedMoneyFor needMoneyFor = NeedMoneyFor(stoi(getQualifier()));

    uint32 moneyWanted = AI_VALUE2(uint32, "money needed for", (uint32)needMoneyFor);

    auto needPtr = std::find(saveMoneyFor.begin(), saveMoneyFor.end(), needMoneyFor);

    while (needPtr != saveMoneyFor.begin())
    {
        needPtr--;

        NeedMoneyFor alsoNeed = *needPtr;

        moneyWanted = moneyWanted + AI_VALUE2(uint32, "money needed for", (uint32)alsoNeed);
    }

    return moneyWanted;
}

bool HasAllMoneyForValue::Calculate()
{
    uint32 money = bot->GetMoney();

    if (ai->HasCheat(BotCheatMask::gold))
        return true;

    uint32 needMoney;

    if (ai->HasActivePlayerMaster())
        needMoney = AI_VALUE2(uint32, "money needed for", getQualifier());
    else
        needMoney = AI_VALUE2(uint32, "total money needed for", getQualifier());

    if (needMoney <= money)
        return true;

    return false;
}


uint32 FreeMoneyForValue::Calculate()
{
    uint32 money = bot->GetMoney();

    if (ai->HasCheat(BotCheatMask::gold))
        return 10000000;

    if (ai->HasActivePlayerMaster())
        return money;

    uint32 savedMoney = AI_VALUE2(uint32, "total money needed for", getQualifier()) - AI_VALUE2(uint32, "money needed for", getQualifier());

    if (savedMoney > money)
        return 0;

    return money - savedMoney;
};
