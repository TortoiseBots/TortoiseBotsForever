#include "playerbot/playerbot.h"
#include "ServiceNpcsInReach.h"

#include "Creature.h"
#include "host/TbGridHelpers.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/ServerFacade.h"

using namespace ai;

std::list<Creature*> ai::ServiceCreaturesInReach(Player* bot)
{
    std::list<Creature*> result;
    if (!bot || !bot->IsInWorld())
        return result;

    std::list<Unit*> units;
    Trinity::AnyUnitInObjectRangeCheck check(bot, INTERACTION_DISTANCE);
    TortoiseBots::units::VisitUnits(bot, units, check, INTERACTION_DISTANCE);

    for (Unit* unit : units)
        if (unit->IsCreature())
            result.push_back(unit->ToCreature());
    return result;
}

Creature* ai::NearestNpcWithFlagInSight(Player* bot, unsigned npcFlags, float& yards)
{
    yards = 0.0f;
    if (!bot || !bot->IsInWorld())
        return nullptr;

    float const range = sPlayerbotAIConfig.sightDistance;
    std::list<Unit*> units;
    Trinity::AnyUnitInObjectRangeCheck check(bot, range);
    TortoiseBots::units::VisitUnits(bot, units, check, range);

    Creature* nearest = nullptr;
    for (Unit* unit : units)
    {
        if (!unit->IsCreature() || sServerFacade.IsHostileTo(unit, bot))
            continue;

        Creature* creature = unit->ToCreature();
        if (!creature->HasNpcFlag(static_cast<NPCFlags>(npcFlags)))
            continue;

        float const distance = bot->GetDistance(creature);
        if (!nearest || distance < yards)
        {
            nearest = creature;
            yards = distance;
        }
    }
    return nearest;
}
