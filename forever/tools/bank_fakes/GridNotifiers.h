#pragma once
#include "Creature.h"
#include "Object.h"

#include <list>
#include <vector>

// The core's grid visit and searcher, narrowed to what the bank word uses. The registered creatures stand for the
// creature grid around the player: VisitGridObjects offers them all and AnyUnitInObjectRangeCheck does the range test,
// exactly the split the core keeps (the visit is a cell-area superset, the check is the range).
inline std::vector<Creature*>& BankTestCreatures()
{
    static std::vector<Creature*> creatures;
    return creatures;
}

namespace Trinity
{

class AnyUnitInObjectRangeCheck
{
public:
    AnyUnitInObjectRangeCheck(WorldObject const* obj, float range, bool check3D = true, bool reqAlive = true)
        : _obj(obj), _range(range), _check3D(check3D), _reqAlive(reqAlive) {}

    bool operator()(Creature* creature) const
    {
        if (!creature)
            return false;
        if (_reqAlive && !creature->IsAlive())
            return false;
        return _obj->IsWithinDist(creature, _range, _check3D);
    }

private:
    WorldObject const* _obj;
    float _range;
    bool _check3D;
    bool _reqAlive;
};

template <class Check>
class CreatureListSearcher
{
public:
    CreatureListSearcher(WorldObject const*, std::list<Creature*>& objects, Check& check)
        : _objects(objects), _check(check) {}

    void Visit(Creature* creature)
    {
        if (_check(creature))
            _objects.push_back(creature);
    }

private:
    std::list<Creature*>& _objects;
    Check& _check;
};

} // namespace Trinity
