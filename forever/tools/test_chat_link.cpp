// S1-R1: the chat link parser of the port, core-free (forever/src/compat/TbChatLinkPure.h).
//   g++ -std=c++17 -Wall -Wextra -I. forever/tools/test_chat_link.cpp -o /tmp/t && /tmp/t
//
// The first case is the bug: the port read the modern item link's field 3 (a gem) as 1.12's random property, so
// `|cnIQ4:|Hitem:19019::3:...` named item 19019 with a random property of 3 instead of none.
#include "forever/src/compat/TbChatLinkPure.h"

#include <cstdio>
#include <set>
#include <string>
#include <vector>

using namespace TortoiseBots::chatlink;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); ++failures; } } while (0)

int main()
{
    // The modern item link: field 3 is a gem, and the port has no random property, so the qualifier is id:enchant:0.
    std::string const thunderfury = "|cnIQ4:|Hitem:19019::3::::::60:::::::::|h[Thunderfury]|h|r";
    CHECK(LegacyItemQualifier("19019::3::::::60:::::::::") == "19019:0:0");

    // The 1.12 layouts pass unchanged: 3 or 4 fields, the third one the random property.
    CHECK(LegacyItemQualifier("19019:0:0") == "19019:0:0");
    CHECK(LegacyItemQualifier("2512:0:0:0") == "2512:0:0:0");
    CHECK(ItemQualifiers("|cffffffff|Hitem:2512:0:0:0|h[Rough Arrow]|h|r").size() == 1);
    CHECK(ItemQualifiers("|cffffffff|Hitem:2512:0:0:0|h[Rough Arrow]|h|r")[0] == "2512:0:0:0");
    // An enchantment survives the normalization; an empty one is 0.
    CHECK(LegacyItemQualifier("19019:1234:3:::::::60:::::::::") == "19019:1234:0");

    // Quest links, bare numbers and nothing.
    CHECK(QuestId("|cffffff00|Hquest:783:1:1:60|h[A Threat Within]|h|r") == 783);
    CHECK(QuestId("783") == 783);
    CHECK(QuestId("  783\t") == 783);
    CHECK(QuestId("abc") == 0);
    CHECK(QuestId("|Hquest:|h") == 0);
    CHECK(QuestId("0") == 0);
    CHECK(QuestId("1234567890") == 0);          // 10 digits are not an id
    // The first link wins, and a `|H` with another tag is not this one.
    CHECK(QuestId("|Hquest:111:1|h[A]|h and |Hquest:222:1|h[B]|h") == 111);
    CHECK(QuestId("|Hitem:19019:0:0:0|h[T]|h") == 0);

    // Spell links: spell, then the enchant recipe, else a bare number. A talent (its RankID lookup is not ported) and a trade link are 0.
    CHECK(SpellId("|cff71d5ff|Hspell:585:0|h[Smite]|h|r") == 585);
    CHECK(SpellId("|cffffd000|Henchant:3919|h[Engineering: Rough Dynamite]|h|r") == 3919);
    CHECK(SpellId("585") == 585);
    CHECK(SpellId("|cff4e96f7|Htalent:2232:-1|h[Taste for Blood]|h|r") == 0);
    CHECK(SpellId("|cff71d5ff|Htrade:51304:0|h[T]|h|r") == 0);
    CHECK(SpellId("|Hspell:|h") == 0);
    CHECK(SpellId("smite") == 0);
    // A spell link beats an enchant link that comes first? No: each tag is searched on its own, and `spell` is asked first.
    CHECK(SpellId("|Henchant:7418|h[E]|h |Hspell:585|h[S]|h") == 585);

    // Every item id, once each, and not the id of another tag (`|Hitemset:` is not `|Hitem:`).
    std::string const two = "|cffffffff|Hitem:2512:0:0:0|h[Rough Arrow]|h|r and |cnIQ4:|Hitem:19019::3:0:0:0:0:60:0:0:0:0:0|h[Thunderfury]|h|r";
    CHECK(AllIds(two, "item") == (std::set<std::uint32_t>{2512, 19019}));
    CHECK(AllIds("|Hitem:2512:0:0:0|h and |Hitem:2512:0:0:0|h", "item") == (std::set<std::uint32_t>{2512}));
    CHECK(AllIds("|Hitemset:1|h", "item").empty());
    CHECK(AllIds("no links here", "item").empty());

    // The qualifier list in the order written, and the reply's two lists agree on which links they read.
    std::vector<std::string> const quals = ItemQualifiers(thunderfury + " " + "|cffffffff|Hitem:2512:0:0:0|h[Rough Arrow]|h|r");
    CHECK(quals.size() == 2);
    CHECK(quals.size() == 2 && quals[0] == "19019::3::::::60:::::::::" && quals[1] == "2512:0:0:0");
    CHECK(ItemQualifiers("|Hitem:19019|h").size() == 1);   // an unterminated qualifier runs to the end of the text: no '|' to stop at
    CHECK(ItemQualifiers("|Hitem:19019:0:0:0|h").size() == 1);
    CHECK(ItemQualifiers("nothing").empty());
    CHECK(LinkId("|Hitem:19019:0:0:0|h[T]|h", "item") == 19019);
    CHECK(LinkId("|Hitemset:1|h", "item") == 0);

    if (failures)
        return 1;
    std::printf("RESULT: PASS (test_chat_link)\n");
    return 0;
}
