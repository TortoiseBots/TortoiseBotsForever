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

    // Non-Enchanting item min level: RequiredLevel when set, else ItemLevel, clamped to 60.
    CHECK(NonEnchantingItemMinLevel(0, 0) == 0, "zero req and ilvl maps to 0");
    CHECK(NonEnchantingItemMinLevel(5, 15) == 5, "required level takes precedence over item level");
    CHECK(NonEnchantingItemMinLevel(0, 50) == 50, "item level used when required level is 0");
    CHECK(NonEnchantingItemMinLevel(0, 65) == 60, "item level above 60 clamps to 60");
    CHECK(NonEnchantingItemMinLevel(65, 70) == 60, "required level above 60 clamps to 60");

    // Excluded non-Enchanting item names.
    CHECK(IsExcludedEnchantItemName(""), "empty name excluded");
    CHECK(IsExcludedEnchantItemName("[PH] Greater Arcane Amalgamation"), "placeholder excluded");
    CHECK(IsExcludedEnchantItemName("Scroll of Enchant Cloak - Agility"), "vellum scroll excluded");
    CHECK(IsExcludedEnchantItemName("QA Enchant Test"), "QA item excluded");
    CHECK(IsExcludedEnchantItemName("Test Armor Kit"), "Test item excluded");
    CHECK(!IsExcludedEnchantItemName("Medium Armor Kit"), "Medium Armor Kit allowed");
    CHECK(!IsExcludedEnchantItemName("Sniper Scope"), "Sniper Scope allowed");
    CHECK(!IsExcludedEnchantItemName("Lesser Arcanum of Voracity"), "Arcanum allowed");

    // Unified equipment slot mask across all 12 enchantable slots.
    CHECK(EnchantEquipSlotMaskForMasks(4, 30, 1050016) ==
        ((1u << kEquipSlotChest) | (1u << kEquipSlotLegs) | (1u << kEquipSlotFeet) | (1u << kEquipSlotHands)),
        "armor kit invMask hits chest, legs, feet and hands");
    CHECK(EnchantEquipSlotMaskForMasks(4, 30, 130) ==
        ((1u << kEquipSlotHead) | (1u << kEquipSlotLegs)),
        "arcanum invMask hits head and legs");
    CHECK(EnchantEquipSlotMaskForMasks(4, 30, 8) == (1u << kEquipSlotShoulders),
        "shoulder invMask hits shoulders");
    CHECK(EnchantEquipSlotMaskForMasks(4, 1, 4) == (1u << kEquipSlotNeck),
        "neck invMask hits neck");
    CHECK(EnchantEquipSlotMaskForMasks(4, 0, 1 << 23) == (1u << kEquipSlotOffHand),
        "holdable frill invMask hits off hand");
    CHECK(EnchantEquipSlotMaskForMasks(4, 96, 0) == (1u << kEquipSlotOffHand),
        "shield spike subclass mask hits off hand");
    CHECK(EnchantEquipSlotMaskForMasks(2, 262156, 0) == (1u << kEquipSlotRanged),
        "scope ranged weapon subclass mask hits ranged");
    CHECK(EnchantEquipSlotMaskForMasks(2, 1378, 0) == (1u << kEquipSlotMainHand),
        "2H weapon subclass mask hits main hand only");
    CHECK(EnchantEquipSlotMaskForMasks(2, 354, 0) == (1u << kEquipSlotMainHand),
        "2H counterweight subclass mask hits main hand only");
    CHECK(EnchantEquipSlotMaskForMasks(2, 189939, 0) ==
        ((1u << kEquipSlotMainHand) | (1u << kEquipSlotOffHand)),
        "1H/melee weapon subclass mask hits main hand and off hand");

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

    // Quality gate: grey and white are never enchanted; green +5 margin, blue/epic +0.
    CHECK(!FallbackEnchantAllowed(1, 60, 10, 0), "grey item is never enchanted");
    CHECK(!FallbackEnchantAllowed(1, 60, 10, 1), "white item is never enchanted even at 60");
    CHECK(!FallbackEnchantAllowed(1, 10, 10, 1), "level 10 white is never enchanted");
    CHECK(!FallbackEnchantAllowedForLevel(1, 60, 10, 1), "white item refused by level gate too");
    CHECK(FallbackEnchantAllowed(125, 30, 10, 2), "level 30 green takes skill 125 (minLevel 25 + 5 <= 30)");
    CHECK(!FallbackEnchantAllowed(126, 30, 10, 2), "level 30 green refuses skill 126 (minLevel 26 + 5 > 30)");
    CHECK(FallbackEnchantAllowed(150, 30, 10, 3), "level 30 blue takes skill 150 (minLevel 30 + 0 <= 30)");
    CHECK(!FallbackEnchantAllowed(151, 30, 10, 3), "level 30 blue refuses skill 151 (minLevel 31 + 0 > 30)");
    CHECK(FallbackEnchantAllowed(275, 55, 10, 4), "level 55 epic takes skill 275");
    CHECK(FallbackEnchantAllowedForLevel(5, 10, 10, 2), "level 10 green takes minLevel 5 (Medium Armor Kit / Crude Scope)");
    CHECK(!FallbackEnchantAllowedForLevel(6, 10, 10, 2), "level 10 green refuses minLevel 6");
    CHECK(FallbackEnchantAllowedForLevel(50, 50, 10, 3), "level 50 blue takes minLevel 50 Arcanum");
    CHECK(!FallbackEnchantAllowedForLevel(50, 54, 10, 2), "level 54 green refuses minLevel 50 Arcanum");
    CHECK(FallbackEnchantAllowedForLevel(50, 55, 10, 2), "level 55 green takes minLevel 50 Arcanum");

    // Zero reqSkill / zero minLevel is skipped.
    CHECK(!FallbackEnchantAllowed(0, 55, 10, 4), "reqSkill 0 is skipped");
    CHECK(!FallbackEnchantAllowedForLevel(0, 55, 10, 4), "minLevel 0 is skipped");

    // Deterministic ranking: spec-scored > combat-fallback; score > minLevel > lower spellId.
    CHECK(!FallbackEnchantBetter(0, 200, 1000, 0, 0, 0), "zero score without combat fallback never wins");
    CHECK(FallbackEnchantBetter(10, 50, 7420, 0, 0, 0), "first positive score wins");
    CHECK(FallbackEnchantBetter(20, 50, 7420, 10, 200, 7418), "higher score beats higher skill");
    CHECK(!FallbackEnchantBetter(10, 250, 7418, 20, 50, 7420), "lower score loses to higher score");
    CHECK(FallbackEnchantBetter(20, 150, 7857, 20, 100, 7748), "equal score prefers higher skill tier");
    CHECK(!FallbackEnchantBetter(20, 100, 7748, 20, 150, 7857), "equal score rejects lower skill tier");
    CHECK(FallbackEnchantBetter(20, 150, 7420, 20, 150, 7857), "full tie prefers lower spell id");
    CHECK(!FallbackEnchantBetter(20, 150, 7857, 20, 150, 7420), "full tie rejects higher spell id");

    // Combat fallback ranking: any spec-scored enchant beats any combat-fallback enchant;
    // among combat-fallback enchants, higher minLevel wins, then lower spellId.
    CHECK(!FallbackEnchantRankBetter(0, false, 40, 13612, 0, 0, 0), "non-combat zero-score (gathering) never wins");
    CHECK(FallbackEnchantRankBetter(0, true, 14, 7771, 0, 0, 0), "first combat fallback wins when nothing scored");
    CHECK(FallbackEnchantRankBetter(0, true, 23, 13421, 0, 14, 7771), "higher-level combat fallback beats lower-level");
    CHECK(!FallbackEnchantRankBetter(0, true, 14, 7771, 0, 23, 13421), "lower-level combat fallback loses to higher-level");
    CHECK(FallbackEnchantRankBetter(1, false, 1, 2831, 0, 57, 20015), "any spec-scored enchant beats combat fallback");
    CHECK(!FallbackEnchantRankBetter(0, true, 57, 20015, 1, 1, 2831), "combat fallback never beats spec-scored");

    if (g_failures == 0)
        std::printf("test_gear_enchant_policy ok\n");
    return g_failures ? 1 : 0;
}
