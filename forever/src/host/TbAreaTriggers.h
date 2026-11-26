// The live hazard a WorldObject can stand in: a ground ring (a CREATE_AREATRIGGER effect, e.g. Flamestrike 8422) and the
// persistent ground aura of a dynamic object.
//
// A ring answers its centre, its live bounds radius (scale included), its spell and its caster; a dynamic object answers
// the effect index of its persistent-area aura. Both are reads over the map's loaded grid; the search around a point never
// loads a grid.
#pragma once

#include "Define.h"
#include "ObjectGuid.h"
#include "SharedDefines.h"

#include <vector>

class DynamicObject;
class Map;
class Player;
class Unit;
class WorldObject;

namespace TortoiseBots
{
namespace hazards
{
struct LiveAreaTrigger
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float radius = 0.0f;
    uint32 spellId = 0;
    ObjectGuid guid;
    ObjectGuid casterGuid;
    Unit* caster = nullptr;
};

// Every live area trigger within `range` of `center` (grid containers only).
void CollectAreaTriggers(WorldObject const* center, float range, std::vector<LiveAreaTrigger>& out);

// The live data of one trigger by guid on the bot's map; false when it is gone.
bool AreaTriggerInfo(Player* bot, ObjectGuid guid, LiveAreaTrigger& info);

// The same scan around a map point.
void CollectAreaTriggersAt(float x, float y, float z, Map* map, float range, std::vector<LiveAreaTrigger>& out);

// The effect index of a dynamic object's persistent-area aura, 0 when its spell has none.
SpellEffIndex DynamicObjectEffectIndex(DynamicObject const* dyn);
}
}
