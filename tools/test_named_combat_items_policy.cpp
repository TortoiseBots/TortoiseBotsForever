#include "../ai/playerbot/policy/combat/NamedCombatItemPolicy.h"

#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using namespace ai::nameditem;

int main()
{
    std::cout << "Starting TortoiseBots named combat item policy tests...\n";

    // The catalog's server ids (ItemSparse.db2): the rows must point at the real items.
    CHECK(kThistleTeaItemId == 7676);
    CHECK(kGoblinSapperChargeItemId == 10646);
    CHECK(kStoneshieldPotionItemId == 13455);
    CHECK(kFreeActionPotionItemId == 5634);
    CHECK(kGoblinRocketBootsItemId == 7189);
    CHECK(kAllianceBattleStandardItemId == 18606);
    CHECK(kHordeBattleStandardItemId == 18607);
    CHECK(kAllianceBannerNpcEntry == 14465);
    CHECK(kHordeBannerNpcEntry == 14466);
    std::cout << "  [PASS] catalog ids match the core's items\n";

    // Thistle Tea is the rogue kit's energy row and only fires at the cap.
    CHECK(ThistleTeaUseful(true, 60));
    CHECK(!ThistleTeaUseful(true, 59));
    CHECK(!ThistleTeaUseful(false, 60));   // the item allows druids too; the kit row is the rogue's
    std::cout << "  [PASS] thistle tea needs a level 60 rogue\n";

    // The sapper is a damage item: a healer never spends the GCD on it, an
    // engineer needs the item's 205 skill and enough health for the blast.
    CHECK(GoblinSapperChargeUseful(false, 205, 1001));
    CHECK(GoblinSapperChargeUseful(false, 300, 4000));
    CHECK(!GoblinSapperChargeUseful(true, 300, 4000));
    CHECK(!GoblinSapperChargeUseful(false, 204, 4000));
    CHECK(!GoblinSapperChargeUseful(false, 205, 1000));
    std::cout << "  [PASS] sapper: no healer, engineering 205, over 1000 health\n";

    // Stoneshield only while its armor buff is missing, at the item's level.
    CHECK(StoneshieldPotionUseful(46, false));
    CHECK(!StoneshieldPotionUseful(45, false));
    CHECK(!StoneshieldPotionUseful(60, true));
    std::cout << "  [PASS] stoneshield: level 46, not already buffed\n";

    // Free Action needs a player target (the class PvP row) and no buff yet.
    CHECK(FreeActionPotionUseful(20, false, true));
    CHECK(!FreeActionPotionUseful(19, false, true));
    CHECK(!FreeActionPotionUseful(60, true, true));
    CHECK(!FreeActionPotionUseful(60, false, false));
    std::cout << "  [PASS] free action: level 20, snared, on a player target\n";

    // Rocket boots are a speed item: any speed buff already running makes
    // the use a waste.
    CHECK(RocketBootsUseful(false));
    CHECK(!RocketBootsUseful(true));
    std::cout << "  [PASS] rocket boots stand down under a speed buff\n";

    // The banner is planted in a live fight at the cap, level 60.
    CHECK(BgBannerUseful(true, 60, true));
    CHECK(!BgBannerUseful(false, 60, true));
    CHECK(!BgBannerUseful(true, 59, true));
    CHECK(!BgBannerUseful(true, 60, false));
    std::cout << "  [PASS] banner: battleground, level 60, in combat\n";

    // A banner of the bot's own side already standing makes a second one a
    // waste; the other side's banner does not.
    CHECK(OwnBannerNear(true, true, false));
    CHECK(!OwnBannerNear(true, false, true));
    CHECK(OwnBannerNear(false, false, true));
    CHECK(!OwnBannerNear(false, true, false));
    std::cout << "  [PASS] only the own side's planted banner blocks the item\n";

    std::cout << "All named combat item policy tests passed.\n";
    return 0;
}
