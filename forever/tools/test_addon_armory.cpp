// Standalone test of the armory addon wire shapes (forever/src/host/TbAddonArmoryPure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I forever/src forever/tools/test_addon_armory.cpp -o /tmp/test_addon_armory && /tmp/test_addon_armory
#include "host/TbAddonArmoryPure.h"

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

static void TestSafeField()
{
    CHECK(a::SafeField("") == "-");
    CHECK(a::SafeField("Foo") == "Foo");
    CHECK(a::SafeField("A|B\r\nC") == "A B  C");
}

static void TestStatsLine()
{
    a::StatsView stats;
    stats.attackPower = 1200;
    stats.crit = 10.04;
    stats.armor = 6000;
    stats.stamina = 500;
    stats.spellPower = 120;
    stats.healingPower = 300;
    stats.spellCrit = 7.25;
    stats.manaRegen = 12;
    stats.intellect = 40;
    CHECK(a::StatsLine(stats) == "ap=1200,crit=10.0,armor=6000,sta=500,sp=120,heal=300,scrit=7.2,mp5=12,int=40");
}

static void TestRowLine()
{
    a::RowWire row;
    row.name = "Foo";
    row.classId = 1;
    row.level = 60;
    row.online = true;
    row.inGroup = true;
    row.role = "tank";
    row.spec = "Protection";
    row.averageIlvl = 65;
    row.meleeHit = 8.0;
    row.rangedHit = 0.0;
    row.spellHit = 0.0;
    row.defense = 300;
    row.fireResist = 10;
    row.natureResist = 11;
    row.frostResist = 12;
    row.shadowResist = 13;
    row.arcaneResist = 14;
    row.hitCap = 9.0;
    row.defenseCap = 440;
    row.stats = "ap=1200,crit=10.0,armor=6000,sta=500,sp=0,heal=0,scrit=0.0,mp5=0,int=40";

    std::vector<std::string> const fields = Split(a::RowLine(row), '|');
    CHECK(fields.size() == 17);
    CHECK(fields[0] == "TBM:ARMORY");
    CHECK(fields[1] == "Foo");
    CHECK(fields[2] == "1");
    CHECK(fields[3] == "60");
    CHECK(fields[4] == "1");   // online
    CHECK(fields[5] == "1");   // inGroup
    CHECK(fields[6] == "tank");
    CHECK(fields[7] == "Protection");
    CHECK(fields[8] == "65");
    CHECK(fields[9] == "8.0");
    CHECK(fields[12] == "300");
    CHECK(fields[13] == "10+11+12+13+14");
    CHECK(fields[14] == "9.0");
    CHECK(fields[15] == "440");
    CHECK(fields[16] == row.stats);

    // An offline row keeps its shape and zeroes the live fields.
    a::RowWire offline;
    offline.name = "Bar";
    offline.classId = 8;
    offline.level = 12;
    std::vector<std::string> const off = Split(a::RowLine(offline), '|');
    CHECK(off.size() == 17);
    CHECK(off[4] == "0");
    CHECK(off[6] == "-");
    CHECK(off[7] == "-");
    CHECK(off[9] == "0.0");
    CHECK(off[14] == "0.0");
    CHECK(off[16] == "-");
}

static void TestEquipmentLinesWall()
{
    // A full 17-slot strip of custom ids runs past one 255-byte addon message, so it is split into numbered parts.
    std::vector<std::string> entries;
    for (int slot = 0; slot <= 18; ++slot)
    {
        if (slot == 3 || slot == 18)
            continue;
        entries.push_back(std::to_string(slot) + ":1306907:1328948:2:4");
    }
    CHECK(entries.size() == 17);

    std::vector<std::string> const lines = a::EquipmentLines("Longnamehere", entries);
    CHECK(lines.size() > 1);
    std::vector<std::string> rejoined;
    for (std::size_t index = 0; index < lines.size(); ++index)
    {
        CHECK(lines[index].size() <= 240);
        std::vector<std::string> const fields = Split(lines[index], '|');
        CHECK(fields.size() == 4);
        CHECK(fields[0] == "TBM:ARMORY_EQ");
        CHECK(fields[1] == "Longnamehere");
        CHECK(fields[2] == std::to_string(index + 1) + "/" + std::to_string(lines.size()));
        for (std::string const& entry : Split(fields[3], ','))
            rejoined.push_back(entry);
    }
    CHECK(rejoined == entries);
}

static void TestEquipmentLinesShort()
{
    // A short strip stays one line, part 1 of 1, so a client never has to wait for a part that will not come.
    std::vector<std::string> const entries = {"0:12345:0:1:3", "1:0:0:2:0"};
    std::vector<std::string> const lines = a::EquipmentLines("Foo", entries);
    CHECK(lines.size() == 1);
    CHECK(lines[0] == "TBM:ARMORY_EQ|Foo|1/1|0:12345:0:1:3,1:0:0:2:0");

    // No entries at all still answers one well-formed line.
    std::vector<std::string> const empty = a::EquipmentLines("Foo", {});
    CHECK(empty.size() == 1);
    CHECK(empty[0] == "TBM:ARMORY_EQ|Foo|1/1|");
}

static void TestBeginEnd()
{
    CHECK(a::BeginLine(3) == "TBM:ARMORY_BEGIN|3");
    CHECK(a::EndLine(0) == "TBM:ARMORY_END|0");
}

int main()
{
    TestSafeField();
    TestStatsLine();
    TestRowLine();
    TestEquipmentLinesWall();
    TestEquipmentLinesShort();
    TestBeginEnd();
    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
