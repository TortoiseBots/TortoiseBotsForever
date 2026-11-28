#include "playerbot/playerbot.h"
#include "host/TbBotChat.h"
#include "host/TbBotChatPure.h"
#include "playerbot/strategy/ItemVisitors.h"
#include "playerbot/strategy/values/ItemUsageValue.h"
#include "SuggestAction.h"
#include "TbBotMgr.h"

using namespace ai;

namespace
{
namespace pure = TortoiseBots::botchat::pure;

// The trade goods a bot may actually hand over: unbound, in the bags, at least one item in the stack.
class TradeGoodsVisitor : public IterateItemsVisitor
{
public:
    bool Visit(Item* item) override
    {
        ItemTemplate const* proto = item ? item->GetTemplate() : nullptr;
        if (!proto || proto->GetClass() != ITEM_CLASS_TRADE_GOODS)
            return true;
        if (item->IsSoulBound() || !item->GetCount())
            return true;
        items.push_back(item);
        return true;
    }

    std::vector<Item*> items;
};

}

bool SuggestActionBase::isUseful()
{
    if (!tbhost::botchat::SuggestEnabled())
        return false;
    if (!ai->AllowActivity())
        return false;
    if (ai->HasStrategy("silent", BotState::BOT_STATE_NON_COMBAT))
        return false;

    Player* bot = ai->GetBot();
    // The Turtle rows belonged to free pool bots that were not grouped and not inside an instance; a commanded or grouped
    // bot already has a listener and the line would be noise.
    // A free pool bot: the port's random-bot facade always answers false, so ask the bot manager.
    TortoiseBots::BotMgr& manager = TortoiseBots::BotMgr::Instance();
    if (!manager.IsPoolBot(bot->GetGUID()) || manager.IsOwnedBot(bot->GetGUID()) || bot->GetGroup() || bot->GetInstanceId())
        return false;
    if (!pure::MaySay(AI_VALUE2(time_t, "last said", "suggest"), time(nullptr)))
        return false;
    if (!pure::MaySay(AI_VALUE2(time_t, "last said", GetName()), time(nullptr)))
        return false;
    if (!ai->HasPlayerNearby(sWorld->getFloatConfig(CONFIG_LISTEN_RANGE_SAY)))
        return false;

    return true;
}

void SuggestActionBase::StampSpoken(bool said)
{
    SET_AI_VALUE2(time_t, "last said", GetName(), time(nullptr));
    if (said)
        SET_AI_VALUE2(time_t, "last said", "suggest", time(nullptr));
}

bool SuggestWhatToDoAction::Execute(Event& /*event*/)
{
    Player* bot = ai->GetBot();
    std::string text;

    std::uint32_t const roll = urand(0, 2);
    if (roll == 0)
    {
        char const* dungeon = pure::DungeonFor(std::uint8_t(bot->GetLevel()), urand(0, 255));
        if (dungeon && dungeon[0])
            text = tbhost::botchat::SuggestLine("instance", urand(0, 15), { dungeon });
    }
    else if (roll == 1)
    {
        std::vector<std::string> quests;
        for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
        {
            uint32 const questId = GetQuestSlotIdCompat(bot, slot);
            if (!questId)
                continue;
            QuestStatus const status = bot->GetQuestStatus(questId);
            if (status != QUEST_STATUS_INCOMPLETE && status != QUEST_STATUS_NONE)
                continue;
            if (Quest const* quest = sObjectMgr->GetQuestTemplate(questId))
                quests.push_back(ChatHelper::formatQuest(quest));
        }
        if (!quests.empty())
            text = tbhost::botchat::SuggestLine("quest", urand(0, 15), { quests[urand(0, std::uint32_t(quests.size() - 1))] });
    }

    if (text.empty())
        text = tbhost::botchat::SuggestLine("something", urand(0, 15));

    // Stamp even when this attempt has nothing to name: otherwise the "often" row rescans the quest log and bags every
    // five seconds for a bot that is standing in the wrong place.
    bool const said = !text.empty() && ai->Say(text);
    StampSpoken(said);

    return said;
}

bool SuggestTradeAction::Execute(Event& /*event*/)
{
    TradeGoodsVisitor visitor;
    ai->InventoryIterateItems(&visitor, IterateItemsMask::ITERATE_ITEMS_IN_BAGS);

    std::string text;
    if (!visitor.items.empty())
    {
        Item* item = visitor.items[urand(0, std::uint32_t(visitor.items.size() - 1))];
        ItemTemplate const* proto = item->GetTemplate();
        uint32 const count = item->GetCount();
        uint32 const price = ItemUsageValue::GetBotSellPrice(proto, ai->GetBot()) * count;
        if (price)
        {
            text = tbhost::botchat::SuggestLine("sell", urand(0, 15),
                { ChatHelper::formatItem(proto, static_cast<int>(count)), ChatHelper::formatMoney(price) });
        }
    }

    bool const said = !text.empty() && ai->Say(text);
    StampSpoken(said);

    return said;
}
