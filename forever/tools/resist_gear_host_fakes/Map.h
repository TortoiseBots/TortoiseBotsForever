// The map questions the resist-gear host asks: is this a raid (where the swap arms), and which creatures are in the
// world on it (the release reads the alive listed bosses of the map). The store is the core's spawn-id keyed one, so a
// caller walks it the same way it walks the real map.
#pragma once

#include "Creature.h"
#include "ObjectGuid.h"

#include <ctime>
#include <unordered_map>

class Map
{
public:
    explicit Map(bool raid, uint32 mapId = 409, uint32 instanceId = 0)
        : _raid(raid), _mapId(mapId), _instanceId(instanceId) {}
    bool IsRaid() const { return _raid; }
    uint32 GetId() const { return _mapId; }
    uint32 GetInstanceId() const { return _instanceId; }

    // The core's respawn record: a spawn with a scheduled respawn died in this instance (a nonzero answer). The check
    // sets it per spawn id and never reads a database.
    time_t GetCreatureRespawnTime(uint64 spawnId) const
    {
        auto const it = _respawnTimes.find(spawnId);
        return it == _respawnTimes.end() ? 0 : it->second;
    }
    void SetCreatureRespawnTime(uint64 spawnId, time_t at) { _respawnTimes[spawnId] = at; }

    using CreatureBySpawnIdContainer = std::unordered_multimap<uint64, Creature*>;

    CreatureBySpawnIdContainer& GetCreatureBySpawnIdStore()
    {
        ++storeWalks;
        return _creatures;
    }
    CreatureBySpawnIdContainer const& GetCreatureBySpawnIdStore() const
    {
        ++storeWalks;
        return _creatures;
    }

    Creature* GetCreature(ObjectGuid const& guid) const
    {
        for (auto const& entry : _creatures)
            if (entry.second->GetGUID() == guid)
                return entry.second;
        return nullptr;
    }

    // The check's own helper: a creature enters the world (a spawn id, as the core keys it).
    void AddCreature(uint64 spawnId, Creature* creature) { _creatures.emplace(spawnId, creature); }

    mutable int storeWalks = 0;   // how many times a caller walked the store (the check's re-walk count)

    // The check's between-scenario reset.
    void ClearCreatures()
    {
        _creatures.clear();
        _respawnTimes.clear();
    }

private:
    bool _raid = false;
    uint32 _mapId = 409;
    uint32 _instanceId = 0;
    CreatureBySpawnIdContainer _creatures;
    std::unordered_map<uint64, time_t> _respawnTimes;
};
