// Standalone test of the armory set and offline row rule (forever/src/host/TbArmoryPure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I forever/src forever/tools/test_armory_offline.cpp -o /tmp/test_armory_offline && /tmp/test_armory_offline
#include "host/TbArmoryPure.h"

#include <cstdio>
#include <string>
#include <vector>

namespace a = TortoiseBots::armory;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static std::vector<std::string> Split(std::string const& line, char sep)
{
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= line.size())
    {
        std::size_t const end = line.find(sep, start);
        out.push_back(line.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos)
            break;
        start = end + 1;
    }
    return out;
}

static a::ArmoryCandidate Cached(std::uint32_t guid, char const* name, std::uint32_t classId, std::uint32_t level)
{
    a::ArmoryCandidate candidate;
    candidate.guidLow = guid;
    candidate.name = name;
    candidate.classId = classId;
    candidate.level = level;
    return candidate;
}

static a::ArmoryCandidate Online(std::uint32_t guid, char const* name, std::uint32_t classId, std::uint32_t level,
    bool inGroup)
{
    a::ArmoryCandidate candidate = Cached(guid, name, classId, level);
    candidate.online = true;
    candidate.inGroup = inGroup;
    return candidate;
}

// One caller, one online party bot and one offline claimed guild bot.
static void TestSetOrderAndOffline()
{
    std::vector<a::ArmoryCandidate> const claimed = {
        Cached(7, "Guildbot", 3, 42),
    };
    std::vector<a::ArmoryCandidate> const party = {
        Online(9, "Partybot", 1, 60, true),
    };
    std::vector<a::ArmoryCandidate> const bots = a::ArmorySet(claimed, party);
    CHECK(bots.size() == 2);
    CHECK(bots[0].guidLow == 7);
    CHECK(bots[0].name == "Guildbot");
    CHECK(bots[0].classId == 3);
    CHECK(bots[0].level == 42);
    CHECK(!bots[0].online);
    CHECK(!bots[0].inGroup);
    CHECK(bots[1].guidLow == 9);
    CHECK(bots[1].name == "Partybot");
    CHECK(bots[1].online);
    CHECK(bots[1].inGroup);
}

static void TestDeduplicationPrefersLive()
{
    std::vector<a::ArmoryCandidate> const claimed = {
        Cached(7, "Guildbot", 3, 42),
        Cached(11, "Alt", 5, 20),
    };
    std::vector<a::ArmoryCandidate> const party = {
        Online(7, "Guildbot", 3, 42, true),   // claimed and in the party
        Online(9, "Partybot", 1, 60, true),
    };
    std::vector<a::ArmoryCandidate> const bots = a::ArmorySet(claimed, party);
    CHECK(bots.size() == 3);
    CHECK(bots[0].guidLow == 7);
    CHECK(bots[0].online);
    CHECK(bots[0].inGroup);
    CHECK(bots[1].guidLow == 11);
    CHECK(bots[2].guidLow == 9);
}

static void TestPlanRow()
{
    a::RowWire live;
    live.name = "live-name";
    live.classId = 99;
    live.level = 99;
    live.online = false;
    live.role = "tank";
    live.spec = "Protection";
    live.averageIlvl = 61;
    live.meleeHit = 8.0;
    live.defense = 300;
    live.stats = "ap=1200,crit=10.0,armor=6000,sta=500,sp=0,heal=0,scrit=0.0,mp5=0,int=40";
    std::vector<std::string> const equipment = { "0:1:2:0:3", "1:4:5:1:2" };

    a::ArmoryRowPlan const party = a::PlanRow(Online(9, "Partybot", 1, 60, true), live, equipment);
    CHECK(party.row.online);
    CHECK(party.row.inGroup);
    CHECK(party.row.name == "Partybot");
    CHECK(party.row.classId == 1);
    CHECK(party.row.level == 60);
    CHECK(party.row.role == "tank");
    CHECK(party.row.spec == "Protection");
    CHECK(party.row.averageIlvl == 61);
    CHECK(party.row.stats == live.stats);
    CHECK(party.equipment.size() == 2);

    // The cache row keeps its identity and sends no stats or equipment,
    // even when a live row and a strip were handed in by mistake.
    a::ArmoryRowPlan const offline = a::PlanRow(Cached(7, "Guildbot", 3, 42), live, equipment);
    CHECK(!offline.row.online);
    CHECK(offline.row.name == "Guildbot");
    CHECK(offline.row.classId == 3);
    CHECK(offline.row.level == 42);
    CHECK(offline.row.role == "-");
    CHECK(offline.row.spec == "-");
    CHECK(offline.row.averageIlvl == 0);
    CHECK(offline.row.stats == "-");
    CHECK(offline.equipment.empty());

    std::vector<std::string> const fields = Split(a::RowLine(offline.row), '|');
    CHECK(fields.size() == 17);
    CHECK(fields[0] == "TBM:ARMORY");
    CHECK(fields[1] == "Guildbot");
    CHECK(fields[2] == "3");
    CHECK(fields[3] == "42");
    CHECK(fields[4] == "0");
    CHECK(fields[16] == "-");
}

int main()
{
    TestSetOrderAndOffline();
    TestDeduplicationPrefersLive();
    TestPlanRow();
    if (g_fail)
    {
        std::printf("%d checks, %d failed\n", g_checks, g_fail);
        return 1;
    }
    std::printf("RESULT: PASS (armory offline) %d checks\n", g_checks);
    return 0;
}
