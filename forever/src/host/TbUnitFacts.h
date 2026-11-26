// Facts about units the actions ask the core for: how far apart two objects are (with the size factor the old code chose),
// a creature template's school immunity mask, whether a player is a hidden GM, and the threat a unit has from its attackers.
#pragma once

#include <algorithm>

#include "Combat/ThreatManager.h"
#include "Creature.h"
#include "Player.h"
#include "SpellMgr.h"
#include "Unit.h"
#include "WorldObject.h"

namespace tbhost
{

// T Object.h SizeFactor picks what is taken off the centre distance: nothing, both bounding radii, both combat reaches, or
// the reaches with the 1.5 yd melee floor.
inline float Distance(WorldObject const* self, WorldObject const* obj, SizeFactor sizeFactor)
{
    float const centre = self->GetExactDist(obj);
    float size = 0.0f;
    switch (sizeFactor)
    {
        case SizeFactor::BoundingRadius:
            if (Unit const* a = self->ToUnit())
                size = a->GetBoundingRadius();
            if (Unit const* b = obj->ToUnit())
                size += b->GetBoundingRadius();
            break;
        case SizeFactor::CombatReach:
            size = self->GetCombatReach() + obj->GetCombatReach();
            break;
        case SizeFactor::CombatReachWithMelee:
            size = std::max(1.5f, self->GetCombatReach()) + std::max(1.5f, obj->GetCombatReach());
            break;
        default:
            break;
    }
    float const distance = centre - size;
    return distance > 0.0f ? distance : 0.0f;
}

// The schools a creature template is immune to, as a spell school mask.
inline uint32 CreatureSchoolImmuneMask(CreatureTemplate const* info)
{
    CreatureImmunities const* const immunities = info ? SpellMgr::GetCreatureImmunities(info->CreatureImmunitiesId) : nullptr;
    uint32 mask = 0;
    if (immunities)
        for (std::size_t school = 0; school < immunities->School.size() && school < 32; ++school)
            if (immunities->School[school])
                mask |= 1u << school;
    return mask;
}

inline bool PlayerIsHiddenGm(Player* player)
{
    return !player->isGMVisible();
}

// Visits the attacker and threat of every unit threatening `me`; the visitor returns true to stop. False when nothing
// threatens it.
template <class Fn>
inline bool ForEachThreatener(Unit* me, Fn&& fn)
{
    ThreatManager const& threat = me->GetThreatManager();
    if (!threat.IsThreateningAnyone(true))
        return false;
    for (auto const& entry : threat.GetThreatenedByMeList())
    {
        Unit* attacker = entry.second->GetOwner();
        if (attacker && fn(attacker, entry.second->GetThreat()))
            break;
    }
    return true;
}

}
