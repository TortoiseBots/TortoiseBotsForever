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

    // Three-class classification: Base, Premium, HireTier.
    CHECK(ClassifyEnchantSpell(13898) == EnchantClass::Base, "Fiery Weapon is Base");
    CHECK(ClassifyEnchantSpell(13943) == EnchantClass::Base, "Greater Striking is Base");
    CHECK(ClassifyEnchantSpell(13937) == EnchantClass::Base, "Greater Impact is Base");
    CHECK(ClassifyEnchantSpell(13693) == EnchantClass::Base, "Striking is Base");
    CHECK(ClassifyEnchantSpell(13695) == EnchantClass::Base, "Impact is Base");
    CHECK(ClassifyEnchantSpell(1248805) == EnchantClass::Base, "Revelation is Base");
    CHECK(ClassifyEnchantSpell(1248757) == EnchantClass::Base, "Insight is Base");
    CHECK(ClassifyEnchantSpell(15389) == EnchantClass::Base, "Lesser Arcanum of Constitution is Base");

    CHECK(ClassifyEnchantSpell(20034) == EnchantClass::Premium, "Crusader is Premium");
    CHECK(ClassifyEnchantSpell(1231128) == EnchantClass::HireTier, "Grand Crusader is HireTier (and Premium)");
    CHECK(IsPremiumEnchantSpell(1231128), "Grand Crusader is also Premium");
    CHECK(ClassifyEnchantSpell(1249019) == EnchantClass::Premium, "Forever Necklace Strength is Premium");
    CHECK(ClassifyEnchantSpell(1219579) == EnchantClass::Premium, "Forever Off-Hand Wisdom is Premium");
    CHECK(ClassifyEnchantSpell(1254767) == EnchantClass::Base, "Mystic Thick Armor Kit is Base");
    CHECK(ClassifyEnchantSpell(1254770) == EnchantClass::Premium, "Mystic Rugged Armor Kit is Premium");
    CHECK(ClassifyEnchantSpell(1306907) == EnchantClass::HireTier, "Wild Leather Armor Kit is HireTier");
    CHECK(ClassifyEnchantSpell(1307050) == EnchantClass::HireTier, "SAF-T Ultra Precision Scope is HireTier");
    CHECK(ClassifyEnchantSpell(1219580) == EnchantClass::HireTier, "2H Spellblasting (+65 SP) is HireTier");
    CHECK(ClassifyEnchantSpell(1248640) == EnchantClass::HireTier, "Gloves Superior Strength (+15 Str) is HireTier");
    CHECK(ClassifyEnchantSpell(20032) == EnchantClass::Premium, "Lifestealing is Premium");
    CHECK(ClassifyEnchantSpell(20033) == EnchantClass::Premium, "Unholy Weapon is Premium");
    CHECK(ClassifyEnchantSpell(20031) == EnchantClass::Premium, "Superior Striking is Premium");
    CHECK(ClassifyEnchantSpell(20030) == EnchantClass::Premium, "Superior Impact is Premium");
    CHECK(ClassifyEnchantSpell(20025) == EnchantClass::Premium, "Chest Greater Stats is Premium");
    CHECK(ClassifyEnchantSpell(20011) == EnchantClass::Premium, "Bracer Superior Stamina is Premium");
    CHECK(ClassifyEnchantSpell(1219587) == EnchantClass::Premium, "Cloak Agility is Premium");

    CHECK(ClassifyEnchantSpell(22599) == EnchantClass::HireTier, "Chromatic Mantle of the Dawn is HireTier");
    CHECK(ClassifyEnchantSpell(24149) == EnchantClass::HireTier, "Presence of Might (ZG) is HireTier");
    CHECK(ClassifyEnchantSpell(24422) == EnchantClass::HireTier, "Zandalar Signet of Might is HireTier");
    CHECK(ClassifyEnchantSpell(22749) == EnchantClass::HireTier, "Weapon Spell Power (MC) is HireTier");
    CHECK(ClassifyEnchantSpell(23800) == EnchantClass::HireTier, "Weapon Agility (Timbermaw) is HireTier");
    CHECK(ClassifyEnchantSpell(25072) == EnchantClass::HireTier, "Gloves Threat (AQ40) is HireTier");
    CHECK(ClassifyEnchantSpell(29467) == EnchantClass::HireTier, "Power of the Scourge (Naxx) is HireTier");
    CHECK(ClassifyEnchantSpell(29483) == EnchantClass::HireTier, "Might of the Scourge (Naxx) is HireTier");
    CHECK(ClassifyEnchantSpell(999999, 999) == EnchantClass::HireTier, "unknown faction item is HireTier");

    // Required hire tier mapping per raid/reputation.
    CHECK(EnchantRequiredHireTier(13898) == 0, "Fiery Weapon requires tier 0");
    CHECK(EnchantRequiredHireTier(20034) == 0, "Crusader requires tier 0");
    CHECK(EnchantRequiredHireTier(22599) == 1, "Argent Dawn mantle requires tier 1 (Pre-raid)");
    CHECK(EnchantRequiredHireTier(460963) == 1, "Forever Blessed Flame Mantle of the Dawn requires tier 1");
    CHECK(EnchantRequiredHireTier(468373) == 2, "Forever copy of a ZG arcanum requires tier 2");
    CHECK(EnchantRequiredHireTier(1219511) == 6, "Forever copy of a Scourge shoulder enchant requires tier 6");
    CHECK(EnchantRequiredHireTier(23802, 529) == 1, "Argent Dawn bracer requires tier 1 (Pre-raid)");
    CHECK(EnchantRequiredHireTier(24149) == 2, "ZG head/leg arcanum requires tier 2 (Zul'Gurub)");
    CHECK(EnchantRequiredHireTier(24421) == 2, "Zandalar Signet requires tier 2 (Zul'Gurub)");
    CHECK(EnchantRequiredHireTier(28161) == 2, "Savage Guard requires tier 2 (Zul'Gurub)");
    CHECK(EnchantRequiredHireTier(22749) == 3, "MC Spell Power requires tier 3 (Molten Core)");
    CHECK(EnchantRequiredHireTier(22779) == 3, "Biznicks Accurascope requires tier 3 (Molten Core)");
    CHECK(EnchantRequiredHireTier(23799, 59) == 3, "Thorium Brotherhood Strength requires tier 3");
    CHECK(EnchantRequiredHireTier(27837, 576) == 3, "Timbermaw 2H Agility requires tier 3");
    CHECK(EnchantRequiredHireTier(25072) == 5, "AQ40 Threat requires tier 5 (Ahn'Qiraj)");
    CHECK(EnchantRequiredHireTier(25082, 609) == 5, "Cenarion Nature Res requires tier 5 (Ahn'Qiraj)");
    CHECK(EnchantRequiredHireTier(29467) == 6, "Power of the Scourge requires tier 6 (Naxxramas)");
    CHECK(EnchantRequiredHireTier(29483) == 6, "Might of the Scourge requires tier 6 (Naxxramas)");
    CHECK(EnchantRequiredHireTier(28163) == 6, "Ice Guard requires tier 6 (Naxxramas)");
    CHECK(EnchantRequiredHireTier(12345, 777) == 1, "unknown non-zero faction requires at least tier 1");

    // Quality vs Premium gate: premium enchants only on blue/epic; green weapons get base enchants.
    CHECK(!EnchantSpellPolicyAllowed(20034, 0, 0, false, 0), "Crusader refused on grey");
    CHECK(!EnchantSpellPolicyAllowed(20034, 0, 1, false, 0), "Crusader refused on white");
    CHECK(!EnchantSpellPolicyAllowed(20034, 0, 2, false, 0), "Crusader refused on green weapon");
    CHECK(!EnchantSpellPolicyAllowed(20034, 0, 2, true, 6), "Crusader refused on green even for tier-6 hire");
    CHECK(!EnchantSpellPolicyAllowed(20032, 0, 2, false, 0), "Lifestealing refused on green weapon");
    CHECK(!EnchantSpellPolicyAllowed(1231128, 0, 2, false, 0), "Grand Crusader refused on green weapon");
    CHECK(EnchantSpellPolicyAllowed(20034, 0, 3, false, 0), "Crusader allowed on blue weapon");
    CHECK(EnchantSpellPolicyAllowed(20034, 0, 4, false, 0), "Crusader allowed on epic weapon");
    CHECK(EnchantSpellPolicyAllowed(20032, 0, 3, false, 0), "Lifestealing allowed on blue weapon");

    // Green weapons still get sensible base enchants (Fiery Weapon, Striking, Impact, Revelation).
    CHECK(FallbackEnchantAllowedWithPolicy(53, IsPremiumEnchantSpell(13898), EnchantRequiredHireTier(13898),
        60, 10, 2, false, 0), "level 60 green weapon takes Fiery Weapon (minLevel 53 + 5 <= 60)");
    CHECK(FallbackEnchantAllowedWithPolicy(49, IsPremiumEnchantSpell(13943), EnchantRequiredHireTier(13943),
        60, 10, 2, false, 0), "level 60 green weapon takes Greater Striking");
    CHECK(FallbackEnchantAllowedWithPolicy(48, IsPremiumEnchantSpell(13937), EnchantRequiredHireTier(13937),
        60, 10, 2, false, 0), "level 60 green 2H weapon takes Greater Impact");
    CHECK(FallbackEnchantAllowedWithPolicy(39, IsPremiumEnchantSpell(13693), EnchantRequiredHireTier(13693),
        45, 10, 2, false, 0), "level 45 green weapon takes Striking");
    CHECK(FallbackEnchantAllowedWithPolicy(28, IsPremiumEnchantSpell(1248805), EnchantRequiredHireTier(1248805),
        40, 10, 2, false, 0), "level 40 green caster weapon takes Revelation");
    CHECK(!FallbackEnchantAllowedWithPolicy(56, IsPremiumEnchantSpell(1231128), EnchantRequiredHireTier(1231128),
        60, 10, 2, false, 0), "level 60 green weapon refuses Grand Crusader");

    // Pool bots NEVER get reputation or raid enchants, even on epic items.
    CHECK(!EnchantSpellPolicyAllowed(22599, 0, 4, false, 0), "pool bot refused Argent Dawn mantle");
    CHECK(!EnchantSpellPolicyAllowed(22599, 0, 4, false, 6), "non-hired bot with stale tier refused AD mantle");
    CHECK(!EnchantSpellPolicyAllowed(24149, 0, 4, false, 0), "pool bot refused ZG head/leg arcanum");
    CHECK(!EnchantSpellPolicyAllowed(24422, 0, 4, false, 0), "pool bot refused Zandalar shoulder signet");
    CHECK(!EnchantSpellPolicyAllowed(22749, 0, 4, false, 0), "pool bot refused MC Spell Power");
    CHECK(!EnchantSpellPolicyAllowed(1219580, 0, 4, false, 0), "pool bot refused Forever 2H Spellblasting (+65 SP)");
    CHECK(!EnchantSpellPolicyAllowed(1306907, 0, 4, false, 0), "pool bot refused Forever Wild Leather Armor Kit");
    CHECK(!EnchantSpellPolicyAllowed(1307050, 0, 4, false, 0), "pool bot refused Forever SAF-T Ultra Precision Scope");
    CHECK(!EnchantSpellPolicyAllowed(1231128, 0, 4, false, 0), "pool bot refused Forever Grand Crusader");
    CHECK(!EnchantSpellPolicyAllowed(1249019, 0, 2, false, 0), "green neck refused Forever Necklace Strength");
    CHECK(EnchantSpellPolicyAllowed(1249019, 0, 3, false, 0), "blue neck allowed Forever Necklace Strength");
    CHECK(!EnchantSpellPolicyAllowed(1219579, 0, 2, false, 0), "green offhand refused Forever Off-Hand Wisdom");
    CHECK(EnchantSpellPolicyAllowed(1219579, 0, 3, false, 0), "blue offhand allowed Forever Off-Hand Wisdom");
    CHECK(!EnchantSpellPolicyAllowed(23800, 576, 4, false, 0), "pool bot refused Timbermaw Weapon Agility");
    CHECK(!EnchantSpellPolicyAllowed(25072, 0, 4, false, 0), "pool bot refused AQ40 Gloves Threat");
    CHECK(!EnchantSpellPolicyAllowed(29467, 0, 4, false, 0), "pool bot refused Naxx Power of the Scourge");
    CHECK(!EnchantSpellPolicyAllowed(999999, 777, 4, false, 0), "pool bot refused unknown faction enchant");

    // Hired mercenaries unlock tier/rep enchants strictly from their contract tier.
    CHECK(!EnchantSpellPolicyAllowed(22599, 0, 4, true, 0), "tier 0 (Standard) hire refused tier 1 AD mantle");
    CHECK(EnchantSpellPolicyAllowed(22599, 0, 4, true, 1), "tier 1 (Pre-raid) hire allowed AD mantle");
    CHECK(!EnchantSpellPolicyAllowed(24422, 0, 4, true, 1), "tier 1 hire refused tier 2 Zandalar Signet");
    CHECK(EnchantSpellPolicyAllowed(24422, 0, 4, true, 2), "tier 2 (Zul'Gurub) hire allowed Zandalar Signet");
    CHECK(EnchantSpellPolicyAllowed(24149, 0, 4, true, 2), "tier 2 (Zul'Gurub) hire allowed ZG Presence of Might");
    CHECK(!EnchantSpellPolicyAllowed(22749, 0, 4, true, 2), "tier 2 hire refused tier 3 MC Spell Power");
    CHECK(EnchantSpellPolicyAllowed(22749, 0, 3, true, 3), "tier 3 (Molten Core) hire allowed MC Spell Power on blue");
    CHECK(!EnchantSpellPolicyAllowed(22749, 0, 2, true, 3), "tier 3 hire still refused premium MC Spell Power on green");
    CHECK(EnchantSpellPolicyAllowed(23800, 576, 4, true, 3), "tier 3 hire allowed Timbermaw Agility on epic");
    CHECK(!EnchantSpellPolicyAllowed(25072, 0, 4, true, 4), "tier 4 (BWL) hire refused tier 5 AQ40 Gloves Threat");
    CHECK(EnchantSpellPolicyAllowed(25072, 0, 4, true, 5), "tier 5 (Ahn'Qiraj) hire allowed AQ40 Gloves Threat");
    CHECK(!EnchantSpellPolicyAllowed(29467, 0, 4, true, 5), "tier 5 hire refused tier 6 Naxx Power of the Scourge");
    CHECK(EnchantSpellPolicyAllowed(29467, 0, 4, true, 6), "tier 6 (Naxxramas) hire allowed Power of the Scourge");
    CHECK(EnchantSpellPolicyAllowed(29483, 0, 4, true, 6), "tier 6 (Naxxramas) hire allowed Might of the Scourge");

    if (g_failures == 0)
        std::printf("test_gear_enchant_policy ok\n");
    return g_failures ? 1 : 0;
}
