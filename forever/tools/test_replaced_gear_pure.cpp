// Pure unit tests for runtime/policy/provision/ReplacedGearPolicy.h.
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_replaced_gear_pure.cpp -o /tmp/test_replaced_gear_pure && /tmp/test_replaced_gear_pure
//
// The seam that performs the move (runtime/ReplacedGear.h, host/gear/TbReplacedGear.cpp) is not core-free; these are
// the two decisions it makes: who keeps a replaced piece, and what counts as throwaway gear of the running operation.
#include "../../runtime/policy/provision/ReplacedGearPolicy.h"

#include <cstdio>

namespace P = TortoiseBots;

static int g_checks = 0;
static int g_failed = 0;

static void Check(bool ok, char const* name)
{
    ++g_checks;
    if (ok)
        return;
    ++g_failed;
    std::printf("FAIL %s\n", name);
}

#define CHECK(name, cond) Check((cond), (name))

int main()
{
    // A real player always keeps what they wore, whatever the pool record says.
    CHECK("a real player keeps it (pool record)", P::KeepsReplacedGear(false, true, false, false, false, false));
    CHECK("a real player keeps it", P::KeepsReplacedGear(false, false, false, false, false, false));

    // Only a masterless pool bot loses the piece: bulk re-seeding must not fill bags with starter gear.
    CHECK("a masterless pool bot destroys it", !P::KeepsReplacedGear(true, true, false, false, false, false));

    // A player is behind each of these.
    CHECK("an owned alt keeps it", P::KeepsReplacedGear(true, false, false, false, false, false));
    CHECK("a live player master keeps it", P::KeepsReplacedGear(true, true, true, false, false, false));
    CHECK("a hired bot keeps it", P::KeepsReplacedGear(true, true, false, true, false, false));
    CHECK("a claimed bot keeps it", P::KeepsReplacedGear(true, true, false, false, true, false));
    CHECK("a bot grouped with a player keeps it", P::KeepsReplacedGear(true, true, false, false, false, true));

    // Outside a scope the keep rule alone runs.
    CHECK("outside a scope nothing is discarded", !P::DiscardsReplacedGear(false, false, false));
    CHECK("outside a scope an owned piece is not discarded", !P::DiscardsReplacedGear(false, true, true));

    // Initial provisioning discards everything, starter outfit included.
    CHECK("initial provisioning discards the starting outfit", P::DiscardsReplacedGear(true, true, true));
    CHECK("initial provisioning discards what it equipped", P::DiscardsReplacedGear(true, true, false));

    // A later step replaces what an earlier step equipped: that piece is throwaway, the worn one is not.
    CHECK("gear this operation equipped is discarded", P::DiscardsReplacedGear(true, false, false));
    CHECK("gear worn before the operation is kept", !P::DiscardsReplacedGear(true, false, true));

    std::printf("test_replaced_gear_pure: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed == 0 ? 0 : 1;
}
