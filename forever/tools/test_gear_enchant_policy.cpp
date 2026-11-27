// Standalone test for forever/src/host/gear/TbGearEnchantPure.h: the below-60
// (and no-rule fallback) permanent enchant selection rules for seeded and
// regeared bot kits.
// Build & run:
//   g++ -std=c++17 -Iforever/src -I. -Wall -Wextra -Werror forever/tools/test_gear_enchant_policy.cpp -o /tmp/test_gear_enchant_policy && /tmp/test_gear_enchant_policy

#include "host/gear/TbGearEnchantPure.h"

#include <cstdio>

namespace
{

int g_failures = 0;

#define CHECK(cond, msg)                                                  \
    do                                                                    \
    {                                                                     \
        if (!(cond))                                                      \
        {                                                                 \
            std::printf("FAIL: %s (%s:%d)\n", (msg), __FILE__, __LINE__); \
            ++g_failures;                                                 \
        }                                                                 \
    } while (0)

} // namespace

int main()
{
    using namespace TortoiseBots::gear;
    using TortoiseBots::GuildOrders::EnchantSlot;

    // Skill-to-level conversion: ceil(reqSkill / 5), clamped at 60, 0 -> 0.
    CHECK(EnchantMinLevelForSkill(0) == 0, "zero skill maps to level 0");
    CHECK(EnchantMinLevelForSkill(1) == 1, "skill 1 maps to level 1");
    CHECK(EnchantMinLevelForSkill(5) == 1, "skill 5 maps to level 1");
    CHECK(EnchantMinLevelForSkill(6) == 2, "skill 6 maps to level 2");
    CHECK(EnchantMinLevelForSkill(75) == 15, "skill 75 maps to level 15");
    CHECK(EnchantMinLevelForSkill(150) == 30, "skill 150 maps to level 30");
    CHECK(EnchantMinLevelForSkill(225) == 45, "skill 225 maps to level 45");
    CHECK(EnchantMinLevelForSkill(300) == 60, "skill 300 maps to level 60");
    CHECK(EnchantMinLevelForSkill(350) == 60, "skill above 300 clamps to 60");

    // Slot matching covers all eight EnchantSlot values and rejects others.
    CHECK(EnchantSlotMatchesEquipSlot(EnchantSlot::Chest, kEquipSlotChest), "chest matches chest");
    CHECK(!EnchantSlotMatchesEquipSlot(EnchantSlot::Chest, kEquipSlotFeet), "chest rejects feet");
    CHECK(EnchantSlotMatchesEquipSlot(EnchantSlot::Boots, kEquipSlotFeet), "boots match feet");
    CHECK(EnchantSlotMatchesEquipSlot(EnchantSlot::Bracer, kEquipSlotWrists), "bracer matches wrists");
    CHECK(EnchantSlotMatchesEquipSlot(EnchantSlot::Gloves, kEquipSlotHands), "gloves match hands");
    CHECK(EnchantSlotMatchesEquipSlot(EnchantSlot::Cloak, kEquipSlotBack), "cloak matches back");
    CHECK(EnchantSlotMatchesEquipSlot(EnchantSlot::Shield, kEquipSlotOffHand), "shield matches offhand");
    CHECK(!EnchantSlotMatchesEquipSlot(EnchantSlot::Shield, kEquipSlotMainHand), "shield rejects mainhand");
    CHECK(EnchantSlotMatchesEquipSlot(EnchantSlot::Weapon, kEquipSlotMainHand), "weapon matches mainhand");
    CHECK(EnchantSlotMatchesEquipSlot(EnchantSlot::Weapon, kEquipSlotOffHand), "weapon matches offhand");
    CHECK(EnchantSlotMatchesEquipSlot(EnchantSlot::TwoHandWeapon, kEquipSlotMainHand), "2h matches mainhand");
    CHECK(!EnchantSlotMatchesEquipSlot(EnchantSlot::TwoHandWeapon, kEquipSlotOffHand), "2h rejects offhand");
    CHECK(!EnchantSlotMatchesEquipSlot(EnchantSlot::Unknown, kEquipSlotChest), "unknown matches nothing");

    // Min bot level gate (default 10).
    CHECK(!FallbackEnchantAllowed(1, 9, 10, 2), "level 9 below minEnchantingBotLevel 10 is refused");
    CHECK(FallbackEnchantAllowed(1, 10, 10, 2), "level 10 green takes skill-1 enchant");
    CHECK(FallbackEnchantAllowed(25, 10, 10, 2), "level 10 green takes skill-25 (minLevel 5 + margin 5 = 10)");
    CHECK(!FallbackEnchantAllowed(26, 10, 10, 2), "level 10 green refuses skill-26 (minLevel 6 + margin 5 = 11)");

    // Quality margins: grey refused, white +10, green +5, blue/epic +0.
    CHECK(!FallbackEnchantAllowed(1, 60, 10, 0), "grey item is never enchanted");
    CHECK(!FallbackEnchantAllowed(1, 10, 10, 1), "level 10 white refuses minLevel 1 (1 + 10 > 10)");
    CHECK(FallbackEnchantAllowed(1, 11, 10, 1), "level 11 white takes minLevel 1 (1 + 10 <= 11)");
    CHECK(FallbackEnchantAllowed(100, 30, 10, 1), "level 30 white takes skill 100 (minLevel 20 + 10 <= 30)");
    CHECK(!FallbackEnchantAllowed(101, 30, 10, 1), "level 30 white refuses skill 101 (minLevel 21 + 10 > 30)");
    CHECK(FallbackEnchantAllowed(125, 30, 10, 2), "level 30 green takes skill 125 (minLevel 25 + 5 <= 30)");
    CHECK(!FallbackEnchantAllowed(126, 30, 10, 2), "level 30 green refuses skill 126 (minLevel 26 + 5 > 30)");
    CHECK(FallbackEnchantAllowed(150, 30, 10, 3), "level 30 blue takes skill 150 (minLevel 30 + 0 <= 30)");
    CHECK(!FallbackEnchantAllowed(151, 30, 10, 3), "level 30 blue refuses skill 151 (minLevel 31 + 0 > 30)");
    CHECK(FallbackEnchantAllowed(275, 55, 10, 4), "level 55 epic takes skill 275");

    // Zero reqSkill (reputation / raid rewards with no trainer or recipe rank) is skipped.
    CHECK(!FallbackEnchantAllowed(0, 55, 10, 4), "reqSkill 0 (raid/rep) is skipped");

    // Deterministic ranking: score > reqSkill > lower spellId; score 0 never wins.
    CHECK(!FallbackEnchantBetter(0, 200, 1000, 0, 0, 0), "zero score never wins");
    CHECK(FallbackEnchantBetter(10, 50, 7420, 0, 0, 0), "first positive score wins");
    CHECK(FallbackEnchantBetter(20, 50, 7420, 10, 200, 7418), "higher score beats higher skill");
    CHECK(!FallbackEnchantBetter(10, 250, 7418, 20, 50, 7420), "lower score loses to higher score");
    CHECK(FallbackEnchantBetter(20, 150, 7857, 20, 100, 7748), "equal score prefers higher skill tier");
    CHECK(!FallbackEnchantBetter(20, 100, 7748, 20, 150, 7857), "equal score rejects lower skill tier");
    CHECK(FallbackEnchantBetter(20, 150, 7420, 20, 150, 7857), "full tie prefers lower spell id");
    CHECK(!FallbackEnchantBetter(20, 150, 7857, 20, 150, 7420), "full tie rejects higher spell id");

    if (g_failures == 0)
        std::printf("test_gear_enchant_policy ok\n");
    return g_failures ? 1 : 0;
}
