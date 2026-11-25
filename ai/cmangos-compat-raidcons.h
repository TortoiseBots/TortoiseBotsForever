// Turtle side of the both-core helpers for the raid consumables (issue #22 rounds 1-2). ForeverCore side:
// forever/src/compat/TbCompat_RaidCons.h (the host module host/TbRaidConsumables.cpp).
//
// The feature needs that host module, which the Turtle core does not build, so every helper is the inert answer here: no
// mode, no bag item, no free buff. The Turtle core's own consumable handling (the brain's UseConsumableAction and the class
// kits) is untouched by this feature on either core. The category argument is the policy's Category number
// (ai/playerbot/policy/raid/RaidConsumablePolicy.h), the same on both cores.
#pragma once

#include <cstdint>
#include <vector>

#include "playerbot/policy/raid/RaidConsumablePolicy.h"

class Player;

inline int RaidConsModeForCompat(Player*)
{
    return 0;
}

// Mode 1's answer on this core: no item and no target (the feature has no host module here).
inline ai::raidcons::BagUse RaidConsBagUseForCompat(Player*, int)
{
    return {};
}

inline bool RaidConsApplyFreeCompat(Player*, int)
{
    return false;
}

// The categories due on this bot now (issue #22 round 2): none, the Turtle core has no host module, so the brain's trigger
// never fires and its action is never possible there.
inline std::vector<int> RaidConsDueCompat(Player*)
{
    return {};
}
