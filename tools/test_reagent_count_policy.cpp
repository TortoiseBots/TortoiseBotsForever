// Standalone test for the reagent-count arithmetic
// (ai/playerbot/policy/item/ReagentCountPolicy.h) behind the "has reagents
// for" value: no reagent, one short reagent, enough for N casts, several
// reagents and the item cheat.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra -pedantic tools/test_reagent_count_policy.cpp -o /tmp/test_reagent_count_policy
//   /tmp/test_reagent_count_policy

#include "../ai/playerbot/policy/item/ReagentCountPolicy.h"

#include <cstdio>
#include <cstdlib>

using namespace TortoiseBots::ReagentCount;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

static void TestNoReagents()
{
    // A spell that needs nothing can be cast as often as wanted.
    CHECK(AffordableCasts(nullptr, 0) == kUnlimitedCasts);
    CHECK(AffordableCasts(false, nullptr, 0) == kUnlimitedCasts);

    // A zero need limits nothing either.
    ReagentStock none[] = { { 0, 0 } };
    CHECK(AffordableCasts(none, 1) == kUnlimitedCasts);
}

static void TestShortReagent()
{
    ReagentStock shortStock[] = { { 2, 1 } };
    CHECK(AffordableCasts(shortStock, 1) == 0);

    // One empty stack beside a plentiful one still stops the cast.
    ReagentStock mixed[] = { { 1, 20 }, { 3, 0 } };
    CHECK(AffordableCasts(mixed, 2) == 0);
}

static void TestCastsAffordable()
{
    ReagentStock enough[] = { { 2, 7 } };
    CHECK(AffordableCasts(enough, 1) == 3);

    // Exact stack: one cast, not zero.
    ReagentStock exact[] = { { 1, 1 } };
    CHECK(AffordableCasts(exact, 1) == 1);

    // The smallest affordable count wins across the list.
    ReagentStock several[] = { { 1, 9 }, { 2, 5 }, { 3, 6 } };
    CHECK(AffordableCasts(several, 3) == 2);

    // The count is capped where the legacy value capped it.
    ReagentStock huge[] = { { 1, 50000 } };
    CHECK(AffordableCasts(huge, 1) == kUnlimitedCasts);
}

static void TestItemCheat()
{
    ReagentStock shortStock[] = { { 5, 0 } };
    CHECK(AffordableCasts(true, shortStock, 1) == kUnlimitedCasts);
    CHECK(AffordableCasts(false, shortStock, 1) == 0);
}

int main()
{
    TestNoReagents();
    TestShortReagent();
    TestCastsAffordable();
    TestItemCheat();

    std::printf("test_reagent_count_policy: %d checks passed\n", checks);
    return 0;
}
