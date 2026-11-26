// The live ground hazards of a map (TbAreaTriggers.h): the area-trigger rings and a dynamic object's persistent aura.
//
// Every function is a read on the world thread: the ring scans visit the loaded grid containers around the object or the
// point and never load a grid for a point.
#include "AreaTrigger.h"
#include "Cell.h"
#include "CellImpl.h"
#include "DynamicObject.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Map.h"
#include "PhasingHandler.h"
#include "Player.h"
#include "SpellInfo.h"
#include "host/TbAreaTriggers.h"

#include <list>

namespace
{
using TortoiseBots::hazards::LiveAreaTrigger;

void FillAreaTriggerInfo(AreaTrigger* at, LiveAreaTrigger& info)
{
    info.x = at->GetPositionX();
    info.y = at->GetPositionY();
    info.z = at->GetPositionZ();
    info.radius = at->GetMaxSearchRadius();
    info.spellId = at->GetSpellId();
    info.guid = at->GetGUID();
    info.casterGuid = at->GetCasterGuid();
    info.caster = at->GetCaster();
}

// Live area triggers within `range` of a unit. WorldObjectListSearcher calls the check for every container type, so it
// takes a WorldObject* and filters by type id.
class AreaTriggersInRangeCheck
{
public:
    AreaTriggersInRangeCheck(WorldObject const* obj, float range) : i_obj(obj), i_range(range) {}
    WorldObject const& GetFocusObject() const { return *i_obj; }
    bool operator()(WorldObject* u)
    {
        return u && u->GetTypeId() == TYPEID_AREATRIGGER && u->IsInWorld() && i_obj->IsWithinDistInMap(u, i_range);
    }

private:
    WorldObject const* i_obj;
    float i_range;
};

// Live area triggers within `range` of a map point.
class AreaTriggersNearPointCheck
{
public:
    AreaTriggersNearPointCheck(uint32 mapId, float x, float y, float z, float range)
        : mapId(mapId), x(x), y(y), z(z), range(range) {}
    bool operator()(WorldObject* u)
    {
        if (!u || u->GetTypeId() != TYPEID_AREATRIGGER || u->GetMapId() != mapId || !u->IsInWorld())
            return false;
        float const dx = u->GetPositionX() - x;
        float const dy = u->GetPositionY() - y;
        float const dz = u->GetPositionZ() - z;
        return dx * dx + dy * dy + dz * dz <= range * range;
    }

private:
    uint32 mapId;
    float x, y, z, range;
};
}

namespace TortoiseBots
{
namespace hazards
{
void CollectAreaTriggers(WorldObject const* center, float range, std::vector<LiveAreaTrigger>& out)
{
    out.clear();
    if (!center)
        return;
    AreaTriggersInRangeCheck check(center, range);
    std::list<WorldObject*> targets;
    Trinity::WorldObjectListSearcher<AreaTriggersInRangeCheck> searcher(center, targets, check);
    Cell::VisitGridObjects(center, searcher, range);
    for (WorldObject* wo : targets)
    {
        LiveAreaTrigger info;
        FillAreaTriggerInfo(static_cast<AreaTrigger*>(wo), info);
        out.push_back(info);
    }
}

bool AreaTriggerInfo(Player* bot, ObjectGuid guid, LiveAreaTrigger& info)
{
    if (!bot || guid.IsEmpty())
        return false;
    Map* map = bot->GetMap();
    if (!map)
        return false;
    AreaTrigger* at = map->GetAreaTrigger(guid);
    if (!at || !at->IsInWorld())
        return false;
    FillAreaTriggerInfo(at, info);
    return true;
}

void CollectAreaTriggersAt(float x, float y, float z, Map* map, float range, std::vector<LiveAreaTrigger>& out)
{
    out.clear();
    if (!map)
        return;
    std::list<WorldObject*> targets;
    AreaTriggersNearPointCheck check(map->GetId(), x, y, z, range);
    Trinity::WorldObjectListSearcher<AreaTriggersNearPointCheck> searcher(PhasingHandler::GetEmptyPhaseShift(), targets, check);
    Cell::VisitGridObjects(x, y, map, searcher, range);
    for (WorldObject* wo : targets)
    {
        LiveAreaTrigger info;
        FillAreaTriggerInfo(static_cast<AreaTrigger*>(wo), info);
        out.push_back(info);
    }
}

SpellEffIndex DynamicObjectEffectIndex(DynamicObject const* dyn)
{
    if (SpellInfo const* info = dyn->GetSpellInfo())
        for (SpellEffectInfo const& effect : info->GetEffects())
            if (effect.Effect == SPELL_EFFECT_PERSISTENT_AREA_AURA)
                return SpellEffIndex(effect.EffectIndex);
    return SpellEffIndex(0);
}
}
}
