#include "playerbot/playerbot.h"
#include "ResistGearStrategy.h"

using namespace ai;

void ResistGearStrategy::InitNonCombatTriggers(std::list<TriggerNode*>& triggers)
{
    // Both rows sit at ACTION_NORMAL: no fight waits on a gear swap, and a higher row would cut into travel and buffs.
    // The two cannot be active at once (the arming rule refuses a bot that already holds a set; a hold whose set is
    // wrong for the boss at hand releases first, and the arming row takes the next tick).
    triggers.push_back(new TriggerNode(
        "resist gear release",
        NextAction::array(0, new NextAction("resist gear off", ACTION_NORMAL + 2), NULL)));

    triggers.push_back(new TriggerNode(
        "resist gear due",
        NextAction::array(0, new NextAction("resist gear on", ACTION_NORMAL + 1), NULL)));
}
