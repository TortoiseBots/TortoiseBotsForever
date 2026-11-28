
#include "playerbot/playerbot.h"
#include "host/TbBackpackSlots.h"
#include "StatsAction.h"
#include "RestMgr.h"
#include "playerbot/RandomItemMgr.h"

using namespace ai;

bool StatsAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    std::ostringstream out;

    ListGold(out);

    out << ", ";
    ListBagSlots(out);

    out << ", ";
    ListRepairCost(out);

    if ((bot)->GetXPForNextLevel())
    {
        out << ", ";
        ListXP(out);
    }

    out << ", ";
    ListPower(out);

    ai->TellPlayer(requester, out, PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
    return true;
}

void StatsAction::ListGold(std::ostringstream &out)
{
    out << chat->formatMoney(bot->GetMoney());
}

void StatsAction::ListPower(std::ostringstream& out)
{
    uint32 totalPower = 0;

    std::vector<uint32> qualityCount = { 0,0,0,0,0,0,0 };

    for (int i = EQUIPMENT_SLOT_START; i < EQUIPMENT_SLOT_END; ++i)
    {
        if (i == EQUIPMENT_SLOT_BODY || i == EQUIPMENT_SLOT_TABARD)
            continue;

        uint16 pos = ((INVENTORY_SLOT_BAG_0 << 8) | i);
        Item* item = bot->GetItemByPos(pos);
        if (!item)
        {
            qualityCount[0]++;
            continue;
        }

        uint32 power = sRandomItemMgr.GetLiveStatWeight(bot, item->GetEntry());
        totalPower += power;

        if (power)
        {
            ItemTemplate const* proto = item->GetTemplate();
            qualityCount[proto->GetQuality()]++;

        }
    }

    uint32 mostQuality = 0;
    for (int i = 1; i < qualityCount.size(); ++i)
        if (qualityCount[mostQuality] < qualityCount[i])
            mostQuality = i;

    char color[32];
    sprintf(color, "%x", ItemQualityColors[mostQuality]);

    out << "|h|c" << color << "|h" << std::to_string(totalPower) << "|h|cffffffff|h Pwr";
}

void StatsAction::ListBagSlots(std::ostringstream &out)
{
    uint32 totalused = 0, total = bot->GetInventorySlotCount();
    // list out items in main backpack
    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < TortoiseBots::BackpackSlotEnd(bot); slot++)
    {
        const Item* const pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (pItem)
            totalused++;
    }
    uint32 totalfree = total - totalused;
    // list out items in other removable backpacks
    for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
    {
        const Bag* const pBag = (Bag*) bot->GetItemByPos(INVENTORY_SLOT_BAG_0, bag);
        if (pBag)
        {
            ItemTemplate const* pBagProto = pBag->GetTemplate();
            if (pBagProto->GetClass() == ITEM_CLASS_CONTAINER && pBagProto->GetSubClass() == ITEM_SUBCLASS_CONTAINER)
            {
                total += pBag->GetBagSize();
                totalfree += pBag->GetFreeSlots();
            }
        }

    }

    std::string color = "ff00ff00";
	if (totalfree < total / 2)
		color = "ffffff00";
	if (totalfree < total / 4)
		color = "ffff0000";
    out << "|h|c" << color << totalfree << "/" << total << "|h|cffffffff Bag";
}

void StatsAction::ListXP(std::ostringstream& out)
{
    uint32 curXP = (bot)->GetXP();
    uint32 nextLevelXP = (bot)->GetXPForNextLevel();
    uint32 restXP = uint32((bot)->GetRestMgr().GetRestBonus(REST_TYPE_XP));
    uint32 xpPercent = 0;

    if (nextLevelXP)
        xpPercent = 100 * curXP / nextLevelXP;
    uint32 restPercent = 0;
    if (restXP && nextLevelXP)
        restPercent = 2 * (100 * restXP / nextLevelXP);

    out << "|cff00ff00" << xpPercent << "|cffffd333/|cff00ff00" << restPercent << "%|cffffffff XP";
}

void StatsAction::ListRepairCost(std::ostringstream &out)
{
    uint32 totalCost = 0;
    double repairPercent = 0;
    double repairCount = 0;
    for(uint8 i = EQUIPMENT_SLOT_START; i < TortoiseBots::BackpackSlotEnd(bot); ++i)
    {
        uint16 pos = ( (INVENTORY_SLOT_BAG_0 << 8) | i );
        totalCost += EstRepair(pos);
        double repair = RepairPercent(pos);
        if (repair < 100)
        {
            repairPercent += repair;
            repairCount++;
        }
    }
    if (repairCount)
        repairPercent /= repairCount;
    else
        repairPercent = 100;

    std::string color = "ff00ff00";
    if (repairPercent < 50)
        color = "ffffff00";
    if (repairPercent < 25)
        color = "ffff0000";
    out << "|c" << color << (uint32)ceil(repairPercent) << "% (" << chat->formatMoney(totalCost) << ")|cffffffff Dur";
}

uint32 StatsAction::EstRepair(uint16 pos)
{
    Item* item = bot->GetItemByPos(pos);
    if (!item)
        return 0;

    return (item ? uint32((item)->CalculateDurabilityRepairCost(1.0f)) : 0);
}

double StatsAction::RepairPercent(uint16 pos)
{
    Item* item = bot->GetItemByPos(pos);
    if (!item)
        return 100;

    uint32 maxDurability = *(item)->m_itemData->MaxDurability;
    if(!maxDurability)
        return 100;

    uint32 curDurability = *(item)->m_itemData->Durability;
    if (!curDurability)
        return 0;

    return curDurability * 100.0 / maxDurability;
}
