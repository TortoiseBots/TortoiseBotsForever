#include "playerbot/playerbot.h"
#include "ResistGearStrategy.h"
#include "playerbot/TbCompatResist.h"

using namespace ai;

// A boss of the table that is alive inside `range` settles the question; two listed bosses in range at once (rare, a
// hall with two encounters) answer with whichever the grid visit lists first, and the second one arms after the first.
int ai::ListedBossSchoolInRange(PlayerbotAI* ai, float range)
{
    if (!ai || !ai->GetBot() || range <= 0.0f)
        return 0;
    // "possible targets", not "nearest npcs": a listed boss is HOSTILE, and NearestNpcsValue::AcceptUnit drops every
    // hostile unit, so the boss could never arm a set through it. This value walks the unfriendly units the bot can see
    // (alive, attackable, not evading) and is the one the raid kits already read.
    Value<std::list<ObjectGuid>>* value = ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("possible targets");
    if (!value)
        return 0;
    Player* bot = ai->GetBot();
    std::list<ObjectGuid> npcs = value->Get();
    for (ObjectGuid const& guid : npcs)
    {
        Unit* unit = ai->GetUnit(guid);
        if (!unit || !unit->IsAlive())
            continue;
        int const school = ResistGearSchoolForCompat(unit->GetEntry());
        if (!school)
            continue;
        // The value already limits itself to what the bot can see (AiPlayerbot.SightDistance, 60 yd by default), so an
        // arming range above that behaves as the sight distance: `range` only narrows it.
        if (bot->GetDistance(unit) <= range)
            return school;
    }
    return 0;
}

void ResistGearStrategy::InitNonCombatTriggers(std::list<TriggerNode*>& triggers)
{
    // Both rows sit at ACTION_NORMAL: no fight waits on a gear swap, and a higher row would cut into travel and buffs.
    // The two cannot be active at once (the arming rule refuses a bot that already holds a set).
    triggers.push_back(new TriggerNode(
        "resist gear release",
        NextAction::array(0, new NextAction("resist gear off", ACTION_NORMAL + 2), NULL)));

    triggers.push_back(new TriggerNode(
        "resist gear due",
        NextAction::array(0, new NextAction("resist gear on", ACTION_NORMAL + 1), NULL)));
}
