#pragma once
#include <cmath>

namespace TortoiseBots {

constexpr float kMaxSummonGroundDrop = 4.0f;

// "Is this point beside the summoner safe to land on?"
//
// A summon point is used only when the core found a floor under it (Map::GetHeight above INVALID_HEIGHT), that floor
// is within kMaxSummonGroundDrop of the summoner's z, and the summoner sees it. No floor found within the core's height
// search (10 yd) means a drop: keeping the summoner's z there teleports the bot into mid-air (Wailing Caverns, the
// Serpentis foot, 47 yd below).
//
// Plain data, no core types, so tools/test_summon_point_policy.cpp can
// exercise it standalone.
inline bool SummonPointIsSafe(bool groundFound, float originZ, float groundZ, bool inLos,
                              float maxDrop = kMaxSummonGroundDrop)
{
    return groundFound && std::fabs(groundZ - originZ) <= maxDrop && inLos;
}

} // namespace TortoiseBots
