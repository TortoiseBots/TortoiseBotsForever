// Standalone test for the two cheat settings (AiPlayerbot.BotCheats and
// AiPlayerbot.RndBotCheats) and for the item cheat's thrown-weapon gate.
//
//   g++ -std=c++17 -Wall -Wextra tools/test_cheat_mask_policy.cpp -o /tmp/test_cheat_mask_policy

#include "../runtime/policy/infra/CheatMaskPolicy.h"
#include "../runtime/policy/fieldkit/FieldKitPolicy.h"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using namespace TortoiseBots::cheatmask;

int main()
{
    std::cout << "Starting TortoiseBots cheat mask tests...\n";

    // The shipped defaults: owned bots repair and breathe, pool bots also get items.
    CHECK(ParseCheatMask("repair,breath") == (kRepair | kBreath));
    CHECK(ParseCheatMask("repair,breath,item") == (kRepair | kBreath | kItem));
    std::cout << "  [PASS] shipped default strings enable the baseline words\n";

    // Every word the baseline name table accepts, with no extras.
    CHECK(kWordCount == 12);
    CHECK(MaskForWord("taxi") == kTaxi);
    CHECK(MaskForWord("gold") == kGold);
    CHECK(MaskForWord("health") == kHealth);
    CHECK(MaskForWord("mana") == kMana);
    CHECK(MaskForWord("power") == kPower);
    CHECK(MaskForWord("item") == kItem);
    CHECK(MaskForWord("cooldown") == kCooldown);
    CHECK(MaskForWord("repair") == kRepair);
    CHECK(MaskForWord("movespeed") == kMovespeed);
    CHECK(MaskForWord("attackspeed") == kAttackSpeed);
    CHECK(MaskForWord("breath") == kBreath);
    CHECK(MaskForWord("quest") == kQuest);
    CHECK(ParseCheatMask("taxi,gold,health,mana,power,item,cooldown,repair,movespeed,attackspeed,breath,quest") ==
          (kTaxi | kGold | kHealth | kMana | kPower | kItem | kCooldown | kRepair | kMovespeed | kAttackSpeed | kBreath | kQuest));
    std::cout << "  [PASS] every baseline word maps to its own bit\n";

    // Empty disables everything; empty list items are not words; duplicates are harmless.
    CHECK(ParseCheatMask("") == kNone);
    CHECK(ParseCheatMask("repair,,breath") == (kRepair | kBreath));
    CHECK(ParseCheatMask("repair,repair") == kRepair);
    std::cout << "  [PASS] empty string disables the cheats\n";

    // An unknown word enables nothing and is reported; matching is exact and
    // `maxMask` is the enum sentinel, not a cheat.
    std::vector<std::string> unknown;
    CHECK(ParseCheatMask("bogus,repair", &unknown) == kRepair);
    CHECK(unknown.size() == 1 && unknown[0] == "bogus");
    unknown.clear();
    CHECK(ParseCheatMask("maxMask,Repair, repair", &unknown) == kNone);
    CHECK(unknown.size() == 3 && unknown[0] == "maxMask" && unknown[1] == "Repair" && unknown[2] == " repair");
    std::cout << "  [PASS] unknown words enable nothing and are reported\n";

    // The item cheat's thrown weapon goes only to a random-pool rogue or
    // warrior; hunters keep ammo, and owned bots keep their own weapon.
    CHECK(TortoiseBots::fieldkit::ItemCheatSeedsThrown(TortoiseBots::fieldkit::kClassRogue, true, true));
    CHECK(TortoiseBots::fieldkit::ItemCheatSeedsThrown(TortoiseBots::fieldkit::kClassWarrior, true, true));
    CHECK(!TortoiseBots::fieldkit::ItemCheatSeedsThrown(TortoiseBots::fieldkit::kClassHunter, true, true));
    CHECK(!TortoiseBots::fieldkit::ItemCheatSeedsThrown(TortoiseBots::fieldkit::kClassMage, true, true));
    CHECK(!TortoiseBots::fieldkit::ItemCheatSeedsThrown(TortoiseBots::fieldkit::kClassRogue, false, true));
    CHECK(!TortoiseBots::fieldkit::ItemCheatSeedsThrown(TortoiseBots::fieldkit::kClassRogue, true, false));
    CHECK(TortoiseBots::fieldkit::ThrownForLevel(1) == 2947);
    CHECK(TortoiseBots::fieldkit::ThrownForLevel(10) == 2946);
    CHECK(TortoiseBots::fieldkit::ThrownForLevel(22) == 3108);
    CHECK(TortoiseBots::fieldkit::ThrownForLevel(60) == 20814);
    std::cout << "  [PASS] thrown weapon follows class, pool and item-cheat gates\n";

    std::cout << "All cheat mask checks PASSED!\n";
    return 0;
}
