#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <utility>

// Pure cache policy for travel-node walk legs (startPos -> startNode and
// endNode -> endPos) in TravelNodeMap::getRoute.
//
// Navmesh walk-leg reachability for grounded bot players depends only on the
// node, the quantized world point, the map/instance navmesh, and the leg
// direction. Sharing both positive and negative results across bots avoids
// repeating full Detour path searches (and water-surface retries) when many
// bots evaluate the same destination or stand in the same hub.

namespace ai
{
    constexpr std::int64_t TRAVEL_WALK_LEG_CACHE_TTL_SEC = 300;
    constexpr std::size_t TRAVEL_WALK_LEG_CACHE_MAX_ENTRIES = 16384;
    // 1 yd keeps cached endpoints inside both TRAVEL_WALK_LEG_REACH_YD (5 yd)
    // and isPathTo's default maxZDistance (2 yd) while merging identical
    // destination coordinates and sub-yard jitter.
    constexpr float TRAVEL_WALK_LEG_QUANTIZE_YD = 1.0f;

    enum class TravelWalkLegDirection : std::uint8_t
    {
        StartToNode = 0,
        NodeToEnd = 1
    };

    struct TravelWalkLegKey
    {
        std::uint64_t nodeKey = 0;
        std::uint32_t mapId = 0;
        std::uint32_t instanceId = 0;
        std::int32_t cellX = 0;
        std::int32_t cellY = 0;
        std::int32_t cellZ = 0;
        std::uint8_t direction = 0;

        bool operator==(TravelWalkLegKey const& other) const
        {
            return nodeKey == other.nodeKey
                && mapId == other.mapId
                && instanceId == other.instanceId
                && cellX == other.cellX
                && cellY == other.cellY
                && cellZ == other.cellZ
                && direction == other.direction;
        }
    };

    struct TravelWalkLegKeyHash
    {
        std::size_t operator()(TravelWalkLegKey const& key) const
        {
            auto mix = [](std::uint64_t& seed, std::uint64_t value)
            {
                seed ^= value + 0x9e3779b97f4a7c15ull + (seed << 6) + (seed >> 2);
            };
            std::uint64_t h = key.nodeKey;
            mix(h, (static_cast<std::uint64_t>(key.mapId) << 32) | key.instanceId);
            mix(h, (static_cast<std::uint64_t>(static_cast<std::uint32_t>(key.cellX)) << 32)
                | static_cast<std::uint32_t>(key.cellY));
            mix(h, (static_cast<std::uint64_t>(static_cast<std::uint32_t>(key.cellZ)) << 8)
                | key.direction);
            return static_cast<std::size_t>(h);
        }
    };

    inline std::int32_t QuantizeTravelWalkLegCoord(float coord, float stepYd = TRAVEL_WALK_LEG_QUANTIZE_YD)
    {
        return static_cast<std::int32_t>(std::floor(coord / stepYd));
    }

    inline TravelWalkLegKey MakeTravelWalkLegKey(std::uint64_t nodeKey,
        std::uint32_t mapId, std::uint32_t instanceId,
        float x, float y, float z,
        TravelWalkLegDirection direction,
        float stepYd = TRAVEL_WALK_LEG_QUANTIZE_YD)
    {
        TravelWalkLegKey key;
        key.nodeKey = nodeKey;
        key.mapId = mapId;
        key.instanceId = instanceId;
        key.cellX = QuantizeTravelWalkLegCoord(x, stepYd);
        key.cellY = QuantizeTravelWalkLegCoord(y, stepYd);
        key.cellZ = QuantizeTravelWalkLegCoord(z, stepYd);
        key.direction = static_cast<std::uint8_t>(direction);
        return key;
    }

    template <typename PathT>
    class TravelWalkLegCache
    {
    public:
        explicit TravelWalkLegCache(
            std::int64_t ttlSec = TRAVEL_WALK_LEG_CACHE_TTL_SEC,
            std::size_t maxEntries = TRAVEL_WALK_LEG_CACHE_MAX_ENTRIES)
            : m_ttlSec(ttlSec), m_maxEntries(maxEntries) {}

        bool Lookup(TravelWalkLegKey const& key, std::int64_t nowSec,
            bool& reachableOut, PathT& pathOut) const
        {
            auto it = m_entries.find(key);
            if (it == m_entries.end() || it->second.expiresAt <= nowSec)
                return false;

            reachableOut = it->second.reachable;
            if (reachableOut)
                pathOut = it->second.path;
            else
                pathOut.clear();
            return true;
        }

        void Store(TravelWalkLegKey const& key, bool reachable, PathT path, std::int64_t nowSec)
        {
            if (m_maxEntries == 0)
                return;

            if (m_entries.size() >= m_maxEntries && m_entries.find(key) == m_entries.end())
            {
                for (auto it = m_entries.begin(); it != m_entries.end();)
                    it = it->second.expiresAt <= nowSec ? m_entries.erase(it) : std::next(it);

                if (m_entries.size() >= m_maxEntries)
                    m_entries.clear();
            }

            Entry entry;
            entry.reachable = reachable;
            if (reachable)
                entry.path = std::move(path);
            entry.expiresAt = nowSec + m_ttlSec;
            m_entries[key] = std::move(entry);
        }

        void Clear() { m_entries.clear(); }
        std::size_t Size() const { return m_entries.size(); }

    private:
        struct Entry
        {
            bool reachable = false;
            PathT path;
            std::int64_t expiresAt = 0;
        };

        std::int64_t m_ttlSec;
        std::size_t m_maxEntries;
        std::unordered_map<TravelWalkLegKey, Entry, TravelWalkLegKeyHash> m_entries;
    };
} // namespace ai
