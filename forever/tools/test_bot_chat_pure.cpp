// Standalone test of the core-free idle-chat rules: forever/src/host/TbBotChatPure.h.
//
//   g++ -std=c++17 -O1 -Wall -Wextra -I. -Iforever/src forever/tools/test_bot_chat_pure.cpp -o /tmp/test_bot_chat_pure && /tmp/test_bot_chat_pure

#include "host/TbBotChatPure.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string_view>

namespace pure = TortoiseBots::botchat::pure;

static int g_checks = 0;
static int g_fail = 0;

#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

// A suggestion row is found by the name the action carries; a name no row owns says nothing.
static void QualifiersMapToRows()
{
    pure::LineRow const* instance = pure::FindSuggestRow("instance");
    CHECK(instance != nullptr);
    CHECK(instance && instance->kind == pure::SuggestKind::Instance);
    pure::LineRow const* quest = pure::FindSuggestRow("quest");
    CHECK(quest != nullptr);
    CHECK(quest && quest->kind == pure::SuggestKind::Quest);
    pure::LineRow const* something = pure::FindSuggestRow("something");
    CHECK(something != nullptr);
    CHECK(something && something->kind == pure::SuggestKind::Something);
    pure::LineRow const* sell = pure::FindSuggestRow("sell");
    CHECK(sell != nullptr);
    CHECK(sell && sell->kind == pure::SuggestKind::Sell);
    CHECK(pure::FindSuggestRow("") == nullptr);
    CHECK(pure::FindSuggestRow("rpg") == nullptr);
}

// Every row has catalog keys; a pick wraps instead of reading past the row.
static void PicksWrapInsideTheRow()
{
    pure::LineRow const* instance = pure::FindSuggestRow("instance");
    CHECK(instance && instance->count == 4);
    if (!instance)
        return;
    CHECK(std::string_view(pure::PickLine(*instance, 0)) == "tb_suggest_instance_1");
    CHECK(std::string_view(pure::PickLine(*instance, 3)) == "tb_suggest_instance_4");
    CHECK(std::string_view(pure::PickLine(*instance, 4)) == "tb_suggest_instance_1");
    CHECK(std::string_view(pure::PickLine(*instance, 9)) == "tb_suggest_instance_2");

    pure::LineRow const* sell = pure::FindSuggestRow("sell");
    CHECK(sell && sell->count == 3);
    CHECK(std::string_view(pure::PickLine(*sell, 2)) == "tb_suggest_sell_3");
    CHECK(std::string_view(pure::PickLine(*sell, 5)) == "tb_suggest_sell_3");
}

// The Turtle dungeon list is level-gated: a low-level bot has no instance to name, and a pick only reaches an entry the
// bot can enter.
static void DungeonsFollowTheLevel()
{
    CHECK(std::string_view(pure::DungeonFor(1, 0)).empty());
    CHECK(std::string_view(pure::DungeonFor(14, 7)).empty());
    CHECK(std::string_view(pure::DungeonFor(15, 0)) == "Ragefire Chasm");
    CHECK(std::string_view(pure::DungeonFor(60, 0)) == "Ragefire Chasm");
    CHECK(std::string_view(pure::DungeonFor(60, 18)) == "Lower Blackrock Spire");

    // Picks wrap inside the level-appropriate slice; every one of them must be a real entry.
    for (std::uint32_t pick = 0; pick < 40; ++pick)
    {
        char const* name = pure::DungeonFor(60, pick);
        CHECK(name && name[0] != '\0');
        bool known = false;
        for (pure::DungeonLevel const& dungeon : pure::kDungeons)
            known = known || std::strcmp(dungeon.name, name) == 0;
        CHECK(known);
    }

    // A mid-level bot never reaches a dungeon above its level through the pick.
    for (std::uint32_t pick = 0; pick < 40; ++pick)
    {
        char const* name = pure::DungeonFor(30, pick);
        for (pure::DungeonLevel const& dungeon : pure::kDungeons)
            if (std::strcmp(dungeon.name, name) == 0)
                CHECK(dungeon.minLevel <= 30);
    }
}

// The suggestion rows share one five-minute stamp; the role-play row has its own window.
static void RepeatWindows()
{
    CHECK(pure::kSuggestRepeatSeconds == 300);
    CHECK(pure::kRpgRepeatSeconds == 300);
    CHECK(pure::MaySay(-120, 0));
    CHECK(pure::MaySay(0, 299) == false);
    CHECK(pure::MaySay(0, 300));
    CHECK(pure::MaySay(0, 301));
    CHECK(pure::MaySay(100, 399) == false);
    CHECK(pure::MaySay(100, 400));
    CHECK(pure::MaySay(0, 300, pure::kRpgRepeatSeconds));
}

// Every role-play line is a real catalog key and a pick wraps.
static void RpgLinesCoverTheTable()
{
    constexpr std::size_t count = sizeof(pure::kRpgLines) / sizeof(pure::kRpgLines[0]);
    CHECK(count == 6);
    for (std::size_t i = 0; i < count; ++i)
        CHECK(pure::kRpgLines[i] && pure::kRpgLines[i][0] != '\0');
    CHECK(std::string_view(pure::RpgLine(0)) == "tb_rpg_chat_1");
    CHECK(std::string_view(pure::RpgLine(count - 1)) == "tb_rpg_chat_6");
    CHECK(std::string_view(pure::RpgLine(count)) == "tb_rpg_chat_1");
    CHECK(std::string_view(pure::RpgLine(count + 3)) == "tb_rpg_chat_4");
}

// The row table and the action names stay in step: every row is reachable, has a non-empty qualifier and non-empty keys.
static void TableCoversEveryRow()
{
    CHECK(sizeof(pure::kSuggestRows) / sizeof(pure::kSuggestRows[0]) == 4);
    for (pure::LineRow const& row : pure::kSuggestRows)
    {
        CHECK(row.qualifier != nullptr && row.qualifier[0] != '\0');
        CHECK(row.lines != nullptr);
        CHECK(row.count > 0);
        CHECK(pure::FindSuggestRow(row.qualifier) == &row);
        for (std::size_t i = 0; i < row.count; ++i)
            CHECK(row.lines[i] != nullptr && row.lines[i][0] != '\0');
    }
}

int main()
{
    QualifiersMapToRows();
    PicksWrapInsideTheRow();
    DungeonsFollowTheLevel();
    RepeatWindows();
    RpgLinesCoverTheTable();
    TableCoversEveryRow();

    if (g_fail == 0)
        std::printf("test_bot_chat_pure: %d checks passed\n", g_checks);
    else
        std::printf("test_bot_chat_pure: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail == 0 ? 0 : 1;
}
