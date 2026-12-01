#include "playerbot/playerbot.h"
#include "GuildStrategy.h"

using namespace ai;

void GuildStrategy::InitNonCombatTriggers(std::list<TriggerNode*>& triggers)
{
    triggers.push_back(new TriggerNode(
        "random",
        NextAction::array(0, new NextAction("guild manage nearby", 4.0f), NULL)));

    triggers.push_back(new TriggerNode(
        "buy tabard",
        NextAction::array(0, new NextAction("buy tabard", 10.0f), NULL)));
}
