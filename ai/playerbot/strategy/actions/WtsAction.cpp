#include "playerbot/playerbot.h"
#include "WtsAction.h"

#include "playerbot/RandomBotFacade.h"
#include "playerbot/policy/profession/CraftHirePolicy.h"
#include "playerbot/strategy/values/ItemUsageValue.h"

#include "ItemTemplate.h"
#include "ObjectMgr.h"

#include <sstream>
#include <string>

using namespace ai;

bool WtsAction::Execute(Event& event)
{
    Player* owner = event.GetOwner();
    if (!owner)
        return false;

    // Pool bots take part in trade chatter; a player's owned alt never does.
    if (!sRandomBotFacade.IsRandomBot(bot))
        return false;

    ItemIds itemIds = chat->parseItems(event.GetParam());
    if (itemIds.empty())
        return false;

    uint32 const itemId = *itemIds.begin();
    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
    if (!proto)
        return false;

    ItemUsage const usage = AI_VALUE2(ItemUsage, "item usage", std::to_string(itemId));
    uint32 const buyPrice = ItemUsageValue::GetBotBuyPrice(proto, bot);
    if (!crafthire::ShouldOfferBuy(urand(0, 15), usage != ItemUsage::ITEM_USAGE_NONE, buyPrice))
        return false;

    std::ostringstream out;
    out << "I'll buy " << chat->formatItem(proto) << " for " << chat->formatMoney(buyPrice);
    ai->TellPlayer(owner, out.str());
    return true;
}
