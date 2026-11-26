// The creature rank scale the engine's target picks sort by (strategy/values/GrindTargetValue.cpp,
// AttackerCountValues.cpp, RaidTargetValues.cpp).
//
// The numbers are the vanilla rank order: normal, elite, rare elite, world boss, rare. ForeverCore keeps the rank as a
// classification plus the world-boss difficulty flag, so RankOf maps both onto the same scale.
#pragma once

#include "Creature.h"
#include "Define.h"
#include "SharedDefines.h"

namespace TortoiseBots
{
namespace creature
{
enum Rank : uint32
{
    RankNormal    = 0,
    RankElite     = 1,
    RankRareElite = 2,
    RankWorldBoss = 3,
    RankRare      = 4,
};

inline uint32 RankOf(Creature const* creature)
{
    if (creature->isWorldBoss())
        return RankWorldBoss;
    switch (creature->GetCreatureClassification())
    {
        case CreatureClassifications::Elite:     return RankElite;
        case CreatureClassifications::RareElite: return RankRareElite;
        case CreatureClassifications::Rare:      return RankRare;
        default:                                 return RankNormal;
    }
}
}
}
