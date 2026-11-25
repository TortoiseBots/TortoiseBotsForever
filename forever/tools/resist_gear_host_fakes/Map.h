// The map questions the resist-gear host asks: is this a raid (where the swap arms), and which creatures are in the
// world on it (the release reads the alive listed bosses of the map). The store is the core's spawn-id keyed one, so a
// caller walks it the same way it walks the real map.
#pragma once

#include "Creature.h"
#include "ObjectGuid.h"

#include <unordered_map>

class Map
{
public:
    explicit Map(bool raid) : _raid(raid) {}
    bool IsRaid() const { return _raid; }

    using CreatureBySpawnIdContainer = std::unordered_multimap<uint64, Creature*>;

    CreatureBySpawnIdContainer& GetCreatureBySpawnIdStore() { return _creatures; }
    CreatureBySpawnIdContainer const& GetCreatureBySpawnIdStore() const { return _creatures; }

    Creature* GetCreature(ObjectGuid const& guid) const
    {
        for (auto const& entry : _creatures)
            if (entry.second->GetGUID() == guid)
                return entry.second;
        return nullptr;
    }

    // The check's own helper: a creature enters the world (a spawn id, as the core keys it).
    void AddCreature(uint64 spawnId, Creature* creature) { _creatures.emplace(spawnId, creature); }

    // The check's between-scenario reset.
    void ClearCreatures() { _creatures.clear(); }

private:
    bool _raid = false;
    CreatureBySpawnIdContainer _creatures;
};
