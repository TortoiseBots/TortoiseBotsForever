// Standalone policy check for when a pool bot spawns (runtime/PoolSpawnPolicy.h), the start-level range and the
// starting purse.
// Build: g++ -std=c++17 -Wall -Wextra -I. tools/test_pool_spawn_policy.cpp -o /tmp/t
#include "../runtime/PoolSpawnPolicy.h"

#include <cstdio>
#include <cstdlib>

using namespace TortoiseBots;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

int main()
{
    // Only a masterless non-lineage pool bot is a spawn subject; a player is never passed here.
    CHECK(PoolSpawnSubject(true, false));
    CHECK(PoolSpawnSubject(true, false, false));
    CHECK(!PoolSpawnSubject(true, false, true));
    CHECK(!PoolSpawnSubject(true, true));
    CHECK(!PoolSpawnSubject(false, false));
    CHECK(!PoolSpawnSubject(false, true));

    // Seed-once truth table: fresh played time and no spawn row.
    CHECK(NeedsPoolSpawn(0, false));
    CHECK(!NeedsPoolSpawn(0, true));
    CHECK(!NeedsPoolSpawn(1, false));
    CHECK(!NeedsPoolSpawn(1, true));
    CHECK(!NeedsPoolSpawn(3600, false));
    CHECK(!NeedsPoolSpawn(0xffffffffu, false));

    // Full spawn decision: fresh masterless non-lineage pool bot spawns when config is ready, defers when config is not.
    CHECK(DecidePoolSpawn(true, false, false, 0, false, true) == PoolSpawnDecision::Spawn);
    CHECK(DecidePoolSpawn(true, false, false, 0, false, false) == PoolSpawnDecision::DeferConfig);
    CHECK(DecidePoolSpawn(true, false, true, 0, false, true) == PoolSpawnDecision::Skip);
    CHECK(DecidePoolSpawn(true, false, true, 0, false, false) == PoolSpawnDecision::Skip);
    CHECK(DecidePoolSpawn(true, true, false, 0, false, true) == PoolSpawnDecision::Skip);
    CHECK(DecidePoolSpawn(false, false, false, 0, false, true) == PoolSpawnDecision::Skip);
    CHECK(DecidePoolSpawn(true, false, false, 0, true, true) == PoolSpawnDecision::Skip);
    CHECK(DecidePoolSpawn(true, false, false, 1, false, true) == PoolSpawnDecision::Skip);
    CHECK(DecidePoolSpawn(true, false, false, 1, false, false) == PoolSpawnDecision::Skip);

    // Start-level range: 1..60, minimum wins over a lower maximum, a maximum above the cap clamps.
    {
        SpawnLevelRange r = NormalizeSpawnLevelRange(1, 60);
        CHECK(r.minLevel == 1 && r.maxLevel == 60);
        r = NormalizeSpawnLevelRange(5, 60);
        CHECK(r.minLevel == 5 && r.maxLevel == 60);
        r = NormalizeSpawnLevelRange(0, 0);
        CHECK(r.minLevel == 1 && r.maxLevel == 1);
        r = NormalizeSpawnLevelRange(1, 0);
        CHECK(r.minLevel == 1 && r.maxLevel == 1);
        r = NormalizeSpawnLevelRange(50, 10);
        CHECK(r.minLevel == 50 && r.maxLevel == 50);
        r = NormalizeSpawnLevelRange(70, 80);
        CHECK(r.minLevel == 60 && r.maxLevel == 60);
        r = NormalizeSpawnLevelRange(10, 80);
        CHECK(r.minLevel == 10 && r.maxLevel == 60);
    }

    // Starting purse: five gold of headroom per level (at least one), one gold per rolled unit, so 1-300 gold at
    // level 60 and 1-25 at level 5.
    {
        CHECK(StartingPurseRollBound(0) == 1);
        CHECK(StartingPurseRollBound(1) == 5);
        CHECK(StartingPurseRollBound(5) == 25);
        CHECK(StartingPurseRollBound(12) == 60);
        CHECK(StartingPurseRollBound(60) == 300);

        CHECK(StartingPurseCopper(60, 1) == 10000);          // the floor is one gold, never zero
        CHECK(StartingPurseCopper(60, 300) == 3000000);      // 300 gold at the top of the roll
        CHECK(StartingPurseCopper(5, 25) == 250000);         // 25 gold at level 5
        CHECK(StartingPurseCopper(0, 1) == 10000);           // level 0 still rolls one
        CHECK(StartingPurseCopper(10, 0) == 10000);          // a below-range roll clamps to one
        CHECK(StartingPurseCopper(10, 999) == 500000);       // an above-range roll clamps to 50 gold
    }

    // The guard: only an empty purse is seeded, so a re-spawn, re-gear or repair never refills it.
    CHECK(NeedsStartingPurse(0));
    CHECK(!NeedsStartingPurse(1));
    CHECK(!NeedsStartingPurse(10000));
    CHECK(!NeedsStartingPurse(3000000));

    std::printf("PASS: test_pool_spawn_policy (%d checks, 0 failed)\n", checks);
    return 0;
}
