#include "playerbot/playerbot.h"
#include "UpdateGearAction.h"

#include "ObjectMgr.h"
#include "Item.h"
#include "ItemTemplate.h"

#include "playerbot/AiFactory.h"

#include "host/TbPoolGearHost.h"
#include "host/TbUnitHelpers.h"
#include "host/gear/TbGearGen.h"
#include "../../../../runtime/BotGearService.h"
#include "../../../../runtime/ClaimLifecycle.h"
#include "../../../../runtime/ReplacedGear.h"
#include "../../../../runtime/policy/gear/GearProgressionPolicy.h"
#include "../../../../runtime/policy/provision/GearBlacklistPolicy.h"

using namespace ai;

namespace
{
TortoiseBots::gear::GearProgressionBands ConfiguredBands()
{
    TortoiseBots::gear::GearProgressionBands bands;
    for (uint8 phase = 0; phase < TortoiseBots::gear::kGearProgressionPhases; ++phase)
    {
        bands[phase].minItemLevel = sPlayerbotAIConfig.gearProgressionSystemItemLevels[phase][0];
        bands[phase].maxItemLevel = sPlayerbotAIConfig.gearProgressionSystemItemLevels[phase][1];
    }
    return bands;
}
} // namespace

uint8 UpdateGearAction::GetProgressionLevel(uint32 itemLevel)
{
    return TortoiseBots::gear::GearProgressionPhase(itemLevel, ConfiguredBands());
}

uint8 UpdateGearAction::GetMasterAverageProgressionLevel()
{
    Player* master = GetMaster();
    if (!master)
        return 0;
    return GetProgressionLevel(ai->GetEquipGearScore(master, false, false));
}

uint8 UpdateGearAction::GetMasterItemProgressionLevel(uint8 slot, uint8 avgProgressionLevel)
{
    // Weapons and trinkets (and the two cosmetic slots) follow the whole outfit; the rest
    // follow the master's own piece in that slot.
    if (slot == EQUIPMENT_SLOT_MAINHAND || slot == EQUIPMENT_SLOT_OFFHAND || slot == EQUIPMENT_SLOT_RANGED ||
        slot == EQUIPMENT_SLOT_TRINKET1 || slot == EQUIPMENT_SLOT_TRINKET2 ||
        slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD)
        return avgProgressionLevel;

    Player* master = GetMaster();
    Item* item = master ? master->GetItemByPos(INVENTORY_SLOT_BAG_0, slot) : nullptr;
    ItemTemplate const* proto = item ? item->GetTemplate() : nullptr;
    return GetProgressionLevel(proto ? proto->GetBaseItemLevel() : 0);
}

bool UpdateGearAction::isUseful()
{
    Player* master = GetMaster();
    return TortoiseBots::gear::GearProgressionEligible(
        sPlayerbotAIConfig.gearProgressionSystemEnabled,
        sPlayerbotAIConfig.randomGearProgression,
        tbs_poolgear::IsPoolBot(bot),
        tbs_poolgear::IsHired(bot),
        TortoiseBots::ClaimLifecycle::Instance().IsClaimed(uint32(bot->GetGUID().GetCounter())),
        master && isRealPlayer_Helper(master),
        master && IsInGroup_Helper(bot, master),
        bot->GetLevel());
}

bool UpdateGearAction::Execute(Event& /*event*/)
{
    if (!isUseful())
        return false;
    // A gear swap in combat can strip a tank mid-fight; the next out-of-combat audit handles it.
    if (!bot->IsAlive() || bot->IsInCombat())
        return false;

    uint8 const playerClass = bot->GetClass();
    uint8 spec = static_cast<uint8>(AiFactory::GetKitSpecTab(bot, ai));
    // The table carries a fourth row for the feral tank build; the talent tab alone cannot tell bear from cat.
    if (playerClass == CLASS_DRUID && spec == 1 && PlayerbotAI::IsTank(bot))
        spec = 3;

    uint8 const avgPhase = GetMasterAverageProgressionLevel();
    uint32 const cap = TortoiseBots::BotGearService::Instance().PinnedCap(uint32(bot->GetGUID().GetCounter()));
    uint32 changed = 0;
    for (uint8 slot = 0; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        // A shirt and a tabard are not part of a level-60 set; the guild tabard stays.
        if (slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD)
            continue;

        uint8 const phase = GetMasterItemProgressionLevel(slot, avgPhase);
        int32 const itemId = sPlayerbotAIConfig.gearProgressionSystemItems[phase][playerClass][spec][slot];
        if (itemId < 0)
            continue; // no row for this phase/class/spec/slot

        Item* oldItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (itemId == 0)
        {
            // An explicit 0 clears the slot (a two-handed set's off hand).
            if (oldItem)
            {
                TortoiseBots::ReleaseReplacedItem(bot, oldItem);
                ++changed;
            }
            continue;
        }

        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(uint32(itemId));
        if (!proto)
            continue;
        if (!TortoiseBots::gear::GearProgressionItemAllowed(proto->GetBaseItemLevel(), cap))
            continue; // a `.bot autogear ... ilvl=` pin holds
        if (oldItem && oldItem->GetEntry() == uint32(itemId))
            continue;
        if (TortoiseBots::GearBlacklistBlocks(sPlayerbotAIConfig.randomGearBlacklist, uint32(itemId)))
            continue;
        if (TortoiseBots::gear::EquipGearItemForSlot(bot, slot, uint32(itemId)))
            ++changed;
    }

    if (changed)
        sPlayerbotAIConfig.logEvent(ai, "UpdateGear", std::to_string(changed), std::to_string(avgPhase));
    return changed > 0;
}
