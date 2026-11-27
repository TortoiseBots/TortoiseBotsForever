#pragma once

// Pure decision rules for the first-boot travel graph generation (TravelNode.cpp, WorldPosition.cpp). Kept in a standalone
// header so unit tests can verify sparse walk-link gating, detour endpoint slope/jump checks, taxi leg guards, the per-tile
// navmesh probe and the de-duplication of the small-cluster removal without a server binary.
//
// Tested in tools/test_travel_graph_gen_policy.cpp.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ai
{
    // First-boot density limits: each node links to at most 8 nearest neighbours within 400 yd, and skips a Detour query
    // when an existing graph route is already within 1.5x of the direct distance.
    constexpr std::uint32_t kTravelGenMaxLinksPerNode = 8;
    constexpr float kTravelGenLinkRadius = 400.0f;
    constexpr float kTravelGenExistingRouteMaxRatio = 1.5f;

    // Detour nearest-poly snap ceiling: reject a snap more than 3 yd above the query point (a bridge or roof overhead).
    constexpr float kTravelGenMaxPolySnapAboveYd = 3.0f;

    inline bool TravelGenPolySnapAllowed(float queryZ, float polyZ)
    {
        return polyZ <= queryZ + kTravelGenMaxPolySnapAboveYd;
    }

    // True when an existing route between two nodes is short enough that probing a direct walk link is unnecessary.
    inline bool TravelGenExistingRouteSufficient(float routeDistance, float directDistance)
    {
        return routeDistance > 0.0f && directDistance > 0.0f &&
            routeDistance < directDistance * kTravelGenExistingRouteMaxRatio;
    }

    // True when a 2-point walk path is an unpathed jump (> 5 yd straight hop with no intermediate navmesh vertices).
    inline bool TravelGenIsTwoPointJump(std::size_t pathPoints, float startEndDistance)
    {
        return pathPoints == 2 && startEndDistance > 5.0f;
    }

    // True when the first or last leg of a multi-point walk path climbs or drops more than 10 yd vertically at a
    // vertical-to-horizontal ratio > 2.
    inline bool TravelGenEndpointStepTooSteep(float verticalDelta, float horizontalDist)
    {
        return verticalDelta > 10.0f && (horizontalDist == 0.0f || verticalDelta / horizontalDist > 2.0f);
    }

    // True when a taxi path between two endpoints is eligible for the travel graph: valid path index, non-empty node list,
    // both ends on the same map, and distinct start/end nodes.
    inline bool TravelGenTaxiPathEligible(std::uint32_t pathId, std::size_t tableSize,
        std::size_t legCount, std::uint32_t startMapId, std::uint32_t endMapId,
        bool startOverworld, bool endOverworld, bool sameNode)
    {
        if (pathId >= tableSize || legCount == 0)
            return false;
        if (startMapId != endMapId)
            return false;
        if (!startOverworld || !endOverworld)
            return false;
        if (sameNode)
            return false;
        return true;
    }

    // World grid indices are 0..maxGrids-1 (64 on a WoW map). A probe or a tile load outside them never has a tile.
    inline bool TravelGenGridInBounds(int gridX, int gridY, int maxGrids)
    {
        return gridX >= 0 && gridX < maxGrids && gridY >= 0 && gridY < maxGrids;
    }

    // Horizontal map coordinates lie strictly inside (-halfExtent, +halfExtent), where halfExtent = (maxGrids / 2) * gridSize.
    // Validating x/y before converting to int grid indices avoids negative-zero truncation in int(32 - c / gridSize) just
    // past the positive edge (which mapped +32.1 grids to grid 0) and UB on non-finite or huge floats.
    inline bool TravelGenPointInMapBounds(float x, float y, int maxGrids, float gridSize)
    {
        if (maxGrids <= 0 || !std::isfinite(gridSize) || gridSize <= 0.0f)
            return false;
        if (!std::isfinite(x) || !std::isfinite(y))
            return false;
        double const halfExtent = (double(maxGrids) * 0.5) * double(gridSize);
        return std::fabs(double(x)) < halfExtent && std::fabs(double(y)) < halfExtent;
    }

    inline bool TravelGenPointToGrid(float x, float y, int maxGrids, float gridSize, int& gridX, int& gridY)
    {
        if (!TravelGenPointInMapBounds(x, y, maxGrids, gridSize))
            return false;
        double const centerGrid = double(maxGrids) * 0.5;
        gridX = int(std::floor(centerGrid - double(x) / double(gridSize)));
        gridY = int(std::floor(centerGrid - double(y) / double(gridSize)));
        return TravelGenGridInBounds(gridX, gridY, maxGrids);
    }

    // First-boot persistence notice: only promise that later starts load the graph after an empty-store build has
    // actually persisted at least one node. If everything was pruned to 0 nodes (or the store is not writable), tell
    // the operator explicitly so they know the next boot will run generation again.
    enum class TravelGenPersistNotice
    {
        None,
        SavedReuseOnNextBoot,
        EmptyStoreRemains,
        NotWritable
    };

    inline TravelGenPersistNotice DecideTravelGenPersistNotice(bool fromEmptyStore, bool persisted, std::size_t savedNodes)
    {
        if (!fromEmptyStore)
            return TravelGenPersistNotice::None;
        if (!persisted)
            return TravelGenPersistNotice::NotWritable;
        return savedNodes > 0 ? TravelGenPersistNotice::SavedReuseOnNextBoot
                              : TravelGenPersistNotice::EmptyStoreRemains;
    }

    // First-boot progress is counted in start nodes, not in candidate attempts: a node on missing tiles or across
    // uncrossable terrain can fail any number of candidates before eight links succeed, so attempts have no bounded
    // total. One line per step of finished nodes gives about 25 lines for the whole pass.
    constexpr std::uint32_t kTravelGenProgressUpdates = 25;

    inline std::uint32_t TravelGenProgressStep(std::uint32_t totalNodes)
    {
        return totalNodes ? (totalNodes + kTravelGenProgressUpdates - 1) / kTravelGenProgressUpdates : 0;
    }

    // True when a progress line is due: one step of finished nodes since the last line, and always on the last node.
    inline bool TravelGenProgressDue(std::uint32_t doneNodes, std::uint32_t totalNodes, std::uint32_t loggedNodes)
    {
        if (!totalNodes || doneNodes <= loggedNodes)
            return false;
        return doneNodes >= totalNodes || doneNodes - loggedNodes >= TravelGenProgressStep(totalNodes);
    }

    // Minutes left of the first-boot walk-link pass: the seconds spent scaled by the nodes still to do over the nodes done.
    // 0 until a node is done (no rate to scale) or with nothing left.
    inline std::uint32_t TravelGenEtaMinutes(std::uint32_t elapsedSec, std::uint32_t doneNodes, std::uint32_t leftNodes)
    {
        if (!doneNodes || !leftNodes)
            return 0;
        return std::uint32_t(std::uint64_t(elapsedSec) * leftNodes / doneNodes / 60);
    }

    // Directed reachability in removeLowNodes: when node A reaches a small cluster {A, C} (< 5 nodes) and node B -> C
    // reaches the same {C} (< 5 nodes), C appears in both GetNodeMap(true) lists. De-duplicating the removal list keeps
    // removeNode(C) from running twice (use-after-free and double delete on C).
    template <typename NodePtr>
    inline void TravelGenAppendUniqueRemovals(std::vector<NodePtr>& remNodes,
        std::vector<NodePtr> const& component)
    {
        for (NodePtr const& reached : component)
            if (std::find(remNodes.begin(), remNodes.end(), reached) == remNodes.end())
                remNodes.push_back(reached);
    }
}
