// Standalone test for the bot-only green/blue drop boost policy (issue #574).
//
//   g++ -std=c++17 -Wall -Wextra tools/test_loot_boost_policy.cpp -o /tmp/test_loot_boost_policy

#include "../forever/src/host/TbLootBoostPure.h"

#include <cstdio>
#include <cstdlib>

using namespace tbhost::lootboost;

#define CHECK(x) do { \
    if (!(x)) { \
        std::fprintf(stderr, "Assertion failed at line %d: %s\n", __LINE__, #x); \
        std::exit(1); \
    } \
} while (0)

int main()
{
    // The shipped 1.0 means off; 1.0 or below never boosts.
    CHECK(!AnyBoost(Settings{}));
    CHECK(!AnyBoost(Settings{ 1.0f, 0.5f }));
    CHECK(AnyBoost(Settings{ 1.01f, 1.0f }));
    CHECK(AnyBoost(Settings{ 1.0f, 1.5f }));

    // Masterless pool bot, personal loot of a dead creature with a table, and a raised rate.
    Settings const boost{ 2.0f, 2.0f };
    CHECK(Eligible(true, true, false, 42, boost));
    CHECK(!Eligible(false, true, false, 42, boost));    // player, hire, owned alt, pool bot with a master
    CHECK(!Eligible(true, false, false, 42, boost));    // a group corpse or another player's loot
    CHECK(!Eligible(true, true, true, 42, boost));      // a living creature
    CHECK(!Eligible(true, true, false, 0, boost));      // no creature loot table
    CHECK(!Eligible(true, true, false, 42, Settings{})); // default rates
    CHECK(Eligible(true, true, false, 42, Settings{ 1.0f, 1.5f })); // one quality raised is enough

    // Expected extra drops = rate - 1; the whole rolls apply, the remainder is one fractional roll.
    {
        ExtraRolls const rolls = RollsFor(1.0f);
        CHECK(rolls.whole == 0 && rolls.fraction == 0.0f);
    }
    {
        ExtraRolls const rolls = RollsFor(0.5f);
        CHECK(rolls.whole == 0 && rolls.fraction == 0.0f);
    }
    {
        ExtraRolls const rolls = RollsFor(1.5f);
        CHECK(rolls.whole == 0 && rolls.fraction > 0.49f && rolls.fraction < 0.51f);
    }
    {
        ExtraRolls const rolls = RollsFor(2.0f);
        CHECK(rolls.whole == 1 && rolls.fraction == 0.0f);
    }
    {
        ExtraRolls const rolls = RollsFor(2.25f);
        CHECK(rolls.whole == 1 && rolls.fraction > 0.24f && rolls.fraction < 0.26f);
    }
    {
        ExtraRolls const rolls = RollsFor(3.75f);
        CHECK(rolls.whole == 2 && rolls.fraction > 0.74f && rolls.fraction < 0.76f);
    }
    {
        ExtraRolls const rolls = RollsFor(500.0f);      // a typo must not roll forever
        CHECK(rolls.whole == kMaxWholeExtraRolls && rolls.fraction == 0.0f);
    }

    // Uncommon (2) and rare (3) only; quest rules and the unique cap are excluded.
    CHECK(ItemEligible(kUncommonQuality, false, false, false, 0, 0));
    CHECK(ItemEligible(kRareQuality, false, false, false, 0, 0));
    CHECK(!ItemEligible(0, false, false, false, 0, 0));  // poor
    CHECK(!ItemEligible(1, false, false, false, 0, 0));  // common
    CHECK(!ItemEligible(4, false, false, false, 0, 0));  // epic
    CHECK(!ItemEligible(kUncommonQuality, true, false, false, 0, 0));   // quest-class item
    CHECK(!ItemEligible(kUncommonQuality, false, true, false, 0, 0));   // quest starter
    CHECK(!ItemEligible(kUncommonQuality, false, false, true, 0, 0));   // quest-only drop
    CHECK(!ItemEligible(kUncommonQuality, false, false, false, 5, 5));  // at the unique limit
    CHECK(ItemEligible(kUncommonQuality, false, false, false, 5, 4));   // one below it
    CHECK(ItemEligible(kRareQuality, false, false, false, 0, 100));     // no unique limit

    std::printf("All loot boost policy checks PASSED!\n");
    return 0;
}
