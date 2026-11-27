// `.tb enter` through a server-side area trigger, without the core (forever/src/host/TbEnterPure.h).
//   g++ -std=c++17 -Wall -Wextra -Iforever/src -I. forever/tools/test_enter_pure.cpp -o /tmp/t && timeout 30 /tmp/t
//
// The spawn id, the action type and the world_safe_locs row are the core's own load-time data (areatrigger,
// areatrigger_template_actions, world_safe_locs). The rows used here are the ones the core ships: Ruins of Lordaeron's
// entrance is spawn 5, action 2, world_safe_locs 1104100 on map 2999, and spawn 6 is the exit back to map 0.
#include "host/TbEnterPure.h"

#include <cstdio>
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

    if (failures)
    {
        std::printf("%d check(s) FAILED\n", failures);
        return 1;
    }
    std::printf("all enter-pure checks passed\n");
    return 0;
}
