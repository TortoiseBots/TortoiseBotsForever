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

static TortoiseBots::BotIdentityFlags MasterlessPool()
{
    TortoiseBots::BotIdentityFlags flags;
    flags.bot = true;
    flags.pool = true;
    flags.free = true;
    return flags;
}

int main()
{
    // The shipped 1.0 means off; 1.0 or below never boosts.
    CHECK(!AnyBoost(Settings{}));
    CHECK(!AnyBoost(Settings{ 1.0f, 0.5f }));
    CHECK(AnyBoost(Settings{ 1.01f, 1.0f }));
    CHECK(AnyBoost(Settings{ 1.0f, 1.5f }));

    // A masterless pool bot's own personal loot of a dead creature with a table, and a raised rate.
    Settings const boost{ 2.0f, 2.0f };
    CHECK(Eligible(MasterlessPool(), true, false, false, 42, boost));
    CHECK(Eligible(MasterlessPool(), true, false, false, 42, Settings{ 1.0f, 1.5f })); // one quality raised is enough
    CHECK(!Eligible(MasterlessPool(), false, false, false, 42, boost));  // another player's loot
    CHECK(!Eligible(MasterlessPool(), true, true, false, 42, boost));    // a corpse the core rolled for a group
    CHECK(!Eligible(MasterlessPool(), true, false, true, 42, boost));    // a living creature
    CHECK(!Eligible(MasterlessPool(), true, false, false, 0, boost));    // no creature loot table
    CHECK(!Eligible(MasterlessPool(), true, false, false, 42, Settings{})); // default rates

    // Identities that keep the server rates: a real player, a hire, an owned alt, and a pool bot with a master.
    {
        TortoiseBots::BotIdentityFlags player;
        player.bot = true;
        CHECK(!Eligible(player, true, false, false, 42, boost));
    }
    {
        TortoiseBots::BotIdentityFlags hire;
        hire.bot = true;
        hire.master = true;      // a hire is logged in bound to its hirer and is not free
        CHECK(!Eligible(hire, true, false, false, 42, boost));
    }
    {
        TortoiseBots::BotIdentityFlags alt = MasterlessPool();   // an alt playing on its own
        alt.owned = true;
        CHECK(!Eligible(alt, true, false, false, 42, boost));
    }
    {
        TortoiseBots::BotIdentityFlags grouped = MasterlessPool();   // a pool bot bound to a master
        grouped.free = false;
        grouped.master = true;
        CHECK(!Eligible(grouped, true, false, false, 42, boost));
    }
    {
        TortoiseBots::BotIdentityFlags console;   // a free console bot, not the pool's
        console.bot = true;
        console.free = true;
        CHECK(!Eligible(console, true, false, false, 42, boost));
    }
    {
        TortoiseBots::BotIdentityFlags hiredPool = MasterlessPool();   // belt and braces: a hire flag on a pool login
        hiredPool.hired = true;
        CHECK(!Eligible(hiredPool, true, false, false, 42, boost));
    }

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
