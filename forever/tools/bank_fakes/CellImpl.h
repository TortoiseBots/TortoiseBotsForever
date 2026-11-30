#pragma once
#include "GridNotifiers.h"

// Cell::VisitGridObjects: the creature grid offers every registered creature; the searcher's range check filters.
class Cell
{
public:
    template <class Visitor>
    static void VisitGridObjects(WorldObject const*, Visitor& visitor, float)
    {
        for (Creature* creature : BankTestCreatures())
            visitor.Visit(creature);
    }
};
