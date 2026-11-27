// `.tb enter` through a server-side area trigger, without the core (forever/src/host/TbEnterPure.h).
//   g++ -std=c++17 -Wall -Wextra -Iforever/src -I. forever/tools/test_enter_pure.cpp -o /tmp/t && timeout 30 /tmp/t
//
// The spawn id, the action type and the world_safe_locs row are the core's own load-time data (areatrigger,
// areatrigger_template_actions, world_safe_locs). The rows used here are the ones the core ships: Ruins of Lordaeron's
// entrance is spawn 5, action 2, world_safe_locs 1104100 on map 2999, and spawn 6 is the exit back to map 0.
#include "host/TbEnterPure.h"

#include <cstdio>
#include <string_view>
#include <unordered_map>
#include <vector>

using namespace TortoiseBots::enterpure;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); ++failures; } } while (0)

int main()
{
    // 1. Ruins of Lordaeron has no client trigger: the way in is server-at spawn 5, whose teleport action names
    //    world_safe_locs 1104100 on map 2999. Spawn 6 is the exit, from map 2999 back to map 0, and must not be
    //    taken for the entrance.
    {
        std::vector<AtCandidate> const candidates = {
            { 6, kTeleportAction, 1104101, 0 },
            { 5, kTeleportAction, 1104100, 2999 },
        };
        AtCandidate const picked = PickServerAtEntry(candidates, 2999);
        CHECK(picked.spawnId == 5);
        CHECK(picked.safeLocId == 1104100);
        CHECK(picked.safeLocMap == 2999);
    }
    // 2. An action that is not a teleport is ignored: cast (0), aura (1) and tavern (3) never open an entrance.
    {
        std::vector<AtCandidate> const candidates = {
            { 3, 0, 1104100, 2999 },
            { 4, 1, 1104100, 2999 },
            { 5, 3, 1104100, 2999 },
        };
        CHECK(PickServerAtEntry(candidates, 2999).spawnId == 0);
        CHECK(PickServerAtEntry(candidates, 2999).safeLocId == 0);
    }
    // 2b. A non-teleport action next to a teleport one does not hide the teleport.
    {
        std::vector<AtCandidate> const candidates = {
            { 4, 1, 1104100, 2999 },
            { 5, kTeleportAction, 1104100, 2999 },
        };
        CHECK(PickServerAtEntry(candidates, 2999).spawnId == 5);
    }
    // 3. Two candidates that both lead onto the map give the smallest spawn id, whatever their order.
    {
        std::vector<AtCandidate> const candidates = {
            { 9, kTeleportAction, 1104100, 2999 },
            { 5, kTeleportAction, 1104100, 2999 },
            { 7, kTeleportAction, 1104100, 2999 },
        };
        CHECK(PickServerAtEntry(candidates, 2999).spawnId == 5);
        std::vector<AtCandidate> const reversed = { candidates[2], candidates[1], candidates[0] };
        CHECK(PickServerAtEntry(reversed, 2999).spawnId == 5);
    }
    // 4. A teleport onto another map is not the entrance to this one, and is the entrance to its own map.
    {
        std::vector<AtCandidate> const candidates = { { 5, kTeleportAction, 1104101, 0 } };
        CHECK(PickServerAtEntry(candidates, 2999).spawnId == 0);
        CHECK(PickServerAtEntry(candidates, 0).spawnId == 5);
    }
    // 5. An unset spawn id is not an entrance, even when it is the only teleport onto the map.
    {
        std::vector<AtCandidate> const candidates = { { 0, kTeleportAction, 1104100, 2999 } };
        CHECK(PickServerAtEntry(candidates, 2999).spawnId == 0);
    }
    // 6. No candidates at all (an instance with neither kind of entrance).
    {
        CHECK(PickServerAtEntry({}, 2999).spawnId == 0);
        CHECK(PickServerAtEntry({}, 2999).safeLocId == 0);
    }

    // ---- the destination index: one pass, one entry per map ----
    // 7. The index answers every destination map without a second scan, and holds one row per map: 2999 and 3065 are
    //    different entrances, the exit (map 0) is a third. The lookup of an absent map says so.
    {
        std::vector<AtCandidate> const candidates = {
            { 6, kTeleportAction, 1104101, 0 },
            { 5, kTeleportAction, 1104100, 2999 },
            { 12, kTeleportAction, 1104122, 3065 },
            { 7, kTeleportAction, 1104103, 2999 },   // another entrance to the same map: the smallest spawn id wins
        };
        std::unordered_map<uint32_t, AtCandidate> const index = BuildServerAtIndex(candidates);
        CHECK(index.size() == 3);
        AtCandidate const* const ruins = IndexedServerAtEntry(index, 2999);
        CHECK(ruins && ruins->spawnId == 5);
        CHECK(ruins && ruins->safeLocId == 1104100);
        AtCandidate const* const thanes = IndexedServerAtEntry(index, 3065);
        CHECK(thanes && thanes->spawnId == 12);
        AtCandidate const* const back = IndexedServerAtEntry(index, 0);
        CHECK(back && back->spawnId == 6);
        CHECK(IndexedServerAtEntry(index, 1234) == nullptr);
    }
    // 8. The index drops what is not an entrance: a non-teleport action and an unset spawn id leave no row at all.
    {
        std::vector<AtCandidate> const candidates = {
            { 3, 0, 1104100, 2999 },
            { 0, kTeleportAction, 1104100, 3065 },
        };
        CHECK(BuildServerAtIndex(candidates).empty());
    }
    // 9. The index takes the smallest spawn id whichever order the store visits the spawns in (ForEachAreaTriggerSpawn
    //    is unordered).
    {
        std::vector<AtCandidate> const ascending = {
            { 5, kTeleportAction, 1104100, 2999 },
            { 7, kTeleportAction, 1104103, 2999 },
            { 9, kTeleportAction, 1104104, 2999 },
        };
        std::vector<AtCandidate> const descending = { ascending[2], ascending[1], ascending[0] };
        CHECK(IndexedServerAtEntry(BuildServerAtIndex(ascending), 2999)->spawnId == 5);
        CHECK(IndexedServerAtEntry(BuildServerAtIndex(descending), 2999)->spawnId == 5);
        CHECK(IndexedServerAtEntry(BuildServerAtIndex(descending), 2999)->safeLocId == 1104100);
    }

    // ---- the trigger gate: the core's own filters for a STATIC spawn (AreaTrigger::UpdateTargetList) ----
    AtGate const plain;
    AtUnit const alive;
    // 10. An ordinary static spawn that meets its conditions acts on a living, interactible bot.
    CHECK(StaticSpawnRefusal(plain, alive, true).empty());
    // 11. A template that fires only for its caster (or its caster's party) never fires for a static spawn: it has
    //     neither a caster guid nor a caster, so the entrance must refuse the bot rather than teleport it.
    {
        AtGate casterOnly;
        casterOnly.onlyTriggeredByCaster = true;
        CHECK(StaticSpawnRefusal(casterOnly, alive, true) == "caster-only");
        AtGate partyOnly;
        partyOnly.creatorsPartyOnly = true;
        CHECK(StaticSpawnRefusal(partyOnly, alive, true) == "party-only");
    }
    // 12. Death state: a ghost needs AllowWhileGhost, a corpse AllowWhileDead; a dead bot that is neither is refused.
    {
        AtUnit const ghost{ false, true, false, false };
        AtUnit const corpse{ false, false, true, false };
        AtUnit const dead{ false, false, false, false };
        CHECK(StaticSpawnRefusal(plain, ghost, true) == "dead");
        CHECK(StaticSpawnRefusal(plain, corpse, true) == "dead");
        CHECK(StaticSpawnRefusal(plain, dead, true) == "dead");
        AtGate ghostOk;
        ghostOk.allowWhileGhost = true;
        CHECK(StaticSpawnRefusal(ghostOk, ghost, true).empty());
        AtGate deadOk;
        deadOk.allowWhileDead = true;
        CHECK(StaticSpawnRefusal(deadOk, corpse, true).empty());
    }
    // 13. An uninteractible character is filtered out unless the template allows it.
    {
        AtUnit const frozen{ true, false, false, true };
        CHECK(StaticSpawnRefusal(plain, frozen, true) == "interactible");
        AtGate frozenOk;
        frozenOk.canAffectUninteractible = true;
        CHECK(StaticSpawnRefusal(frozenOk, frozen, true).empty());
    }
    // 14. The trigger's `areatrigger` conditions are the last gate: a bot they refuse is not teleported in. A template
    //     flag still wins (the core filters the target out before it reads the conditions).
    {
        CHECK(StaticSpawnRefusal(plain, alive, false) == "condition");
        AtGate casterOnly;
        casterOnly.onlyTriggeredByCaster = true;
        CHECK(StaticSpawnRefusal(casterOnly, alive, false) == "caster-only");
    }

    if (failures)
    {
        std::printf("%d check(s) FAILED\n", failures);
        return 1;
    }
    std::printf("all enter-pure checks passed\n");
    return 0;
}
