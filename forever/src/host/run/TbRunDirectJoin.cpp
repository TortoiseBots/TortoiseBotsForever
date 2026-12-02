// Slice 6 (direct steps): see TbRunDirectJoin.h. TortoiseBots' per-follower reads of a direct step's judge, on the core's public API.
#include "host/TbCoreGlue.h"
#include "host/run/TbRunDirectJoin.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1


#include "host/TbUnitHelpers.h"
#include "runtime/RemoteCommanderPolicy.h"

#include <cmath>

#include "Map.h"
#include "PathGenerator.h"
#include "Player.h"

namespace TortoiseBots
{
namespace run
{
namespace directjoin
{
namespace
{
bool Valid(float x, float y, float z)
{
    return Trinity::IsValidMapCoord(x, y, z);
}
}

float StepGround(Player* lead, float x, float y, float z)
{
    if (!lead || !lead->FindMap() || !Valid(x, y, z))
        return INVALID_HEIGHT;
    return GetHeightCompat(lead->FindMap(), x, y, z, true, RemoteCommander::kDirectGroundTolerance + 2.0f);
}

FollowerRead ReadFollower(Player* follower, Player* lead, Map* map, float x, float y, float z, float ground)
{
    FollowerRead read;
    if (!follower || !lead || !map || follower == lead || !follower->IsAlive() || !follower->IsInWorld() || follower->FindMap() != map)
        return read;
    float const fx = follower->GetPositionX(), fy = follower->GetPositionY(), fz = follower->GetPositionZ();
    float const lx = lead->GetPositionX(), ly = lead->GetPositionY(), lz = lead->GetPositionZ();
    if (!Valid(fx, fy, fz) || !Valid(lx, ly, lz) || !Valid(x, y, z) || !std::isfinite(ground) || ground <= INVALID_HEIGHT)
        return read;
    ++read.pathQueries;
    PathGenerator path(follower);
    bool const calculated = PathCalculateCompat(path, G3D::Vector3(fx, fy, fz), G3D::Vector3(lx, ly, lz), false);
    uint32 const type = PathTypeCompat(path);
    G3D::Vector3 const end = PathActualEndCompat(path);
    float const endOffset = std::sqrt((end.x - lx) * (end.x - lx) + (end.y - ly) * (end.y - ly) + (end.z - lz) * (end.z - lz));
    read.pathComplete = calculated && (type & PATHFIND_NORMAL) && !(type & (PATHFIND_INCOMPLETE | PATHFIND_NOPATH | PATHFIND_SHORTCUT)) &&
        endOffset <= 2.0f && PathPointsCompat(path).size() >= 2;
    read.pathLength = read.pathComplete ? PathLengthCompat(path) : -1.0f;

    read.horizontalToLead = std::sqrt((fx - lx) * (fx - lx) + (fy - ly) * (fy - ly));
    read.verticalToLead = fz - lz;
    float const h = RemoteCommander::kDirectLosHeight;
    bool const nearLead = read.horizontalToLead <= RemoteCommander::kDirectNearLead &&
        std::fabs(read.verticalToLead) <= RemoteCommander::kDirectNearLeadVertical;
    if (nearLead)
    {
        ++read.losQueries;
        read.seesLead = IsInLineOfSightCompat(map, fx, fy, fz + h, lx, ly, lz + h);
    }
    float const horizontalToPoint = std::sqrt((x - fx) * (x - fx) + (y - fy) * (y - fy));
    ++read.losQueries;
    bool const seesPoint = IsInLineOfSightCompat(map, fx, fy, fz + h, x, y, ground + h);
    read.ownLine = RemoteCommander::OwnDirectLineFits(horizontalToPoint, read.verticalToLead, seesPoint);
    return read;
}
}
}
}

#endif
