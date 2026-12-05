#include "Player.h"
#include "MoveSplineInit.h"

#include "host/bg/TbBgMapData.h"

namespace Movement
{
int32_t MoveSplineInit::Launch()
{
    if (!_unit)
        return 0;
    ++_unit->movespline->id;
    _unit->movespline->finalized = false;
    _unit->movespline->started = true;
    _unit->lastLaunchedPath = _path;
    return 1;
}
}

namespace TortoiseBots
{
namespace bg
{
// The walk test names no AbNode click, so the banner lookup only has to link.
BgMapInfo const* BgMapByMapId(std::uint32_t)
{
    static BgMapInfo info;
    return &info;
}
}
}
