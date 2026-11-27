// Standalone test of the raid tactics verbs' core-free half (forever/src/host/TbRaidTacticsPure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. -Iforever/src forever/tools/test_raid_tactics_pure.cpp -o /tmp/test_raid_tactics_pure
//   /tmp/test_raid_tactics_pure
#include "forever/src/host/TbRaidTacticsPure.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace pure = TortoiseBots::raidtactics::pure;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static bool Near(float a, float b)
{
    return std::fabs(a - b) < 0.001f;
}

static void TankFacePointAwayFromCentroid()
{
    pure::Pt out;
    std::vector<pure::Pt> anchors = { { -10.0f, 0.0f }, { -20.0f, 0.0f } };
    CHECK(pure::TankFacePoint({ 0.0f, 0.0f }, { 3.0f, 0.0f }, anchors, out));
    CHECK(Near(out.x, 9.0f));
    CHECK(Near(out.y, 0.0f));
}

static void TankFacePullCapsAtTwenty()
{
    pure::Pt out;
    std::vector<pure::Pt> anchors = { { -10.0f, 0.0f } };
    CHECK(pure::TankFacePoint({ 0.0f, 0.0f }, { 30.0f, 0.0f }, anchors, out));
    CHECK(Near(out.x, 20.0f));
    CHECK(Near(out.y, 0.0f));
}

static void TankFaceDegenerate()
{
    pure::Pt out;
    std::vector<pure::Pt> onCentre = { { 0.0f, 0.0f }, { 0.2f, 0.2f } };
    CHECK(!pure::TankFacePoint({ 0.0f, 0.0f }, { 3.0f, 0.0f }, onCentre, out));
    std::vector<pure::Pt> empty;
    CHECK(!pure::TankFacePoint({ 0.0f, 0.0f }, { 3.0f, 0.0f }, empty, out));
    CHECK(!pure::Centroid(empty, out));

    pure::Pt centre;
    std::vector<pure::Pt> two = { { -4.0f, 2.0f }, { 2.0f, 6.0f } };
    CHECK(pure::Centroid(two, centre));
    CHECK(Near(centre.x, -1.0f));
    CHECK(Near(centre.y, 4.0f));
}

static void FloorAndPath()
{
    CHECK(pure::FloorOk(0.0f, 3.9f, true));
    CHECK(!pure::FloorOk(0.0f, -4.1f, true));
    CHECK(!pure::FloorOk(0.0f, 0.0f, false));

    CHECK(pure::PathOk(15.0f, 10.0f, true));
    CHECK(!pure::PathOk(16.0f, 10.0f, true));
    // A shortcut, a partial route or a straight-line fallback is not a path, however short it looks.
    CHECK(!pure::PathOk(10.0f, 10.0f, false));
    CHECK(!pure::PathOk(1.0f, 10.0f, false));
    // A straight length under a yard counts as one: a path's minimum is never divided by zero.
    CHECK(pure::PathOk(1.5f, 0.0f, true));
    CHECK(!pure::PathOk(1.6f, 0.0f, true));
}

static void TankFaceStates()
{
    pure::TankFaceState ready;
    ready.tank = true;
    ready.alive = true;
    CHECK(pure::TankFaceAllowed(ready));
    CHECK(std::string(pure::TankFaceBlocker(ready)).empty());

    // A feared, confused, stunned or charmed tank is not walking itself: the charge is added at the core's top motion
    // priority and replaces the generator that holds it, so the order must not move it.
    pure::TankFaceState feared = ready;
    feared.lossOfControl = true;
    CHECK(!pure::TankFaceAllowed(feared));
    CHECK(std::string(pure::TankFaceBlocker(feared)) == "under loss of control");

    pure::TankFaceState rooted = ready;
    rooted.rooted = true;
    CHECK(!pure::TankFaceAllowed(rooted));
    CHECK(std::string(pure::TankFaceBlocker(rooted)) == "rooted");

    pure::TankFaceState casting = ready;
    casting.casting = true;
    CHECK(!pure::TankFaceAllowed(casting));
    CHECK(std::string(pure::TankFaceBlocker(casting)) == "casting");

    pure::TankFaceState idle = ready;
    idle.tank = false;
    CHECK(!pure::TankFaceAllowed(idle));

    pure::TankFaceState dead = ready;
    dead.alive = false;
    CHECK(!pure::TankFaceAllowed(dead));
}

static void PickDouseFileOrder()
{
    std::vector<pure::DouseRow> rows = { { 22754, 176951, 5.0f }, { 17333, 176951, 5.0f } };

    auto both = [](std::uint32_t item) { return item == 22754 || item == 17333 ? 1u : 0u; };
    auto rune = [](std::uint32_t, float) { return 3.0f; };
    pure::DousePick pick = pure::PickDouse(rows, both, rune);
    CHECK(pick.ok);
    CHECK(pick.item == 22754);
    CHECK(pick.object == 176951);
    CHECK(pick.reason.empty());

    auto aqual = [](std::uint32_t item) { return item == 17333 ? 1u : 0u; };
    pick = pure::PickDouse(rows, aqual, rune);
    CHECK(pick.ok);
    CHECK(pick.item == 17333);
}

static void PickDouseReasons()
{
    std::vector<pure::DouseRow> rows = { { 22754, 176951, 5.0f }, { 17333, 176951, 5.0f } };

    auto none = [](std::uint32_t) { return 0u; };
    auto rune = [](std::uint32_t, float) { return 2.0f; };
    pure::DousePick pick = pure::PickDouse(rows, none, rune);
    CHECK(!pick.ok);
    CHECK(pick.reason == "no-item");

    auto both = [](std::uint32_t item) { return item == 22754 || item == 17333 ? 1u : 0u; };
    auto far = [](std::uint32_t, float) { return -1.0f; };
    pick = pure::PickDouse(rows, both, far);
    CHECK(!pick.ok);
    CHECK(pick.reason == "no-rune");

    // The row's own range decides: a rune 6 yd away is out of a 5 yd row and inside an 8 yd one.
    std::vector<pure::DouseRow> narrow = { { 22754, 176951, 5.0f } };
    auto withinRow = [](std::uint32_t, float range) { return 6.0f <= range ? 6.0f : -1.0f; };
    pick = pure::PickDouse(narrow, both, withinRow);
    CHECK(!pick.ok);
    CHECK(pick.reason == "no-rune");

    std::vector<pure::DouseRow> wide = { { 22754, 176951, 8.0f } };
    pick = pure::PickDouse(wide, both, withinRow);
    CHECK(pick.ok);
    CHECK(pick.item == 22754);
}

static void FurthestReason()
{
    CHECK(pure::FurthestReason({ "no-tank", "no-target" }) == "no-target");
    CHECK(pure::FurthestReason({ "no-anchor", "no-path", "no-tank" }) == "no-path");
    CHECK(pure::FurthestReason({ "no-item", "no-rune" }) == "no-rune");
    // No douse table at all is the furthest a douse can get: it outranks a cast that at least found a rune.
    CHECK(pure::FurthestReason({ "cast-failed", "unsupported" }) == "unsupported");
    CHECK(pure::FurthestReason({}) == "failed");
}

static void RefusalText()
{
    CHECK(pure::RefusalText({}) == "");
    CHECK(pure::RefusalText({ { "Ada", "no-item", "" } }) == "Ada (no-item)");
    // The reason's own words are kept: the SpellCastResult number, the 5-yard rule and the unsupported table all live in
    // the detail, and dropping it leaves the player with a bare code.
    CHECK(pure::RefusalText({ { "Ada", "cast-failed", "the cast was refused (SpellCastResult 7)" } }) ==
        "Ada (cast-failed: the cast was refused (SpellCastResult 7))");
    CHECK(pure::RefusalText({ { "Ada", "no-rune", "stand within 5 yards of the rune" } }) ==
        "Ada (no-rune: stand within 5 yards of the rune)");
    // Three bots are named, whatever the scope size.
    CHECK(pure::RefusalText({ { "a", "no-tank", "" }, { "b", "no-target", "" }, { "c", "no-anchor", "" },
        { "d", "no-path", "" } }) == "a (no-tank), b (no-target), c (no-anchor)");
}

static void StatusText()
{
    CHECK(pure::StatusText(false, false, false, false, true, 409) == "instance map 409, no raid strategy");
    CHECK(pure::StatusText(false, false, false, false, false, 0) == "outdoor");
    CHECK(pure::StatusText(true, true, false, false, true, 409) == "boss tactics,raid reactions");
    CHECK(pure::StatusText(false, false, true, true, false, 0) == "raid consumables,resist gear");
}

static void NameList()
{
    CHECK(pure::NameList({ "Ada", "Bo", "Cy" }) == "Ada,Bo,Cy");
    CHECK(pure::NameList({ "a", "b", "c", "d", "e", "f", "g", "h", "i" }) == "a,b,c,d,e,f,+3");
    CHECK(pure::NameList({}) == "");
}

static void Cooldowns()
{
    // The elapsed time is the core's wrap-safe getMSTimeDiff, so the rule only sees a bounded wait (the wrap itself is
    // covered where the stamp is compared).
    CHECK(!pure::CooldownOk(0u));
    CHECK(!pure::CooldownOk(1999u));
    CHECK(pure::CooldownOk(2000u));
    CHECK(!pure::CooldownOk(512u));   // a short wait after a stamp taken before the clock wrapped
}

static void RuneDouse()
{
    // A rune the instance already records as done is not a candidate: the item would be spent and nothing would change.
    CHECK(pure::RuneEligible(false));
    CHECK(!pure::RuneEligible(true));

    // Only the instance's own record moving from not done to done counts this use.
    CHECK(pure::RuneDoused(false, true));
    // A repeat use on a completed rune whose button has re-armed moves the record nowhere.
    CHECK(!pure::RuneDoused(true, true));
    // A refused use (the boss still alive) or a use whose rune object lookup could not be confirmed changes nothing either.
    CHECK(!pure::RuneDoused(false, false));
    CHECK(!pure::RuneDoused(true, false));
}

static void StatusCaps()
{
    std::size_t shown = 0;
    CHECK(pure::CapStatusLines(40, true, shown));
    CHECK(shown == 10);
    CHECK(!pure::CapStatusLines(10, true, shown));
    CHECK(shown == 10);
    CHECK(!pure::CapStatusLines(40, false, shown));
    CHECK(shown == 40);
}

int main()
{
    TankFacePointAwayFromCentroid();
    TankFacePullCapsAtTwenty();
    TankFaceDegenerate();
    FloorAndPath();
    TankFaceStates();
    PickDouseFileOrder();
    PickDouseReasons();
    FurthestReason();
    RefusalText();
    RuneDouse();
    StatusText();
    NameList();
    Cooldowns();
    StatusCaps();
    if (g_fail == 0)
        std::printf("test_raid_tactics_pure: %d checks passed\n", g_checks);
    return g_fail == 0 ? 0 : 1;
}
