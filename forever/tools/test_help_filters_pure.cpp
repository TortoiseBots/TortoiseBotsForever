// The core-free half of the help topics and the chat filter chain (#305 R2). Build and run:
//   g++ -std=c++17 -O1 -Wall -Wextra -I. -Iforever/src forever/tools/test_help_filters_pure.cpp -o /tmp/test_help_filters_pure && /tmp/test_help_filters_pure
#include "host/chat/TbChatFilterPure.h"
#include "host/text/TbHelpTextsPure.h"

#include <cstdio>
#include <string>
#include <vector>

namespace
{
int g_checks = 0;
int g_failed = 0;

void Check(bool ok, char const* what)
{
    ++g_checks;
    if (!ok)
    {
        ++g_failed;
        std::printf("FAIL %s\n", what);
    }
}

using namespace TortoiseBots;

void TestReplaceAll()
{
    std::string text = "a-b-c";
    helptexts::ReplaceAll(text, "-", "+");
    Check(text == "a+b+c", "ReplaceAll replaces every occurrence");
    helptexts::ReplaceAll(text, "", "x");
    Check(text == "a+b+c", "ReplaceAll ignores an empty search text");
    text = "x";
    helptexts::ReplaceAll(text, "x", "yx");
    Check(text == "yx", "ReplaceAll terminates when the replacement carries the search text");
    text = "abc";
    helptexts::ReplaceAll(text, "abc", "");
    Check(text.empty(), "ReplaceAll drops the found text");
}

void TestMakeList()
{
    std::vector<std::string> const parts{ "a", "b", "c" };
    Check(helptexts::MakeList(parts) == "a b c ", "MakeList joins the parts and keeps the donor's trailing space");
    Check(helptexts::MakeList({}) == "", "MakeList of no parts is empty");
    Check(helptexts::MakeList(parts, "[<part>]", 5) == "[a] [b]\n[c] ",
        "MakeList wraps on the raw part length, the donor's rule");
    std::vector<std::string> const wide{ "aaa", "bbb" };
    Check(helptexts::MakeList(wide, "<part>", 5) == "aaa\nbbb ", "MakeList wraps at maxLength");
    std::vector<std::string> const longPart{ "abcdefgh" };
    Check(helptexts::MakeList(longPart, "<part>", 3) == "abcdefgh ", "MakeList keeps a part that alone fills a line");
}

void TestFormatLinks()
{
    auto make = [](char kind, std::string const& code, std::string const& name)
    {
        return std::string("<") + kind + ":" + code + ":" + name + ">";
    };

    std::string text = "[h:class|classes]";
    helptexts::FormatLinks(text, make);
    Check(text == "<h:class:classes:classes>", "a help link without a colon gains the name as its subject");

    text = "[h:chatfilter:class|class]";
    helptexts::FormatLinks(text, make);
    Check(text == "<h:chatfilter:class:class>", "a help link keeps a code that has its own colon");

    text = "[c:follow|follow]";
    helptexts::FormatLinks(text, make);
    Check(text == "<c:follow:follow>", "a command link is formatted");

    text = "The [h:help:filters|filters] and [c:follow|follow]";
    helptexts::FormatLinks(text, make);
    Check(text == "The <h:help:filters:filters> and <c:follow:follow>", "both link kinds in one text");

    text = "unchanged [h:broken]";
    helptexts::FormatLinks(text, make);
    Check(text == "unchanged [h:broken]", "a link with no bar is left as it is");

    text = "[h:class|classes";
    helptexts::FormatLinks(text, make);
    Check(text == "[h:class|classes", "a link with no closing bracket is left as it is");

    text = "[h:one|1] [h:two|2]";
    helptexts::FormatLinks(text, make);
    Check(text == "<h:one:1:1> <h:two:2:2>", "two help links are both formatted");
}

void TestStrip()
{
    using chatfilter::Strip;
    Check(Strip("follow", "") == "follow", "a line without @ is the line");
    Check(Strip("@warrior follow", "") == "follow", "the base strip removes the filter word");
    Check(Strip("@warrior @level 10 follow", "") == "@level 10 follow", "the filter leaves a second filter in front");
    Check(Strip("@warrior", "") == "@warrior", "a filter with no command is left whole");
    Check(Strip("@dun morogh follow", "@dun morogh") == "follow", "an explicit filter strips its own value");
    Check(Strip("@dun morogh follow", "@elwynn") == "@dun morogh follow", "a filter that is not in the line changes nothing");
}

void TestParseRange()
{
    using chatfilter::ParseRange;
    auto r = ParseRange("60");
    Check(r.ok && r.from == 60 && r.to == 60, "a single number is a one-value range");
    r = ParseRange("10-20");
    Check(r.ok && r.from == 10 && r.to == 20, "a dash range");
    Check(!ParseRange("warrior").ok, "a word is no range");
    Check(!ParseRange("10-").ok, "a range with no upper value is refused");
    Check(!ParseRange("").ok, "an empty value is no range");
    Check(!ParseRange("12345678901").ok, "an overflowing value is no range");
    r = ParseRange("007");
    Check(r.ok && r.from == 7 && r.to == 7, "leading zeroes are the same number");
}

void TestGearTier()
{
    using chatfilter::GearTier;
    Check(GearTier(65) == 1, "gear tier 1");
    Check(GearTier(60) == 0, "gear score 60 is in no tier");
    Check(GearTier(70) == 0, "gear score 70 is in no tier");
    Check(GearTier(71) == 2 && GearTier(76) == 2, "gear tier 2");
    Check(GearTier(77) == 3 && GearTier(99) == 3, "gear tier 3");
    Check(GearTier(100) == 0, "gear score 100 is in no tier");
    Check(GearTier(232) == 8, "the overlapping 232 belongs to tier 8");
    Check(GearTier(233) == 9 && GearTier(245) == 9, "gear tier 9");
    Check(GearTier(251) == 10 && GearTier(277) == 10, "gear tier 10");
    Check(GearTier(278) == 0, "gear score 278 is in no tier");
}

void TestLinkTailAndQuestNumber()
{
    std::string rest;
    Check(chatfilter::AfterLink("@use=[link]|r follow", rest) && rest == "follow", "the command after a link");
    Check(!chatfilter::AfterLink("@use=[link] follow", rest), "a link with no end has no command tail");

    std::uint32_t id = 0;
    Check(chatfilter::QuestNumber("123 follow", id) && id == 123, "the quest id in front of a command");
    Check(chatfilter::QuestNumber("123", id) && id == 123, "the quest id alone");
    Check(!chatfilter::QuestNumber("abc follow", id), "a word is no quest id");
    Check(!chatfilter::QuestNumber("", id), "an empty value is no quest id");
}

void TestNameMatches()
{
    Check(helptexts::NameMatches("chatfilter:class", "class"), "a topic name matches a word anywhere");
    Check(!helptexts::NameMatches("help:main", "class"), "a topic name that does not carry the word");
}
} // namespace

int main()
{
    TestReplaceAll();
    TestMakeList();
    TestFormatLinks();
    TestStrip();
    TestParseRange();
    TestGearTier();
    TestLinkTailAndQuestNumber();
    TestNameMatches();
    std::printf("test_help_filters_pure: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed == 0 ? 0 : 1;
}
