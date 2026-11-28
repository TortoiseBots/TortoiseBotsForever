#include "playerbot/playerbot.h"
#include "VendorValues.h"
#include "ItemUsageValue.h"
#include "BudgetValues.h"
#include "playerbot/policy/gear/VendorWeaponUpgradePolicy.h"
#include "playerbot/policy/gear/SpecWeaponPolicy.h"
#include "runtime/HireLifecycle.h"
#include "playerbot/RandomItemMgr.h"
#include "playerbot/PlayerbotAI.h"
#include "SharedValueContext.h"

using namespace ai;

namespace
{
// A vendor list as pointers: the entries live in the list as values.
std::vector<VendorItem const*> VendorItemRefs(VendorItemData const* list)
{
    std::vector<VendorItem const*> out;
    if (!list)
        return out;
    for (VendorItem const& item : list->m_items)
        out.push_back(&item);
    return out;
}
}

VendorMap* VendorMapValue::Calculate()
{
    VendorMap* vendorpMap = new VendorMap;


    for (uint32 entry = 0; entry < sCreatureStorage.GetMaxEntry(); entry++)
    {
        CreatureTemplate const* cInfo = sObjectMgr->GetCreatureTemplate(entry);

        if (!cInfo)
            continue;

        // A vendor's stock is keyed by the creature entry alone, so there is no template-level vendor list.
        VendorItemData const* vItems = sObjectMgr->GetNpcVendorItemList(entry);

        for (VendorItem const* vItem : VendorItemRefs(vItems))
            if (!vItem->maxcount) //Ignore limited amount items.
                vendorpMap->insert(std::make_pair(vItem->item, entry));
    }

    return vendorpMap;
}

//What items does this entry have in its loot list?
std::list<int32> ItemVendorListValue::Calculate()
{
    // The shared value context is not built on this core, so the vendor map is always absent and the answer empty.
    return {};
}

bool VendorHasUsefulItemValue::Calculate()
{
    uint32 entry = std::stoi(this->GetQualifier());
    CreatureTemplate const* cInfo = sObjectMgr->GetCreatureTemplate(entry);

    if (!cInfo)
        return false;

    std::vector<VendorItem const*> vendorItems;
    for (VendorItem const* vItem : VendorItemRefs(sObjectMgr->GetNpcVendorItemList(entry)))
        vendorItems.push_back(vItem);

    std::unordered_map <ItemUsage, uint32> freeMoney;

    freeMoney[ItemUsage::ITEM_USAGE_EQUIP] = AI_VALUE2(uint32, "free money for", (uint32)NeedMoneyFor::gear);
    freeMoney[ItemUsage::ITEM_USAGE_USE] = AI_VALUE2(uint32, "free money for", (uint32)NeedMoneyFor::consumables);
    freeMoney[ItemUsage::ITEM_USAGE_SKILL] = freeMoney[ItemUsage::ITEM_USAGE_DISENCHANT] = AI_VALUE2(uint32, "free money for", (uint32)NeedMoneyFor::tradeskill);
    freeMoney[ItemUsage::ITEM_USAGE_AMMO] = AI_VALUE2(uint32, "free money for", (uint32)NeedMoneyFor::ammo);
    freeMoney[ItemUsage::ITEM_USAGE_QUEST] = AI_VALUE2(uint32, "free money for", (uint32)NeedMoneyFor::anything);

    for (auto vendorItem : vendorItems)
    {
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(vendorItem->item);
        if (!proto)
            continue;

        ItemUsage usage = AI_VALUE2_LAZY(ItemUsage, "item usage", vendorItem->item);

        if (freeMoney.find(usage) == freeMoney.end() || proto->GetBuyPrice() > freeMoney[usage])
        {
            // Vendor stock the bot does not own yet never scores EQUIP (the
            // classifier only evaluates items it has seen), so a real weapon or
            // shield upgrade would keep this trigger dark and the fallback buy
            // loop in BuyAction would never run. Same audit rules: spec-allowed,
            // usable now, better by scoring, affordable under the trainer
            // reserve. Masterless pool bots only; owned alts (not random),
            // bots with a live master, and hired companions (whose character
            // is deleted at hire end, even mid grace period) never spend.
            if (ai->HasActivePlayerMaster() || ai->HasRealPlayerMaster() ||
                !sRandomBotFacade.IsRandomBot(bot) ||
                TortoiseBots::HireLifecycle::Instance().IsHired(bot->GetGUID()))
                continue;
            if (!IsVendorWeaponUpgradeCandidate(proto->GetClass(), proto->GetSubClass()))
                continue;
            // A shield spec never buys an off-hand weapon (same veto as the
            // BuyAction pass: it would only ping-pong the shield).
            uint32 vendorSpecId = sRandomItemMgr.GetPlayerSpecId(bot, ai);
            if (!vendorSpecId)
                vendorSpecId = sRandomItemMgr.GetFallbackSpecId(bot->GetClass());
            if (proto->GetClass() == ITEM_CLASS_WEAPON &&
                ai::SpecUsesShieldOffHand(bot->GetClass(), sRandomItemMgr.GetSpecName(vendorSpecId)))
                continue;
            ItemQualifier weaponQualifier(vendorItem->item);
            if (ItemUsageValue::QueryItemUsageForEquip(weaponQualifier, bot, ai) != ItemUsage::ITEM_USAGE_EQUIP)
                continue;
            RESET_AI_VALUE2(uint32, "total money needed for", (uint32)NeedMoneyFor::spells);
            uint32 spellReserve = AI_VALUE2(uint32, "total money needed for", (uint32)NeedMoneyFor::spells);
            if (!VendorWeaponUpgradeAffordable(proto->GetBuyPrice(), bot->GetMoney(), spellReserve))
                continue;
        }

        return true;
    }

    return false;
}
