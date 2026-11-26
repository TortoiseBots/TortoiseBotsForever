#include "playerbot/playerbot.h"
#include "RaidConsumablesStrategy.h"

using namespace ai;

void RaidConsumablesStrategy::InitNonCombatTriggers(std::list<TriggerNode*>& triggers)
{
    // One row, out of combat. The relevance sits in the upkeep band (food and drink are 6, maintenance 5): a buff that is
    // due happens before the bot wanders off, and the trigger's own 3 s interval is what limits it to one try per 3 s.
    triggers.push_back(new TriggerNode(
        "raid consumable due",
        NextAction::array(0, new NextAction("raid consumable", 5.0f), NULL)));
}
