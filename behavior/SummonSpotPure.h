#pragma once

// Where a summoned character lands beside its summoner: the ring of candidate spots at the follow distance, every
// 45 degrees, taken only when the ring point is safe (behavior/SummonPointPolicy.h) and the summoner sees it; otherwise
// the summoner's own spot, when the summoner sees that.
//
// Plain data and a probe the caller fills from the world, so the walk is exercised standalone
// (tools/test_summon_spot_policy.cpp) and the two call sites (the summon service and the legacy `summon` action's
// FindSpotBeside) share one copy of it.

#include "SummonPointPolicy.h"

#include <cmath>

namespace TortoiseBots {

// A probe answers three questions about one candidate spot. `Ground` leaves `z` alone when the map found no floor
// within its height search (Map::GetHeight above the summoner's z), exactly as WorldObject::UpdateGroundPositionZ does.
// `InLineOfSight` is the summoner's line of sight to the point, raised by the moving character's collision height.
struct SummonSpotProbe
{
    // Virtual so the template below can take a reference to either call site's probe without a second copy of the walk.
    virtual ~SummonSpotProbe() = default;
    virtual float OriginX() const = 0;
    virtual float OriginY() const = 0;
    virtual float OriginZ() const = 0;
    virtual bool Ground(float& x, float& y, float& z) const = 0;
    virtual bool InLineOfSight(float x, float y, float z) const = 0;
};

// True = a point was chosen (outX/outY/outZ set). The summoner's own spot is the last answer, so this is false only
// when the summoner does not see its own feet (a broken vmap, not a normal map state).
inline bool SummonSpotBeside(SummonSpotProbe const& probe, float followRange, float followAngle, float maxDrop,
    float& outX, float& outY, float& outZ)
{
    float const originX = probe.OriginX();
    float const originY = probe.OriginY();
    float const originZ = probe.OriginZ();
    double const pi = 3.14159265358979323846;
    double const step = pi / 4.0;
    for (double angle = double(followAngle) - pi; angle <= double(followAngle) + pi + 1e-9; angle += step)
    {
        float x = originX + float(std::cos(angle)) * followRange;
        float y = originY + float(std::sin(angle)) * followRange;
        float z = originZ;
        bool const groundFound = probe.Ground(x, y, z);
        if (!SummonPointIsSafe(groundFound, originZ, z, groundFound && probe.InLineOfSight(x, y, z), maxDrop))
        {
            x = originX;
            y = originY;
            z = originZ;
        }
        if (probe.InLineOfSight(x, y, z))
        {
            outX = x;
            outY = y;
            outZ = z;
            return true;
        }
    }
    return false;
}

} // namespace TortoiseBots
