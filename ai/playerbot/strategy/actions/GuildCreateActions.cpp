#include "playerbot/playerbot.h"
#include "GuildCreateActions.h"
#include "EquipAction.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/policy/world/CapitalErrandPolicy.h"
#include "playerbot/policy/world/FreeSocialPolicy.h"
#include "DB2Stores.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "Item.h"
#include "Player.h"

using namespace ai;

namespace
{
constexpr uint32 kGuildTabardItem = 5976;
constexpr uint64 kGuildTabardPrice = 10000;   // 1 gold, the price TortoiseBots reserves for the tabard
}

bool BuyTabardAction::Execute(Event& event)
{
    // A tabard already in the bags is worn first; buying only when there is none.
    bool const owns = AI_VALUE2(uint32, "item count", chat->formatQItem(kGuildTabardItem)) > 0;
    if (owns || ai->DoSpecificAction("buy", Event("buy tabard", chat->formatQItem(kGuildTabardItem)), true))
    {
        // The kit has no "equip upgrades" row of its own, so the purchase wears the tabard here (the same audit the
        // loot and vendor paths run).
        EquipUpgradesAction equip(ai);
        equip.Execute(event);
        return true;
    }

    TravelTarget* target = AI_VALUE(TravelTarget*, "travel target");
    if (!target)
        return false;

    if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_PREPARE)
        return false;

    if (target->GetDestination())
    {
        if (EntryTravelDestination* dest = dynamic_cast<EntryTravelDestination*>(target->GetDestination()))
            if (dest->HasNpcFlag(UNIT_NPC_FLAG_TABARDDESIGNER))
                return false;
    }

    return ai->DoSpecificAction("request named travel target::tabard", Event("can buy tabard"), true);
}

bool ai::WantsGuildTabard(PlayerbotAI* ai, Player* bot)
{
    AiObjectContext* context = ai->GetAiObjectContext();

    bool areaLinkedChat = false;
    if (AreaTableEntry const* area = sAreaTableStore.LookupEntry(bot->GetAreaId()))
        areaLinkedChat = area->GetFlags().HasFlag(AreaFlags::LinkedChat);
    bool zoneLinkedChat = false;
    if (AreaTableEntry const* zone = sAreaTableStore.LookupEntry(bot->GetZoneId()))
        zoneLinkedChat = zone->GetFlags().HasFlag(AreaFlags::LinkedChat);

    bool const wearingTabard = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_TABARD) != nullptr;

    social::TabardFacts facts;
    facts.hasGuild = bot->GetGuildId() != 0;
    facts.inCapital = TortoiseBots::world::IsCapitalAreaOrZone(areaLinkedChat, zoneLinkedChat, bot->GetZoneId());
    facts.wearingTabard = wearingTabard;
    facts.ownsTabard = wearingTabard || bot->GetItemCount(kGuildTabardItem) > 0;
    facts.traveling = AI_VALUE(bool, "travel target traveling");
    facts.money = bot->GetMoney();
    facts.price = kGuildTabardPrice;
    return social::WantsGuildTabard(facts);
}

bool BuyTabardAction::isUseful()
{
    return WantsGuildTabard(ai, bot);
}
