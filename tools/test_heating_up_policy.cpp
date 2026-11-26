// Standalone regression test for the Forever Heating Up rule (#327 round 1): spend the proc at the
// client's stack cap (3), or with a stack still up once the aura is about to expire, and never when the
// mage carries no proc.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_heating_up_policy.cpp -o /tmp/test_heating_up
//   /tmp/test_heating_up

#include "../ai/playerbot/policy/class/HeatingUpPolicy.h"

#include <cstdio>
#include <cstdlib>

using namespace ai;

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
    // The proc id is the Forever aura, not the talent that grants it.
    CHECK(HEATING_UP_PROC == 400625);

    // No proc, or a stale read with zero stacks: quiet.
    CHECK(!ShouldCastHeatingUpPyroblast(HeatingUpState{false, 0, 0}, 3));
    CHECK(!ShouldCastHeatingUpPyroblast(HeatingUpState{true, 0, 20000}, 3));

    // Full stack (the client's CumulativeAura 3): fire, whatever time is left.
    CHECK(ShouldCastHeatingUpPyroblast(HeatingUpState{true, 3, 20000}, 3));
    CHECK(ShouldCastHeatingUpPyroblast(HeatingUpState{true, 3, 1}, 3));

    // Partial stack with plenty of time: keep stacking, do not spend the charge yet.
    CHECK(!ShouldCastHeatingUpPyroblast(HeatingUpState{true, 1, 20000}, 3));
    CHECK(!ShouldCastHeatingUpPyroblast(HeatingUpState{true, 2, 20000}, 3));

    // Partial stack about to expire: spend it, an expiring charge is worth nothing.
    CHECK(ShouldCastHeatingUpPyroblast(HeatingUpState{true, 1, HEATING_UP_SPEND_WITHIN_MS}, 3));
    CHECK(ShouldCastHeatingUpPyroblast(HeatingUpState{true, 2, 0}, 3));

    // The boundary: one millisecond past the spend window still waits.
    CHECK(!ShouldCastHeatingUpPyroblast(HeatingUpState{true, 1, HEATING_UP_SPEND_WITHIN_MS + 1}, 3));

    // No stack row in the spell store (0): any stack counts, as before.
    CHECK(ShouldCastHeatingUpPyroblast(HeatingUpState{true, 1, 20000}, 0));
    CHECK(!ShouldCastHeatingUpPyroblast(HeatingUpState{true, 0, 20000}, 0));

    std::printf("heating up policy: %d checks passed\n", checks);
    return 0;
}
