// Instances the test kit moved into a bot's bags itself: `.tb unequip` puts a worn piece there, and a `.tb equip` swap leaves the
// piece it displaced there. Both readers take the same set: the item-push poll must not announce those instances as fresh pickups,
// and the periodic equipment audit must not take them back (either would put a piece the caller just moved straight on again).
//
// World thread only, like every host memo. An entry lives while the instance stays in the bags: the poll prunes the set against the
// bag it reads each tick, so an explicit `.tb equip` or a removal ends it. Only ObjectGuid is needed here, so the AI side (the audit)
// can include this without the loot headers.
#pragma once

#include <iterator>
#include <map>
#include <set>

#include "ObjectGuid.h"

namespace tbhost
{
namespace hostmoved
{
inline std::map<ObjectGuid, std::set<ObjectGuid>>& Moved()
{
    static std::map<ObjectGuid, std::set<ObjectGuid>> moved;
    return moved;
}

inline void Note(ObjectGuid const& botGuid, ObjectGuid const& item)
{
    if (botGuid.IsEmpty() || item.IsEmpty())
        return;
    Moved()[botGuid].insert(item);
}

inline bool Is(ObjectGuid const& botGuid, ObjectGuid const& item)
{
    if (botGuid.IsEmpty() || item.IsEmpty())
        return false;
    auto it = Moved().find(botGuid);
    return it != Moved().end() && it->second.count(item) != 0;
}

// Drops the entries that are no longer in the bags (the poll calls this with the live bag set it just read).
inline void Prune(ObjectGuid const& botGuid, std::set<ObjectGuid> const& live)
{
    auto it = Moved().find(botGuid);
    if (it == Moved().end())
        return;
    for (auto entry = it->second.begin(); entry != it->second.end();)
        entry = live.count(*entry) ? std::next(entry) : it->second.erase(entry);
    if (it->second.empty())
        Moved().erase(it);
}
}
}
