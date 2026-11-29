// Standalone test for forever/src/host/cmd/TbOutfitCommandPure.h (the `outfit` whisper word's parser, TBF #623).
// No core, no DB: feeds the policy plain command lines.
// g++ -std=c++17 -Wall -Wextra -pedantic -I. tools/test_outfit_command.cpp
#include "../forever/src/host/cmd/TbOutfitCommandPure.h"

#include <cstdio>
#include <string>

using TortoiseBots::outfit::Command;
using TortoiseBots::outfit::Parse;
using TortoiseBots::outfit::Verb;

static int failures = 0;

static void Check(char const* line, Verb verb, std::string const& name, std::string const& items)
{
    Command const command = Parse(line);
    if (command.verb == verb && command.name == name && command.items == items)
        return;
    ++failures;
    std::printf("FAIL \"%s\": got verb=%d name=\"%s\" items=\"%s\"\n",
        line, static_cast<int>(command.verb), command.name.c_str(), command.items.c_str());
}

int main()
{
    // Nothing typed: print the usage lines.
    Check("", Verb::Usage, "", "");
    Check("   \t ", Verb::Usage, "", "");

    // Listing.
    Check("?", Verb::List, "", "");
    Check("list", Verb::List, "", "");

    // The ticket's first form: a bare name wears the saved set.
    Check("raid", Verb::Equip, "raid", "");
    Check("  raid  ", Verb::Equip, "raid", "");
    Check("raid equip", Verb::Equip, "raid", "");
    Check("raid   equip   ", Verb::Equip, "raid", "");

    // Save a named set from links or names (the text is handed to the item parser untouched, spaces and all).
    Check("raid 10001 10002", Verb::Add, "raid", "10001 10002");
    Check("raid |cffa335ee|Hitem:19019:0:0:0|h[Thunderfury, Blessed Blade of the Windseeker]|h|r",
        Verb::Add, "raid", "|cffa335ee|Hitem:19019:0:0:0|h[Thunderfury, Blessed Blade of the Windseeker]|h|r");
    Check("raid   Grey Vest  ", Verb::Add, "raid", "Grey Vest");

    // Remove items from a set.
    Check("raid -10001", Verb::Remove, "raid", "10001");
    Check("raid - 10001 10002", Verb::Remove, "raid", "10001 10002");
    Check("raid -[Cloth Vest]", Verb::Remove, "raid", "[Cloth Vest]");

    // The other TB verbs.
    Check("raid replace", Verb::Replace, "raid", "");
    Check("raid reset", Verb::Reset, "raid", "");
    Check("raid update", Verb::Update, "raid", "");

    // The stored `name=id,id` form (what `outfit list` prints) saves directly.
    Check("raid=10001,10002", Verb::Save, "raid", "10001,10002");
    Check("raid=10001,10002,10003", Verb::Save, "raid", "10001,10002,10003");
    Check("raid=1", Verb::Save, "raid", "1");
    Check("raid=", Verb::Save, "raid", "");
    Check("  raid = 10001 ", Verb::Save, "raid", "10001");

    // A line with no set name saves nothing (and is not read as a set literally named "=...").
    Check("=10001", Verb::Usage, "", "");
    Check("=10001,10002", Verb::Usage, "", "");

    // A set name cannot be empty, and a name is the first token: the rest is items.
    Check(" 10001 10002", Verb::Add, "10001", "10002");

    // A word that only looks like a verb is an item name.
    Check("raid equip me", Verb::Add, "raid", "equip me");
    Check("raid -", Verb::Remove, "raid", "");

    if (failures)
    {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("outfit command parser: all checks passed\n");
    return 0;
}
