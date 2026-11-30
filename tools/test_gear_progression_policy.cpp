// Standalone test for the milestone gear table's gates: who it may dress,
// which item-level band a master's gear falls into, and the recorded item-level
// cap.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_gear_progression_policy.cpp -o /tmp/test_gear_progression_policy
//   /tmp/test_gear_progression_policy

#include "../runtime/policy/gear/GearProgressionPolicy.h"

#include <cstdio>
#include <cstdlib>

using namespace TortoiseBots::gear;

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
    GearProgressionBands bands = {{
        { 0, 50 }, { 50, 65 }, { 65, 72 }, { 72, 77 }, { 77, 83 }, { 83, 100 },
    }};

    // Band boundaries: the minimum belongs to its band, the maximum to the next.
    CHECK(GearProgressionPhase(0, bands) == 0);
    CHECK(GearProgressionPhase(49, bands) == 0);
    CHECK(GearProgressionPhase(50, bands) == 1);
    CHECK(GearProgressionPhase(64, bands) == 1);
    CHECK(GearProgressionPhase(65, bands) == 2);
    CHECK(GearProgressionPhase(71, bands) == 2);
    CHECK(GearProgressionPhase(72, bands) == 3);
    CHECK(GearProgressionPhase(76, bands) == 3);
    CHECK(GearProgressionPhase(77, bands) == 4);
    CHECK(GearProgressionPhase(82, bands) == 4);
    CHECK(GearProgressionPhase(83, bands) == 5);
    CHECK(GearProgressionPhase(99, bands) == 5);
    // A master above the last ceiling keeps the top set, never phase 0.
    CHECK(GearProgressionPhase(100, bands) == 5);
    CHECK(GearProgressionPhase(120, bands) == 5);

    // Eligibility: enabled + progressive, pool bot, not a hire, not claimed,
    // a real-player master the bot is grouped with, level 60.
    CHECK(GearProgressionEligible(true, true, true, false, false, true, true, 60));
    CHECK(!GearProgressionEligible(false, true, true, false, false, true, true, 60));
    CHECK(!GearProgressionEligible(true, false, true, false, false, true, true, 60));
    CHECK(!GearProgressionEligible(true, true, false, false, false, true, true, 60));
    CHECK(!GearProgressionEligible(true, true, true, true, false, true, true, 60));
    CHECK(!GearProgressionEligible(true, true, true, false, true, true, true, 60));
    CHECK(!GearProgressionEligible(true, true, true, false, false, false, true, 60));
    CHECK(!GearProgressionEligible(true, true, true, false, false, true, false, 60));
    CHECK(!GearProgressionEligible(true, true, true, false, false, true, true, 59));

    // A recorded `.bot autogear ... ilvl=<n>` pin holds; 0 means no cap.
    CHECK(GearProgressionItemAllowed(60, 60));
    CHECK(GearProgressionItemAllowed(55, 60));
    CHECK(!GearProgressionItemAllowed(61, 60));
    CHECK(GearProgressionItemAllowed(100, 0));

    // An admin-edited band set is honoured.
    GearProgressionBands edited = {{
        { 0, 10 }, { 10, 20 }, { 20, 30 }, { 30, 40 }, { 40, 50 }, { 50, 60 },
    }};
    CHECK(GearProgressionPhase(59, edited) == 5);
    CHECK(GearProgressionPhase(25, edited) == 2);

    std::printf("OK: %d checks\n", checks);
    return 0;
}
