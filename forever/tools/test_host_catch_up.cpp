// Pure unit tests for the host catch-up gate (TbHostCatchUpPure.h).
// Build & run from repo root:
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_host_catch_up.cpp -o /tmp/test_host_catch_up && /tmp/test_host_catch_up

#include "forever/src/host/TbHostCatchUpPure.h"

#include <cstdio>

using namespace tbhost::catchup;

static int g_failures = 0;
#define CHECK(cond)                                                                 \
    do                                                                              \
    {                                                                               \
        if (!(cond))                                                                \
        {                                                                           \
            ++g_failures;                                                           \
            printf("FAIL: %s (line %d)\n", #cond, __LINE__);                        \
        }                                                                           \
    } while (0)

int main()
{
    // A bot with nothing to do is caught up as before.
    CHECK(CatchUpMayPullBot(true, false));
    // A bot on another map is reunited with its master: the engine cannot walk across maps.
    CHECK(CatchUpMayPullBot(false, false));
    CHECK(CatchUpMayPullBot(false, true));

    // An open guild order owns the walk on the bot's own map: the catch-up must not undo the trip.
    CHECK(!CatchUpMayPullBot(true, true));

    if (g_failures == 0)
        printf("PASS: test_host_catch_up\n");
    else
        printf("FAIL: test_host_catch_up (%d failed)\n", g_failures);
    return g_failures ? 1 : 0;
}
