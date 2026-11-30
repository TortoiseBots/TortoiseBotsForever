#pragma once

// Pure rules for the explore travel destinations (TravelMgr.cpp builds them; TravelNode.cpp places one mean-centre hub per
// destination during the first-boot graph generation). Core-free so the selection can be tested without a server.
//
// Tested in tools/test_explore_destination_policy.cpp.

#include <cstdint>
#include <vector>

namespace ai
{
    // A creature spawn seeds an explore destination when its coordinates are valid, its area row exists, and the area carries
    // an exploration bit (Turtle ExploreFlag, ForeverCore AreaBit; a negative one means the area cannot be explored). The
    // destination is keyed by the area id, so every eligible spawn of one area shares one destination and one hub node.
    inline bool ExploreSpawnEligible(bool validPoint, bool areaKnown, int32_t areaBit)
    {
        return validPoint && areaKnown && areaBit >= 0;
    }

    // The points a destination's mean-centre hub is built from: the points above water, or every point when the area has none
    // dry (the area still gets its hub, so it stays connected to the travel graph).
    template <typename Point>
    inline std::vector<Point> const& ExploreHubPointsFor(std::vector<Point> const& dryPoints, std::vector<Point> const& allPoints)
    {
        return dryPoints.empty() ? allPoints : dryPoints;
    }
}
