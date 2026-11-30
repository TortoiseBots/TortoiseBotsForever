// Standalone test for the town role-play decisions (TBF #572): the random buff cast's spell filter, the craft's
// recipe filter and the skill-up rule. The actions ask these through
// ai/playerbot/policy/rpg/TownRoleplayPolicy.h; the truth tables are the Turtle rows' (RpgSubActions.h,
// CastCustomSpellAction.cpp).
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_town_roleplay_policy.cpp -o /tmp/test_town_roleplay_policy
//   /tmp/test_town_roleplay_policy

#include "../ai/playerbot/policy/rpg/TownRoleplayPolicy.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>

using namespace ai::rpgtown;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

static constexpr std::uint32_t kRecipeSchool = 0;      // physical recipes report school 0
static constexpr std::uint32_t kSpellSchool = 1u << 3; // shadow, an ordinary buff

// A cast needs mana and must not be a profession recipe; a mastered bot may not spend a long cooldown on scenery.
static void TestRandomCastFilter()
{
    // A buff with a mana cost: accepted, with or without a live master.
    CHECK(AcceptsRandomCast(true, false, 0, kSpellSchool, 0, false));
    CHECK(AcceptsRandomCast(true, false, 0, kSpellSchool, 0, true));

    // A spell without a mana cost (an ability, not a cast) is never picked.
    CHECK(!AcceptsRandomCast(false, false, 0, kSpellSchool, 0, false));

    // A trade-skill recipe (creates an item from reagents, school 0) is left out.
    CHECK(!AcceptsRandomCast(true, true, 2, kRecipeSchool, 0, false));

    // Creating an item without reagents is a summon-style spell, not a recipe.
    CHECK(AcceptsRandomCast(true, true, 0, kRecipeSchool, 0, false));
    // A create-item spell of a magic school is not a recipe either.
    CHECK(AcceptsRandomCast(true, true, 2, kSpellSchool, 0, false));

    // A long cooldown is spent only by a bot without a live master; the boundary is one minute.
    CHECK(!AcceptsRandomCast(true, false, 0, kSpellSchool, 60000, true));
    CHECK(AcceptsRandomCast(true, false, 0, kSpellSchool, 59999, true));
    CHECK(AcceptsRandomCast(true, false, 0, kSpellSchool, 60000, false));
}

// A craft needs a recipe it can pay for and still wants, must not take a guild order's stock, and a focus recipe needs
// the bench's own focus in front of the bot.
static void TestCraftFilter()
{
    const std::uint32_t forge = 3;

    // An ordinary recipe anywhere.
    CHECK(CraftFitsTarget(false, 0, false, 0, true, true, false));

    // One refusal at a time.
    CHECK(!CraftFitsTarget(false, 0, false, 0, false, true, false));
    CHECK(!CraftFitsTarget(false, 0, false, 0, true, false, false));
    CHECK(!CraftFitsTarget(false, 0, false, 0, true, true, true));

    // A focus recipe needs a spell-focus object with the same focus.
    CHECK(CraftFitsTarget(true, forge, true, forge, true, true, false));
    CHECK(!CraftFitsTarget(true, forge, true, forge + 1, true, true, false));
    CHECK(!CraftFitsTarget(true, forge, false, 0, true, true, false));

    // The focus object is irrelevant for a recipe that needs none.
    CHECK(CraftFitsTarget(false, 0, true, forge, true, true, false));
}

// The core's grey level is the last skill value a recipe can raise.
static void TestSkillUpRule()
{
    CHECK(CraftRaisesSkill(1, 75, 30));       // orange: its own rank and above
    CHECK(CraftRaisesSkill(29, 75, 30));      // yellow
    CHECK(CraftRaisesSkill(30, 75, 31));      // still below the grey level
    CHECK(!CraftRaisesSkill(30, 75, 30));     // at the grey level: no gain
    CHECK(!CraftRaisesSkill(75, 75, 300));    // skill is maxed
    CHECK(!CraftRaisesSkill(10, 0, 30));      // no skill line, nothing to raise
}

int main()
{
    TestRandomCastFilter();
    TestCraftFilter();
    TestSkillUpRule();
    std::printf("test_town_roleplay_policy: %d checks passed\n", checks);
    return 0;
}
