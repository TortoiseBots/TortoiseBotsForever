// Standalone test of the core-free bot text lookup, fallback and placeholder rules (#43):
// forever/src/host/TbTextPure.h and forever/src/host/TbTextCatalog.h.
//
//   g++ -std=c++17 -O1 -Wall -Wextra -I. -Iforever/src forever/tools/test_text_pure.cpp -o /tmp/test_text_pure && /tmp/test_text_pure

#include "host/TbTextCatalog.h"
#include "host/TbTextPure.h"
#include "host/TbQuestOfferPure.h"

#include <cstdint>
#include <cstdio>
#include <iterator>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace tbtext = TortoiseBots::tbtext;

static int g_checks = 0;
static int g_fail = 0;

#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static std::set<int> PlaceholdersOf(std::string_view text)
{
    std::set<int> out;
    for (std::size_t i = 0; i + 2 < text.size(); ++i)
    {
        if (text[i] == '{' && text[i + 1] >= '1' && text[i + 1] <= '9' && text[i + 2] == '}')
            out.insert(text[i + 1] - '0');
    }
    return out;
}

static void DeDeGetsGerman()
{
    tbtext::TextRow const* row = tbtext::Find(tbtext::kTextRows, std::size(tbtext::kTextRows), "hello");
    CHECK(row != nullptr);
    if (!row)
        return;
    CHECK(tbtext::Pick(*row, 3) == "Hallo");
    CHECK(tbtext::Pick(*row, 2) == "Salut!");
    CHECK(tbtext::Pick(*row, 4) == "\xE4\xBD\xA0\xE5\xA5\xBD\xEF\xBC\x81");
    CHECK(tbtext::Pick(*row, 6) == "Hola");
    CHECK(tbtext::Pick(*row, 8) == "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82");
}

static void MissingCellFallsBackToEnglish()
{
    // Synthetic row: the shipped catalog has every locale filled, so the fallback is pinned on a local one.
    tbtext::TextRow const row = { "synthetic", { "Hello", "", "", "", "", "", "", "", "", "", "", "" } };
    CHECK(tbtext::Pick(row, 1) == "Hello");
    CHECK(tbtext::Pick(row, 10) == "Hello");
    CHECK(tbtext::Pick(row, 11) == "Hello");
}

static void EsMxFallsBackToEsEs()
{
    tbtext::TextRow const* row = tbtext::Find(tbtext::kTextRows, std::size(tbtext::kTextRows), "hello");
    CHECK(row != nullptr);
    if (!row)
        return;
    CHECK(tbtext::Pick(*row, 7) == "Hola");
    // zhTW (5) falls back to zhCN (4).
    CHECK(tbtext::Pick(*row, 5) == "\xE4\xBD\xA0\xE5\xA5\xBD\xEF\xBC\x81");
}

static void NoneAndOutOfRangeAreEnglish()
{
    tbtext::TextRow const* row = tbtext::Find(tbtext::kTextRows, std::size(tbtext::kTextRows), "hello");
    CHECK(row != nullptr);
    if (!row)
        return;
    CHECK(tbtext::Pick(*row, 9) == "Hello");
    CHECK(tbtext::Pick(*row, 12) == "Hello");
    CHECK(tbtext::Pick(*row, 255) == "Hello");

    CHECK(std::string_view(tbtext::LocaleTag(0)) == "enUS");
    CHECK(std::string_view(tbtext::LocaleTag(3)) == "deDE");
    CHECK(std::string_view(tbtext::LocaleTag(9)) == "none");
    CHECK(std::string_view(tbtext::LocaleTag(11)) == "itIT");
    CHECK(std::string_view(tbtext::LocaleTag(12)) == "enUS");
    CHECK(std::string_view(tbtext::LocaleTag(255)) == "enUS");
}

static void FillReplacesNumberedArgs()
{
    CHECK(tbtext::Fill("a {1} b {2} {1}", { "x", "y" }) == "a x b y x");
    CHECK(tbtext::Fill("a {1} b {3}", { "x", "y" }) == "a x b {3}");
    CHECK(tbtext::Fill("plain", {}) == "plain");
    // Single-pass: an argument containing {2} is not re-expanded.
    CHECK(tbtext::Fill("{1} and {2}", { "{2}", "two" }) == "{2} and two");
}

static void UnknownKeyIsNull()
{
    CHECK(tbtext::Find(tbtext::kTextRows, std::size(tbtext::kTextRows), "nope") == nullptr);
    CHECK(tbtext::Find(tbtext::kTextRows, std::size(tbtext::kTextRows), "") == nullptr);
}

static void CatalogRowsAreSound()
{
    std::set<std::string_view> seenKeys;
    for (tbtext::TextRow const& row : tbtext::kTextRows)
    {
        CHECK(row.key != nullptr);
        if (!row.key)
            continue;
        std::string_view const key(row.key);
        CHECK(!key.empty());
        CHECK(seenKeys.insert(key).second);

        CHECK(row.cell[0] != nullptr && std::string_view(row.cell[0]).size() > 0);
        CHECK(row.cell[9] != nullptr && std::string_view(row.cell[9]).empty());

        std::set<int> const expectedArgs = row.cell[0] ? PlaceholdersOf(row.cell[0]) : std::set<int>{};
        for (int loc = 0; loc < 12; ++loc)
        {
            CHECK(row.cell[loc] != nullptr);
            if (!row.cell[loc])
                continue;
            std::string_view const val(row.cell[loc]);
            CHECK(val.size() <= 200);
            CHECK(val.find('\t') == std::string_view::npos);
            CHECK(val.find('\n') == std::string_view::npos);
            CHECK(val.find('\r') == std::string_view::npos);
            if (!val.empty())
                CHECK(PlaceholdersOf(val) == expectedArgs);
        }
    }
}

static void QuestLinesMatchThePureHeader()
{
    tbtext::TextRow const* offer = tbtext::Find(tbtext::kTextRows, std::size(tbtext::kTextRows), "tb_quest_offer");
    CHECK(offer != nullptr);
    if (offer)
    {
        std::string const filled = tbtext::Fill(tbtext::Pick(*offer, 0), { "Kobold Vermin" });
        // #42's opt-out tail has not landed on TbQuestOfferPure.h yet, so compare against the spec's literal string.
        CHECK(filled == "We're both after Kobold Vermin. Want to group up? (.bot offers off stops these)");
    }

    tbtext::TextRow const* release = tbtext::Find(tbtext::kTextRows, std::size(tbtext::kTextRows), "tb_quest_release");
    CHECK(release != nullptr);
    if (release)
        CHECK(tbtext::Pick(*release, 0) == tbhost::quest_offer::kReleaseLine);
}

int main()
{
    DeDeGetsGerman();
    MissingCellFallsBackToEnglish();
    EsMxFallsBackToEsEs();
    NoneAndOutOfRangeAreEnglish();
    FillReplacesNumberedArgs();
    UnknownKeyIsNull();
    CatalogRowsAreSound();
    QuestLinesMatchThePureHeader();

    if (g_fail)
    {
        std::printf("%d of %d checks FAILED\n", g_fail, g_checks);
        return 1;
    }
    std::printf("test_text_pure: %d checks passed\n", g_checks);
    return 0;
}
