#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace ai
{
    // The taxi node -> zone cache: node id -> zone area id, 0 when the node's tile
    // could not be resolved. Built once at startup (TravelMgr::LoadTaxiNodeZones)
    // and read-only afterwards, so a travel tick never asks the terrain for a
    // zone (which would load that tile's vmap on the world thread). A missing or
    // zero entry fails closed: the flight planner refuses the destination.
    class TaxiNodeZoneCache
    {
    public:
        // Size the table for node ids in [0, nodeCapacity); every slot starts unknown.
        void Reset(std::size_t nodeCapacity) { zones_.assign(nodeCapacity, 0); }

        void Clear() { zones_.clear(); }

        void Record(std::uint32_t nodeId, std::uint32_t zoneId)
        {
            if (nodeId < zones_.size())
                zones_[nodeId] = zoneId;
        }

        std::uint32_t ZoneOf(std::uint32_t nodeId) const
        {
            return nodeId < zones_.size() ? zones_[nodeId] : 0;
        }

        std::size_t Size() const { return zones_.size(); }

    private:
        std::vector<std::uint32_t> zones_;
    };
}
