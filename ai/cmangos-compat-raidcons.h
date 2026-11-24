// Turtle side of the both-core helpers for the raid consumables (issue #22 round 2). ForeverCore side:
// forever/src/compat/TbCompat_RaidCons.h (the host module host/TbRaidConsumables.cpp).
//
// The feature needs that host module, which the Turtle core does not build, so every helper is the inert answer here: no
// mode, no bag item, no free buff. The Turtle core's own consumable handling (the brain's UseConsumableAction and the class
// kits) is untouched by this feature on either core.
//
// RaidConsRowCompat mirrors one row of forever/data/raid/consumables.csv (the generated table's cells), so both cores see
// the same argument type.
#pragma once

#include "Define.h"

class Player;

struct RaidConsRowCompat
{
    char const* role;
    char const* category;
    uint32 item;
    uint32 spell;
    uint32 aura;
    uint32 minLevel;
    char const* note;
};

inline int RaidConsModeForCompat(Player*)
{
    return 0;
}

inline uint32 RaidConsBagItemForCompat(Player*, int)
{
    return 0;
}

inline bool RaidConsApplyFreeCompat(Player*, RaidConsRowCompat const&)
{
    return false;
}
