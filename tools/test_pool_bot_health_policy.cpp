// Standalone policy check for pool bot health (runtime/PoolBotHealthPolicy.h): the experience-stall
// watchdog clock and the fresh-bot gear gate.
// Build: g++ -std=c++17 -Wall -Wextra -I. tools/test_pool_bot_health_policy.cpp -o /tmp/t
#include "../runtime/PoolBotHealthPolicy.h"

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
    // Fresh-bot gate: zero played time and no seeded mark.
    CHECK(NeedsInitialGearSeeding(0, 0));
    CHECK(!NeedsInitialGearSeeding(0, 1));
    CHECK(!NeedsInitialGearSeeding(1, 0));
    CHECK(!NeedsInitialGearSeeding(3600, 0));
    CHECK(!NeedsInitialGearSeeding(3600, 1));
    CHECK(!NeedsInitialGearSeeding(0xffffffffu, 0));

    // First sighting arms the clock at the bot's current progress; nothing accumulates yet.
    PoolStallWatch watch = PoolStallWatchStep({}, 10, 1200, 1000, false);
    CHECK(watch.level == 10 && watch.xp == 1200 && watch.stallMs == 0);

    // No experience and the same level: the pass's time is added.
    watch = PoolStallWatchStep(watch, 10, 1200, 1000, false);
    CHECK(watch.stallMs == 1000);
    watch = PoolStallWatchStep(watch, 10, 1200, 500, false);
    CHECK(watch.stallMs == 1500);

    // Experience, a level, or any busy fact clears it.
    watch = PoolStallWatchStep(watch, 10, 1300, 1000, false);
    CHECK(watch.xp == 1300 && watch.stallMs == 0);
    watch = PoolStallWatchStep(watch, 11, 1300, 1000, false);
    CHECK(watch.level == 11 && watch.stallMs == 0);
    watch = PoolStallWatchStep(watch, 11, 1300, 1000, false);
    CHECK(watch.stallMs == 1000);
    watch = PoolStallWatchStep(watch, 11, 1300, 1000, true);
    CHECK(watch.stallMs == 0);

    // A negative elapsed time (a clock step) never takes time away.
    watch = PoolStallWatchStep(watch, 11, 1300, -5000, false);
    CHECK(watch.stallMs == 0);

    // Due at the threshold, only below the cap and only with a positive window.
    PoolStallWatch stalled{ 59, 1, 45 * 60 * 1000 };
    CHECK(PoolStallRelogDue(stalled, 45));
    CHECK(!PoolStallRelogDue(stalled, 46));
    CHECK(!PoolStallRelogDue(stalled, 0));
    stalled.stallMs = 45 * 60 * 1000 - 1;
    CHECK(!PoolStallRelogDue(stalled, 45));
    stalled = { 60, 1, 1000 * 60 * 1000 };
    CHECK(!PoolStallRelogDue(stalled, 45));
    stalled = { 1, 0, 1000 * 60 * 1000 };
    CHECK(PoolStallRelogDue(stalled, 45));

    // The cap is level 60, as the shipped game uses.
    CHECK(kPoolStallLevelCap == 60);

    std::printf("PASS: %d checks\n", checks);
    return 0;
}
