// Standalone test of the core-free bot text table (TBF #305 R1): forever/src/host/text/TbBotTextsPure.h.
//
//   g++ -std=c++17 -O1 -Wall -Wextra -I. -Iforever/src forever/tools/test_bot_texts_pure.cpp -o /tmp/test_bot_texts_pure && /tmp/test_bot_texts_pure

#include "host/text/TbBotTextsPure.h"

#include <cstdio>
#include <initializer_list>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace bottexts = TortoiseBots::bottexts;

static int g_checks = 0;
static int g_fail = 0;

#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static bottexts::Entry EntryOf(std::string text, std::initializer_list<std::pair<int, std::string>> cells = {})
{
    bottexts::Entry entry;
    entry.text = std::move(text);
    for (std::pair<int, std::string> const& cell : cells)
        entry.loc[static_cast<std::size_t>(cell.first)] = cell.second;
    return entry;
}

// The failing case on the branch point: with the switch on and the row loaded the engine asks its one-argument lookup and
// must get the seed text, not the empty string the stand-in answered.
static void LoadedRowAnswersWithToggleOn()
{
    bottexts::Table table;
    table["quest_accept"].push_back(EntryOf("Quest accepted"));
    CHECK(bottexts::GetBotText(table, true, "quest_accept", 0) == "Quest accepted");
    CHECK(bottexts::GetBotText(table, false, "quest_accept", 0).empty());
    CHECK(bottexts::GetBotText(table, true, "quest_cant_take", 0).empty());
}

static void RandomPickAmongTwoRows()
{
    bottexts::Table table;
    table["hello"].push_back(EntryOf("Hello"));
    table["hello"].push_back(EntryOf("Hi"));
    CHECK(bottexts::GetBotText(table, true, "hello", 0) == "Hello");
    CHECK(bottexts::GetBotText(table, true, "hello", 1) == "Hi");
    CHECK(bottexts::GetBotText(table, true, "hello", 2) == "Hello");
    CHECK(bottexts::Pick(table["hello"], 7, -1) == "Hi");
}

static void LocaleCellWinsAndEmptyFallsBack()
{
    std::vector<bottexts::Entry> list;
    list.push_back(EntryOf("Hello", { { 0, "Default" }, { 3, "Hallo" }, { 5, "" } }));
    CHECK(bottexts::Pick(list, 0, -1) == "Hello");
    CHECK(bottexts::Pick(list, 0, 0) == "Default");
    CHECK(bottexts::Pick(list, 0, 3) == "Hallo");
    CHECK(bottexts::Pick(list, 0, 5) == "Hello");
    CHECK(bottexts::Pick(list, 0, 11) == "Hello");
    CHECK(bottexts::Pick(list, 0, 99) == "Hello");
    CHECK(bottexts::Pick(std::vector<bottexts::Entry>(), 0, -1).empty());

    bottexts::Table table;
    table["hello"] = list;
    CHECK(bottexts::GetBotText(table, true, "hello", 0, 3) == "Hallo");
    CHECK(bottexts::GetBotText(table, true, "hello", 0, 5) == "Hello");
}

// The failing case of #454: with the switch off the placeholder form answered the name, so a bot whispered
// `use_command_item_error` to the player. Off now answers the empty text, like the one-argument lookup; on, a row the table
// lacks still answers the name, which is how the engine passes a literal line as its own key.
static void PlaceholderFormIsSilentWhenOffAndFallsBackToTheNameWhenOn()
{
    bottexts::Table table;
    table["quest_accepted"].push_back(EntryOf("I have accepted %quest"));
    CHECK(bottexts::GetBotText(table, true, "quest_accepted", { { "%quest", "The Thing" } }, 0) ==
          "I have accepted The Thing");
    CHECK(bottexts::GetBotText(table, true, "no_such_key", { { "%quest", "The Thing" } }, 0) == "no_such_key");
    CHECK(bottexts::GetBotText(table, false, "quest_accepted", { { "%quest", "The Thing" } }, 0).empty());
    CHECK(bottexts::GetBotText(table, false, "no_such_key", { { "%quest", "The Thing" } }, 0).empty());
    CHECK(bottexts::GetBotText(table, false, "use_command_item_error", { { "%item", "[Potion]" } }, 0).empty());
}

static void ReplaceAllTerminates()
{
    std::string text = "x";
    bottexts::ReplaceAll(text, "x", "yx");
    CHECK(text == "yx");

    text = "xx";
    bottexts::ReplaceAll(text, "x", "yx");
    CHECK(text == "yxyx");

    text = "abc";
    bottexts::ReplaceAll(text, "", "z");
    CHECK(text == "abc");

    text = "a.b";
    bottexts::ReplaceAll(text, ".", "/");
    CHECK(text == "a/b");
}

static void ReplacePlaceholdersSkipsTheEmptyFrom()
{
    std::string text = "a";
    bottexts::ReplacePlaceholders(text, { { "", "z" }, { "a", "b" } });
    CHECK(text == "b");
}

static void LegacyUseCommandNormalizesTargetPlaceholder()
{
    bottexts::Entry legacy = EntryOf("Using <target>", {
        { 2, "Utilisation de <target>" },
        { 3, "Benutze <target>" },
        { 4, "使用 <target>" },
        { 6, "Usando <target>" },
    });
    bottexts::NormalizeEntry("use_command", legacy);

    bottexts::Entry shipped = EntryOf("Using %target", {
        { 2, "Utilisation de %target" },
        { 3, "Benutze %target" },
        { 4, "使用 %target" },
        { 6, "Usando %target" },
    });
    bottexts::NormalizeEntry("use_command", shipped);

    bottexts::Table table;
    table["use_command"].push_back(legacy);
    table["use_command"].push_back(shipped);

    std::map<std::string, std::string> args = { { "%target", "[Hearthstone]" } };
    for (std::uint32_t rnd = 0; rnd < 4; ++rnd)
    {
        std::string const rendered = bottexts::GetBotText(table, true, "use_command", args, rnd);
        CHECK(rendered == "Using [Hearthstone]");
        CHECK(rendered.find("<target>") == std::string::npos);
    }
    CHECK(bottexts::GetBotText(table, true, "use_command", args, 0, 3) == "Benutze [Hearthstone]");

    bottexts::Entry taunt = EntryOf("Bite me, <target>!", { { 3, "Beiß mich, <target>!" } });
    bottexts::NormalizeEntry("taunt", taunt);
    CHECK(taunt.text == "Bite me, <target>!");
    CHECK(taunt.loc[3] == "Beiß mich, <target>!");
}

static void LegacyFrenchQuestNormalizesPlaceholder()
{
    bottexts::Entry french = EntryOf("I have accepted %quest", { { 2, "J’ai accepté la %quête." } });
    bottexts::NormalizeEntry("quest_accepted", french);
    CHECK(french.loc[2] == "J’ai accepté la %quest.");

    bottexts::Entry taunt = EntryOf("Bite me, <target>!", { { 2, "Va te faire voir, <target> !" } });
    bottexts::NormalizeEntry("taunt", taunt);
    CHECK(taunt.text == "Bite me, <target>!");
    CHECK(taunt.loc[2] == "Va te faire voir, <target> !");
}

static void QuestAcceptPrivacyFollowsToggle()
{
    CHECK(bottexts::QuestAcceptIsPrivate(true, true));
    CHECK(!bottexts::QuestAcceptIsPrivate(true, false));
    CHECK(!bottexts::QuestAcceptIsPrivate(false, true));
    CHECK(!bottexts::QuestAcceptIsPrivate(false, false));
}

int main()
{
    LoadedRowAnswersWithToggleOn();
    RandomPickAmongTwoRows();
    LocaleCellWinsAndEmptyFallsBack();
    PlaceholderFormIsSilentWhenOffAndFallsBackToTheNameWhenOn();
    ReplaceAllTerminates();
    ReplacePlaceholdersSkipsTheEmptyFrom();
    LegacyUseCommandNormalizesTargetPlaceholder();
    LegacyFrenchQuestNormalizesPlaceholder();
    QuestAcceptPrivacyFollowsToggle();

    if (g_fail)
    {
        std::printf("%d of %d checks FAILED\n", g_fail, g_checks);
        return 1;
    }
    std::printf("test_bot_texts_pure: %d checks passed\n", g_checks);
    return 0;
}
