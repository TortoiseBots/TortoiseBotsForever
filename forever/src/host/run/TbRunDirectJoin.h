// Slice 6 (direct steps): the follower reads a direct step's judge needs, read once for the facts glue (MemberFact::withLead) and for the executor
// (TbRunOrders' JudgeDirect). TortoiseBots reads the same five numbers per follower (commands/BotCommands.cpp CommanderMoveDirect, commit 562459f15, "cmd
// move direct: followers take the lead bot's line"): its complete navmesh path to the lead bot's spot, its distance and height to the lead bot with the sight
// line between them, and its own line to the point. The join itself is chosen by RemoteCommander::ChooseDirectJoin in the pure header, never here.
//
// Compiled with TORTOISEBOTS_SLICE1 only (the OFF build has no definitions).
#pragma once

#include "Define.h"

#include <cmath>

class Map;
class Player;

namespace TortoiseBots
{
namespace run
{
namespace directjoin
{
// One living follower of a direct step, as its judge reads it. `horizontalToLead` / `verticalToLead` are 2D yards and the height difference.
struct FollowerRead
{
    float horizontalToLead = 0.0f;
    float verticalToLead = 0.0f;
    bool seesLead = false;      // line of sight between the two, both ends raised kDirectLosHeight (read only from near the lead bot)
    bool pathComplete = false;  // a complete navmesh path (PATHFIND_NORMAL, no INCOMPLETE/NOPATH/SHORTCUT) ending within 2 yd of the lead bot's spot
    float pathLength = -1.0f;   // its length, yd
    bool ownLine = false;       // RemoteCommander::OwnDirectLineFits: its own straight line to the point's floor is in reach and in sight
    uint32 pathQueries = 0;     // what the read cost (the facts report's counters)
    uint32 losQueries = 0;
};

// The map height under a direct step's point, as the judge reads it (GetHeightCompat searched down from just above the point, kDirectGroundTolerance + 2.0f);
// INVALID_HEIGHT when there is no floor there.
float StepGround(Player* lead, float x, float y, float z);

// One follower's read for the point (x, y, z) at `ground` (StepGround; the point's z when there is no floor). `map` is the lead bot's map; the follower must
// stand on the same Map object (the same instance), or every read is "no join". A dead follower is read all-false too: the executor refuses it by name.
FollowerRead ReadFollower(Player* follower, Player* lead, Map* map, float x, float y, float z, float ground);
}
}
}
