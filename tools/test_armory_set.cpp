// Standalone test of the armory row set (forever/src/host/TbArmorySetPure.h):
// a caller's armory holds one online party bot and one offline claimed guild bot.
//   g++ -std=c++17 -O1 -Wall -Wextra -I. tools/test_armory_set.cpp -o /tmp/test_armory_set && /tmp/test_armory_set
#include "../forever/src/host/TbArmorySetPure.h"

#include <cstdio>
#include <string>
#include <vector>

namespace a = TortoiseBots::armory;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static a::ArmoryEntry Entry(std::uint32_t guidLow, std::string name, std::uint32_t classId, std::uint32_t level,
    bool online, bool inGroup)
{
    a::ArmoryEntry entry;
    entry.guidLow = guidLow;
    entry.name = name;
    entry.classId = classId;
    entry.level = level;
    entry.online = online;
    entry.inGroup = inGroup;
    return entry;
}

static void TestOfflineClaimedRowAndOnlinePartyRow()
{
    // The claimed snapshot holds a guild bot that is not logged in; the live set holds the party bot in the world.
    std::vector<a::ArmoryEntry> const rows = a::BuildArmorySet(
        { Entry(120, "Guildmate", 2, 60, false, false) },
        { Entry(200, "Partybot", 5, 58, true, true) });

    CHECK(rows.size() == 2);
    CHECK(rows[0].guidLow == 120);
    CHECK(rows[0].name == "Guildmate");
    CHECK(rows[0].classId == 2);
    CHECK(rows[0].level == 60);
    CHECK(!rows[0].online);
    CHECK(!a::RowHasLiveData(rows[0]));   // no live stats, no equipment strip
    CHECK(rows[1].guidLow == 200);
    CHECK(rows[1].name == "Partybot");
    CHECK(rows[1].level == 58);
    CHECK(rows[1].online);
    CHECK(rows[1].inGroup);
    CHECK(a::RowHasLiveData(rows[1]));
}

static void TestClaimedAndLiveAreOneRow()
{
    // A claimed guild bot that is in the world is one row, carrying the live facts whichever pass saw it first.
    std::vector<a::ArmoryEntry> const rows = a::BuildArmorySet(
        { Entry(120, "Guildmate", 2, 60, false, false) },
        { Entry(120, "Guildmate", 2, 60, true, true) });
    CHECK(rows.size() == 1);
    CHECK(rows[0].online);
    CHECK(rows[0].inGroup);
    CHECK(a::RowHasLiveData(rows[0]));

    // The live pass alone, in either order, still leaves the online facts on the row.
    std::vector<a::ArmoryEntry> const again = a::BuildArmorySet(
        { Entry(120, "Guildmate", 2, 60, true, true) },
        { Entry(120, "Guildmate", 2, 60, true, true) });
    CHECK(again.size() == 1);
    CHECK(again[0].online);
}

static void TestEmptyGuidListsNothing()
{
    std::vector<a::ArmoryEntry> const rows = a::BuildArmorySet({ Entry(0, "Nobody", 0, 0, false, false) }, {});
    CHECK(rows.empty());
}

static void TestNameOrder()
{
    std::vector<a::ArmoryEntry> const rows = a::BuildArmorySet(
        { Entry(300, "Zed", 1, 60, false, false) },
        { Entry(100, "Ann", 2, 60, true, false), Entry(200, "Bob", 3, 60, true, false) });
    CHECK(rows.size() == 3);
    CHECK(rows[0].name == "Ann");
    CHECK(rows[1].name == "Bob");
    CHECK(rows[2].name == "Zed");
}

static void TestSelectByName()
{
    std::vector<a::ArmoryEntry> const rows = a::BuildArmorySet(
        { Entry(120, "Guildmate", 2, 60, false, false) },
        { Entry(200, "Partybot", 5, 58, true, true) });

    // An offline row is selectable by its cached name, case-insensitively.
    std::vector<a::ArmoryEntry> const offline = a::SelectArmorySet(rows, "guildMATE");
    CHECK(offline.size() == 1);
    CHECK(offline[0].guidLow == 120);
    CHECK(!offline[0].online);

    std::vector<a::ArmoryEntry> const all = a::SelectArmorySet(rows, "");
    CHECK(all.size() == 2);

    CHECK(a::SelectArmorySet(rows, "Stranger").empty());
}

int main()
{
    TestOfflineClaimedRowAndOnlinePartyRow();
    TestClaimedAndLiveAreOneRow();
    TestEmptyGuidListsNothing();
    TestNameOrder();
    TestSelectByName();
    std::printf("armory set: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
