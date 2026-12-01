#include "playerbot/playerbot.h"
#include "QueryItemUsageAction.h"
#include "playerbot/strategy/ItemVisitors.h"
#include "playerbot/strategy/values/ItemUsageValue.h"

using namespace ai;

// The chat half of TB's action: a whispered item link or name is answered with what the bot would do with it and
// which quest needs it. The item-push branch belongs to the server's own packet flow, which the bot session does not
// feed here.
bool QueryItemUsageAction::Execute(Event& event)
{
    Player* requester = event.GetOwner();
    if (!GetMaster() && !requester)
        return false;

    std::string text = event.GetParam();
    std::vector<ItemQualifier> qualifiers;
    bool reason = false;

    if (text.find("reason ") == 0)
    {
        text = text.substr(8);
        reason = true;
    }
    else if (text.find("reason") == 0)
    {
        text.clear();
        reason = true;
    }

    for (auto& stringQualifier : chat->parseItemQualifiers(text))
            qualifiers.push_back(ItemQualifier(stringQualifier));

    if (qualifiers.empty())
    {
        IterateItemsMask mask = IterateItemsMask((uint8)IterateItemsMask::ITERATE_ITEMS_IN_EQUIP | (uint8)IterateItemsMask::ITERATE_ITEMS_IN_BAGS | (uint8)IterateItemsMask::ITERATE_ITEMS_IN_BANK);

        std::list<Item*> found = ai->InventoryParseItems(text, mask);

        for (auto& item : found)
            qualifiers.push_back(item);
    }

    if (qualifiers.empty())
    {
        // `q` also answers a quest id; only a name that is not an item is worth a refusal.
        if (!text.empty() && !Qualified::isValidNumberString(text))
            ai->TellPlayer(requester, "Give me an item link or name", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        return true;
    }

    for (auto itemQualifier : qualifiers)
    {
        if (!itemQualifier.GetTemplate()) continue;

        ai->TellPlayer(requester, QueryItem(itemQualifier, 0, GetCount(itemQualifier), reason), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
    }
    return true;
}

uint32 QueryItemUsageAction::GetCount(ItemQualifier& qualifier)
{
    IterateItemsMask mask = IterateItemsMask((uint8)IterateItemsMask::ITERATE_ITEMS_IN_EQUIP | (uint8)IterateItemsMask::ITERATE_ITEMS_IN_BAGS);

    FindItemByIdVisitor visitor(qualifier.GetId());
    return ai->InventoryGetItemCount(&visitor, mask);
}

std::string QueryItemUsageAction::QueryItem(ItemQualifier& qualifier, uint32 count, uint32 total, bool reason)
{
    std::ostringstream out;

    std::string usage = QueryItemUsage(qualifier, reason);

    std::string quest = QueryQuestItem(qualifier.GetId());

    if (usage.empty())
        usage = (quest.empty() ? "Useless" : "Quest");

    out << chat->formatItem(qualifier, count, total) << ": " << usage;
    if (!quest.empty())
        out << ", " << quest;
    return out.str();
}

std::string QueryItemUsageAction::QueryItemUsage(ItemQualifier& qualifier, bool reason)
{
    ItemUsage usage = AI_VALUE2(ItemUsage, "item usage", qualifier.GetQualifier());

    if (reason)
        return ItemUsageValue::ReasonForNeed(usage, qualifier, 1, bot);

    switch (usage)
    {
    case ItemUsage::ITEM_USAGE_EQUIP:
        return "Equip";
    case ItemUsage::ITEM_USAGE_BAD_EQUIP:
        return "Equip (temporary)";
    case ItemUsage::ITEM_USAGE_BROKEN_EQUIP:
        return "Broken Equip";
    case ItemUsage::ITEM_USAGE_QUEST:
        return "Quest (other)";
    case ItemUsage::ITEM_USAGE_SKILL:
        return "Tradeskill";
    case ItemUsage::ITEM_USAGE_USE:
        return "Use";
    case ItemUsage::ITEM_USAGE_GUILD_TASK:
        return "Guild task";
    case ItemUsage::ITEM_USAGE_DISENCHANT:
        return "Disenchant";
    case ItemUsage::ITEM_USAGE_VENDOR:
        return "Vendor";
    case ItemUsage::ITEM_USAGE_KEEP:
        return "Useful but have enough";
    case ItemUsage::ITEM_USAGE_BROKEN_AH:
        return "Auctionhouse but damaged";
    case ItemUsage::ITEM_USAGE_AH:
        return "Auctionhouse";
    case ItemUsage::ITEM_USAGE_AMMO:
        return "Ammunition";
    case ItemUsage::ITEM_USAGE_FORCE_NEED:
        return "(forced) need";
    case ItemUsage::ITEM_USAGE_FORCE_GREED:
        return "(forced) greed";
    default:
        break;
    }

    return "";
}

std::string QueryItemUsageAction::QueryQuestItem(uint32 itemId)
{
    QuestStatusMap& questMap = bot->getQuestStatusMap();
    for (QuestStatusMap::const_iterator i = questMap.begin(); i != questMap.end(); i++)
    {
        Quest const* questTemplate = sObjectMgr->GetQuestTemplate(i->first);
        if (!questTemplate)
            continue;

        uint32 questId = questTemplate->GetQuestId();
        QuestStatus status = bot->GetQuestStatus(questId);
        if (status != QUEST_STATUS_INCOMPLETE && (status != QUEST_STATUS_COMPLETE || bot->GetQuestRewardStatus(questId)))
            continue;

        for (QuestObjective const& objective : questTemplate->GetObjectives())
        {
            if (objective.Type != QUEST_OBJECTIVE_ITEM || uint32(std::max(0, objective.ObjectID)) != itemId)
                continue;

            int32 const required = objective.Amount;
            int32 const available = std::max(0, bot->GetQuestObjectiveData(questId, objective.ID));
            if (!required)
                continue;

            return chat->formatQuestObjective(chat->formatQuest(questTemplate), available, required);
        }
    }

    return "";
}
