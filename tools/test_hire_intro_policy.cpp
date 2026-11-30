// Standalone regression test for the hire's party-chat introduction: the spec
// line wording, the spell-list joining caps, the class/role wishlist, and the
// once-only guard behind runtime/policy/hire/HireIntroPolicy.h.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_hire_intro_policy.cpp -o /tmp/test_hire_intro
//   /tmp/test_hire_intro

#include "../runtime/policy/hire/HireIntroPolicy.h"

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

static void TestSpecLine()
{
    // Two classes, the shape the intro must keep.
    CHECK(ComposeHireSpecLine("frost", "mage", "dps", 0, 7, 0) ==
        "My spec is frost mage (dps), talents 0/7/0.");
    CHECK(ComposeHireSpecLine("protection", "paladin", "tank", 5, 31, 0) ==
        "My spec is protection paladin (tank), talents 5/31/0.");
    // No role known: omitted, never invented.
    CHECK(ComposeHireSpecLine("assassination", "rogue", "", 31, 8, 12) ==
        "My spec is assassination rogue, talents 31/8/12.");
}

static void TestSpellListShort()
{
    std::vector<std::string> names = { "[Gouge] (1776)", "[Kick] (1766)" };
    CHECK(FormatHireSpellList(names) == "[Gouge] (1776), [Kick] (1766)");
}

static void TestSpellListCap()
{
    // More names than the cap: first 10 kept, the rest collapse to one tail.
    std::vector<std::string> names;
    for (int i = 0; i < 15; ++i)
        names.push_back("[Spell] (" + std::to_string(1000 + i) + ")");
    std::string joined = FormatHireSpellList(names);
    CHECK(joined.find("[Spell] (1009)") != std::string::npos);
    CHECK(joined.find(", and 5 more") != std::string::npos);
    CHECK(joined.find("(1014)") == std::string::npos);
}

static void TestSpellListChars()
{
    // A handful of long names: bytes still cap, but one name stays whole.
    std::vector<std::string> names(4, std::string(80, 'x'));
    std::string joined = FormatHireSpellList(names);
    CHECK(joined.size() <= 200 + std::string(", and 3 more").size());
    CHECK(joined.find(std::string(80, 'x')) != std::string::npos);
    CHECK(joined.find(", and") != std::string::npos);
}

static void TestSpellListEmpty()
{
    CHECK(FormatHireSpellList({}) == "");
}

static void TestOnceGuard()
{
    CHECK(ShouldAnnounceHireIntro(false, true, true) == true);
    CHECK(ShouldAnnounceHireIntro(true, true, true) == false);
    CHECK(ShouldAnnounceHireIntro(false, false, true) == false);
    CHECK(ShouldAnnounceHireIntro(false, true, false) == false);
    CHECK(ShouldAnnounceHireIntro(false, false, false) == false);
}

static void TestTankWishlist()
{
    // Only the shaman tank diverges: forced tank role on a shaman picks the
    // tank kit list, everything else keeps its class list.
    CHECK(HireIntroUseTankWishlist(kHireClassShaman, kHireRoleTank) == true);
    CHECK(HireIntroUseTankWishlist(kHireClassShaman, kHireRoleHealer) == false);
    CHECK(HireIntroUseTankWishlist(kHireClassShaman, kHireRoleDps) == false);
    CHECK(HireIntroUseTankWishlist(kHireClassShaman, 0) == false);
    CHECK(HireIntroUseTankWishlist(kHireClassWarrior, kHireRoleTank) == false);
    CHECK(HireIntroUseTankWishlist(kHireClassDruid, kHireRoleTank) == false);
    CHECK(HireIntroUseTankWishlist(kHireClassPaladin, kHireRoleTank) == false);
}

static void TestWishlistOrder()
{
    // Two classes, in rank order: the head each class reaches first.
    CHECK(IntroWishlist(kHireClassMage, kHireRoleDps, 0) == 168);
    CHECK(IntroWishlist(kHireClassMage, kHireRoleDps, 1) == 133);
    CHECK(IntroWishlist(kHireClassWarrior, kHireRoleDps, 0) == 1680);
    CHECK(IntroWishlist(kHireClassWarrior, kHireRoleDps, 7) == 355);
    // Past the end and unknown classes yield no head.
    CHECK(IntroWishlist(kHireClassWarrior, kHireRoleDps, 8) == 0);
    CHECK(IntroWishlist(kHireClassMage, kHireRoleDps, 6) == 0);
    CHECK(IntroWishlist(0, kHireRoleDps, 0) == 0);
    // The shaman tank role swaps in its own kit; other roles keep the class list.
    CHECK(IntroWishlist(kHireClassShaman, kHireRoleTank, 0) == 51365);
    CHECK(IntroWishlist(kHireClassShaman, kHireRoleHealer, 0) == 331);
}

static void TestKeySpells()
{
    // Mage: knows Frost Armor and Frostbolt only; the chains it does not know
    // are skipped, and the two actual spells compose into the second line.
    auto mageKnown = [](uint32_t head) -> std::string
    {
        if (head == 168) return "[Frost Armor]";
        if (head == 116) return "[Frostbolt]";
        return "";
    };
    std::vector<std::string> const mage = CollectHireKeySpells(kHireClassMage, kHireRoleDps, mageKnown);
    CHECK(mage.size() == 2);
    CHECK(mage[0] == "[Frost Armor]");
    CHECK(mage[1] == "[Frostbolt]");
    CHECK("Key spells: " + FormatHireSpellList(mage) == "Key spells: [Frost Armor], [Frostbolt]");

    // Paladin: one key spell known, so the line names exactly that.
    auto paladinKnown = [](uint32_t head) -> std::string
    {
        return head == 635 ? "[Holy Light]" : "";
    };
    std::vector<std::string> const paladin = CollectHireKeySpells(kHireClassPaladin, kHireRoleHealer, paladinKnown);
    CHECK(paladin.size() == 1);
    CHECK("Key spells: " + FormatHireSpellList(paladin) == "Key spells: [Holy Light]");

    // The walk stops at the requested cap even when every chain is known.
    auto everyHead = [](uint32_t head) -> std::string { return "spell " + std::to_string(head); };
    CHECK(CollectHireKeySpells(kHireClassRogue, kHireRoleDps, everyHead).size() == 8);
    CHECK(CollectHireKeySpells(kHireClassRogue, kHireRoleDps, everyHead, 3).size() == 3);

    // An empty wishlist (no class row, or no spell known) yields no second line.
    auto noneKnown = [](uint32_t) -> std::string { return ""; };
    CHECK(CollectHireKeySpells(kHireClassMage, kHireRoleDps, noneKnown).empty());
    CHECK(CollectHireKeySpells(0, kHireRoleDps, everyHead).empty());
    CHECK(FormatHireSpellList(CollectHireKeySpells(kHireClassMage, kHireRoleDps, noneKnown)).empty());
}

int main()
{
    TestSpecLine();
    TestSpellListShort();
    TestSpellListCap();
    TestSpellListChars();
    TestSpellListEmpty();
    TestOnceGuard();
    TestTankWishlist();
    TestWishlistOrder();
    TestKeySpells();
    std::printf("PASS hire intro policy (%d checks)\n", checks);
    return 0;
}
