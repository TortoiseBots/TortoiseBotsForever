// `.tb enter` through a server-side area trigger: the pick, the gate and the follower rule, without the core
// (forever/tools/test_enter_pure.cpp).
//
// Ruins of Lordaeron (2999) and Hall of Thanes (3065) have no areatrigger_teleport row: the way in is an `areatrigger`
// spawn whose template action teleports the player to a `world_safe_locs` row on the instance map. The host reads every
// spawn's actions from AreaTriggerDataStore once at load, indexes the destination maps here, and asks the gate below
// whether the spawn's template would act on a bot (and whether the bot stands where that spawn would find it) before it
// is teleported in. A party enters on its leader: the rule for waiting followers is here too.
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

// The entrance a request for `map` resolves to in the index; nullptr = the map has none. Read it again right before a
// queued entry teleports: an areatrigger reload rebuilds the index, so this is the route as the server stands now.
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

// Where a bot stands against the entrance spawn it is about to use. The core's static spawn searches the players around
// itself, on its own map and in its own phase shift (AreaTrigger::SearchUnits, AreaTrigger.cpp:764-768: PlayerListSearcher
// over Cell::VisitWorldObjects, filtered by InSamePhase, GridNotifiers.h:415), inside the shape's search radius. A bot
// ordered from another map, from another phase, or yards away is a teleport the entrance would never have done.
struct AtSource
{
    uint32_t spawnMap = 0;
    uint32_t botMap = 0;
    bool samePhase = true;
    float distance = 0.0f;       // the bot to the spawn's own point
    float searchRadius = 0.0f;   // the spawn shape's maximum search radius
};

// Why the bot cannot use the spawn where it stands ("" = it can).
inline std::string_view SourceSpawnRefusal(AtSource const& source)
{
    if (source.spawnMap != source.botMap)
        return "other-map";
    if (!source.samePhase)
        return "phase";
    if (source.distance > source.searchRadius)
        return "out-of-range";
    return {};
}

// What the entry job (TbBotMgr::UpdateEntry) knows about a queued follower's leader at one step.
struct AtLeader
{
    bool found = false;          // a player with the leader's guid is in the world
    bool teleporting = false;    // ... and is being teleported
    bool onTargetMap = false;    // ... and stands on the target map
    bool instanceable = false;   // the target map is an instance
    uint32_t leaderInstance = 0; // the instance the leader stands in
    uint32_t coreInstance = 0;   // the instance the core would send the follower to (MapManager::FindInstanceIdForPlayer)
    bool entering = false;       // the leader's own entry job is still running
};

enum class Follow
{
    Ready,            // release the follower
    Wait,             // the leader is still entering: nothing to do yet
    GroupChanged,     // the follower's party is not the one it was ordered with: cancel
    InstanceMismatch, // the core would send the follower to another copy than its leader's: cancel
    LeaderRefused,    // the leader is neither inside nor entering: cancel
};

// The core sends a group member to the instance it selects for the player: a human group member's live instance first, then
// an active instance lock, then the party's recent instance (MapManager.cpp:264-303). The party's recent instance alone is
// not enough - a human member can already stand in another copy - so the follower is released only when that selection is
// the leader's own instance: the same map is not the same copy.
inline Follow FollowState(bool sameGroup, AtLeader const& leader)
{
    if (!sameGroup)
        return Follow::GroupChanged;
    bool const inside = leader.found && !leader.teleporting && leader.onTargetMap;
    if (!inside)
        return leader.entering ? Follow::Wait : Follow::LeaderRefused;
    if (!leader.instanceable)
        return Follow::Ready;
    if (leader.leaderInstance == 0)
        return Follow::LeaderRefused;   // a leader the core has not put in a copy of the map yet
    return leader.leaderInstance == leader.coreInstance ? Follow::Ready : Follow::InstanceMismatch;
}
} // namespace TortoiseBots::enterpure
