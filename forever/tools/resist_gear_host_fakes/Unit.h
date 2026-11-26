#pragma once

#include "Define.h"

class SpellInfo;
struct SpellEffectInfo;
class WorldObject {};

class Unit : public WorldObject
{
public:
    uint64 GetMechanicImmunityMask() const { return 0; }
    bool IsImmunedToSpellEffect(SpellInfo const*, SpellEffectInfo const&, WorldObject const*) const { return false; }
    bool IsImmunedToSpell(SpellInfo const*, uint32, WorldObject const*) const { return false; }
    bool IsImmunedToDamage(WorldObject const*, SpellInfo const*) const { return false; }
};
