// Standalone policy check for the one-shot login scatter of a fresh pool bot (runtime/PoolSpawnPolicy.h) and the level
// window it picks a destination in (ai/playerbot/policy/rpg/ZoneMigratePolicy.h).
// Build: g++ -std=c++17 -Wall -Wextra -I. tools/test_pool_scatter_policy.cpp -o /tmp/t
#include "../runtime/PoolSpawnPolicy.h"
#include "../ai/playerbot/policy/rpg/ZoneMigratePolicy.h"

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

// A fresh level-40 pool spawn in the world, alive, headless and free: the one case that scatters. Each test below turns
// exactly one fact off.
struct Facts
{
    bool freshSpawn = true;
    bool headless = true;
    bool pool = true;
    bool master = false;
    bool lineageAlt = false;
    bool grouped = false;
    bool pinned = false;
    bool alive = true;
    bool inWorld = true;
    bool beingTeleported = false;
    bool enabled = true;
    std::uint32_t level = 40;
};

static bool Scatter(Facts const& f = Facts())
{
    return ScatterFreshPoolBotAllowed(f.freshSpawn, f.headless, f.pool, f.master, f.lineageAlt, f.grouped,
        f.pinned, f.alive, f.inWorld, f.beingTeleported, f.enabled, f.level);
}

int main()
{
    // The eligible spawn scatters.
    CHECK(Scatter());

    // Once only, and only a headless pool bot: a non-pool, a client session, a hired/owned bot with a master and a
    // lineage alt stay.
    { Facts f; f.freshSpawn = false; CHECK(!Scatter(f)); }
    { Facts f; f.headless = false; CHECK(!Scatter(f)); }
    { Facts f; f.pool = false; CHECK(!Scatter(f)); }
    { Facts f; f.master = true; CHECK(!Scatter(f)); }
    { Facts f; f.lineageAlt = true; CHECK(!Scatter(f)); }

    // Ungrouped, unpinned, alive, in world, not mid-teleport, switch on.
    { Facts f; f.grouped = true; CHECK(!Scatter(f)); }
    { Facts f; f.pinned = true; CHECK(!Scatter(f)); }
    { Facts f; f.alive = false; CHECK(!Scatter(f)); }
    { Facts f; f.inWorld = false; CHECK(!Scatter(f)); }
    { Facts f; f.beingTeleported = true; CHECK(!Scatter(f)); }
    { Facts f; f.enabled = false; CHECK(!Scatter(f)); }

    // Level 10 is the floor; 9 and below keep the racial start.
    { Facts f; f.level = 0; CHECK(!Scatter(f)); }
    { Facts f; f.level = 9; CHECK(!Scatter(f)); }
    { Facts f; f.level = 10; CHECK(Scatter(f)); }
    { Facts f; f.level = 60; CHECK(Scatter(f)); }

    // The level window: +-5, capitals refused, clamped to 1..60.
    CHECK(ai::LevelFittingTeleportAllowsZone(35, 40, false));
    CHECK(ai::LevelFittingTeleportAllowsZone(40, 40, false));
    CHECK(ai::LevelFittingTeleportAllowsZone(45, 40, false));
    CHECK(!ai::LevelFittingTeleportAllowsZone(34, 40, false));
    CHECK(!ai::LevelFittingTeleportAllowsZone(46, 40, false));
    CHECK(!ai::LevelFittingTeleportAllowsZone(40, 40, true));
    CHECK(ai::LevelFittingTeleportAllowsZone(1, 5, false));
    CHECK(ai::LevelFittingTeleportAllowsZone(6, 1, false));
    CHECK(!ai::LevelFittingTeleportAllowsZone(7, 1, false));
    CHECK(ai::LevelFittingTeleportAllowsZone(55, 60, false));
    CHECK(ai::LevelFittingTeleportAllowsZone(60, 60, false));
    CHECK(!ai::LevelFittingTeleportAllowsZone(54, 60, false));

    // The no-levelling veto (Moonglade) is independent of the level window.
    CHECK(ai::IsNoLevellingZone(493));
    CHECK(!ai::IsNoLevellingZone(0));
    CHECK(!ai::IsNoLevellingZone(12));

    std::printf("PASS: test_pool_scatter_policy (%d checks, 0 failed)\n", checks);
    return 0;
}
