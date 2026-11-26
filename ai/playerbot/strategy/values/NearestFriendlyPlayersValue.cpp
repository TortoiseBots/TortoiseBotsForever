
#include "playerbot/playerbot.h"
#include "NearestFriendlyPlayersValue.h"

#include "host/TbGridHelpers.h"
#include "Maps/GridNotifiers.h"
#include "Maps/GridNotifiersImpl.h"
#include "Maps/CellImpl.h"

using namespace ai;
using namespace MaNGOS;

void NearestFriendlyPlayersValue::FindUnits(std::list<Unit*> &targets)
{
    TortoiseBots::units::VisitFriendlyUnits(bot, targets, range);
}

bool NearestFriendlyPlayersValue::AcceptUnit(Unit* unit)
{
    ObjectGuid guid = unit->GetGUID();
    return guid.IsPlayer() && guid != ai->GetBot()->GetGUID();
}
