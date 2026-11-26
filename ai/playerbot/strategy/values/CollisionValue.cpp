
#include "playerbot/playerbot.h"
#include "CollisionValue.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/ServerFacade.h"

#include "Maps/GridNotifiers.h"
#include "Maps/GridNotifiersImpl.h"
#include "Maps/CellImpl.h"
#include "host/TbGridHelpers.h"

using namespace ai;

bool CollisionValue::Calculate()
{
    Unit* target = AI_VALUE(Unit*, qualifier);
    if (!target)
        return false;

    std::list<Unit*> targets;
    float range = sPlayerbotAIConfig.contactDistance;
    MaNGOS::AnyUnitInObjectRangeCheck u_check(bot, range);
    TortoiseBots::units::VisitUnits(bot, targets, u_check, range);

    for (std::list<Unit*>::iterator i = targets.begin(); i != targets.end(); ++i)
    {
        Unit* target = *i;
        if (bot == target) continue;

        if (!bot->CanSeeOrDetect(target))
            continue;

        float dist = sServerFacade.GetDistance2d(bot, target->GetPositionX(), target->GetPositionY());
        if (sServerFacade.IsDistanceLessThan(dist, target->GetBoundingRadius())) return true;
    }

    return false;
}
