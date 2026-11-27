// `.tb enter` through a server-side area trigger: the pick, without the core (forever/tools/test_enter_pure.cpp).
//
// Ruins of Lordaeron (2999) and Hall of Thanes (3065) have no areatrigger_teleport row: the way in is an `areatrigger`
// spawn whose template action teleports the player to a `world_safe_locs` row on the instance map. The host reads every
// spawn's actions from AreaTriggerDataStore and this picks the entrance.
#pragma once

#include <cstdint>
#include <vector>

namespace TortoiseBots::enterpure
{
// areatrigger_template_actions.ActionType of a teleport (the core's AREATRIGGER_ACTION_TELEPORT, AreaTriggerTemplate.h:41).
inline constexpr uint32_t kTeleportAction = 2;

// One action of one spawn's template: the spawn id (areatrigger.SpawnId), the action, and the world_safe_locs row it names.
struct AtCandidate
{
    uint32_t spawnId = 0;
    uint32_t actionType = 0;
    uint32_t safeLocId = 0;
    uint32_t safeLocMap = 0;
};

// The entrance to `map` a server-side trigger holds: the smallest spawn id whose action is a teleport onto that map.
// An action that is not a teleport, or that lands on another map, is not an entrance. spawnId 0 = none.
inline AtCandidate PickServerAtEntry(std::vector<AtCandidate> const& candidates, uint32_t map)
{
    AtCandidate best;
    for (AtCandidate const& candidate : candidates)
    {
        if (candidate.spawnId == 0 || candidate.actionType != kTeleportAction || candidate.safeLocMap != map)
            continue;
        if (best.spawnId == 0 || candidate.spawnId < best.spawnId)
            best = candidate;
    }
    return best;
}
} // namespace TortoiseBots::enterpure
