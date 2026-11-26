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
    CHECK(!pure::PathOk(10.0f, 10.0f, false));
    // A straight length under a yard counts as one: a path's minimum is never divided by zero.
    CHECK(pure::PathOk(1.5f, 0.0f, true));
    CHECK(!pure::PathOk(1.6f, 0.0f, true));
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
    CHECK(pure::FurthestReason({}) == "failed");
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
    CHECK(pure::CooldownOk(0, 123456));
    CHECK(!pure::CooldownOk(1000, 2999));
    CHECK(pure::CooldownOk(1000, 3000));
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
    PickDouseFileOrder();
    PickDouseReasons();
    FurthestReason();
    StatusText();
    NameList();
    Cooldowns();
    StatusCaps();
    if (g_fail == 0)
        std::printf("test_raid_tactics_pure: %d checks passed\n", g_checks);
    return g_fail == 0 ? 0 : 1;
}
