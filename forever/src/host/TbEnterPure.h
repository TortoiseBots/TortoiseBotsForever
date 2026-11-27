// `.tb enter` through a server-side area trigger: the pick and the gate, without the core (forever/tools/test_enter_pure.cpp).
//
// Ruins of Lordaeron (2999) and Hall of Thanes (3065) have no areatrigger_teleport row: the way in is an `areatrigger`
// spawn whose template action teleports the player to a `world_safe_locs` row on the instance map. The host reads every
// spawn's actions from AreaTriggerDataStore once at load, indexes the destination maps here, and asks the gate below
// whether the spawn's template would act on a bot before it is teleported in.
#pragma once

#include <cstdint>
#include <string_view>
#include <unordered_map>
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

// The destination-map index: one pass over every candidate, and per map the smallest spawn id that teleports onto it.
// An action that is not a teleport, or an unset spawn id, is not an entrance.
inline std::unordered_map<uint32_t, AtCandidate> BuildServerAtIndex(std::vector<AtCandidate> const& candidates)
{
    std::unordered_map<uint32_t, AtCandidate> index;
    for (AtCandidate const& candidate : candidates)
    {
        if (candidate.spawnId == 0 || candidate.actionType != kTeleportAction)
            continue;
        auto const inserted = index.emplace(candidate.safeLocMap, candidate);
        if (!inserted.second && candidate.spawnId < inserted.first->second.spawnId)
            inserted.first->second = candidate;
    }
    return index;
}

// The entrance a request for `map` resolves to in the index; nullptr = the map has none.
inline AtCandidate const* IndexedServerAtEntry(std::unordered_map<uint32_t, AtCandidate> const& index, uint32_t map)
{
    auto const itr = index.find(map);
    return itr == index.end() ? nullptr : &itr->second;
}

// The same pick from a candidate list, for the pure test and a one-off question. spawnId 0 = none.
inline AtCandidate PickServerAtEntry(std::vector<AtCandidate> const& candidates, uint32_t map)
{
    std::unordered_map<uint32_t, AtCandidate> const index = BuildServerAtIndex(candidates);
    AtCandidate const* const found = IndexedServerAtEntry(index, map);
    return found ? *found : AtCandidate{};
}

// The template's action-set flags that gate a STATIC spawn: the core's UpdateTargetList filters (AreaTrigger.cpp:700-755).
struct AtGate
{
    bool onlyTriggeredByCaster = false;
    bool creatorsPartyOnly = false;
    bool allowWhileGhost = false;
    bool allowWhileDead = false;
    bool canAffectUninteractible = false;
};

// What the entering character is, for the same filters.
struct AtUnit
{
    bool alive = true;
    bool ghost = false;          // DEAD: a ghost waiting to be resurrected
    bool corpse = false;         // CORPSE
    bool uninteractible = false;
};

// Why a static spawn does not act on `unit` ("" = it does). `meetsConditions` is the spawn template's `areatrigger`
// condition set, which the host asks of the core's ConditionMgr.
inline std::string_view StaticSpawnRefusal(AtGate const& gate, AtUnit const& unit, bool meetsConditions)
{
    // A static spawn has no caster guid and no caster to match: a template that fires only for one fires for nobody.
    if (gate.onlyTriggeredByCaster)
        return "caster-only";
    if (gate.creatorsPartyOnly)
        return "party-only";
    if (unit.ghost && !gate.allowWhileGhost)
        return "dead";
    if (unit.corpse && !gate.allowWhileDead)
        return "dead";
    if (!unit.alive && !unit.ghost && !unit.corpse)
        return "dead";
    if (unit.uninteractible && !gate.canAffectUninteractible)
        return "interactible";
    if (!meetsConditions)
        return "condition";
    return {};
}
} // namespace TortoiseBots::enterpure
