// Standalone test of the armory readiness rules (runtime/policy/armory/ArmoryPolicy.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. tools/test_armory_policy.cpp -o /tmp/test_armory_policy && /tmp/test_armory_policy
#include "../runtime/policy/armory/ArmoryPolicy.h"

#include <cstdio>
#include <string>

namespace a = TortoiseBots::armory;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static void TestTargetLevel()
{
    CHECK(a::TargetLevel(60) == 63);
    CHECK(a::TargetLevel(59) == 62);
    CHECK(a::TargetLevel(1) == 4);
}

static void TestMeleeCap()
{
    // ForeverCore rolls 5% base, then 0.2% per point a boss's 315 defense is above the weapon skill, and it throws
    // away the first 1% of +hit against that boss: 300 skill needs 9%.
    CHECK(a::MeleeHitCap(300.0) > 8.99 && a::MeleeHitCap(300.0) < 9.01);
    // At exactly 10 below the skill, the roll switches to 0.1% per point and keeps the whole hit bonus: 6%.
    CHECK(a::MeleeHitCap(305.0) > 5.99 && a::MeleeHitCap(305.0) < 6.01);
    // Matching the boss's skill leaves the flat 5% base miss.
    CHECK(a::MeleeHitCap(315.0) > 4.99 && a::MeleeHitCap(315.0) < 5.01);
    CHECK(a::MeleeHitCap(325.0) > 3.99 && a::MeleeHitCap(325.0) < 4.01);
    // The roll is capped at 60% miss.
    CHECK(a::MeleeHitCap(0.0) < 60.01);
    // Levelling keeps the goal relative: a level-58 opponent has 290 defense.
    CHECK(a::MeleeHitCap(280.0, 58) > 5.99 && a::MeleeHitCap(280.0, 58) < 6.01);
}

static void TestSpellCap()
{
    // Level 60 against a level-63 creature: 94 - (3-2)*11 = 83% hit, 17% miss, but the core never lets more than 99%
    // hit land, so the last 1% stays: 16%.
    CHECK(a::SpellHitCap(60) > 15.99 && a::SpellHitCap(60) < 16.01);
    // Level 55: 94 - (8-2)*11 = 28% hit, still above the 22% floor: 71%.
    CHECK(a::SpellHitCap(55) > 70.99 && a::SpellHitCap(55) < 71.01);
    // Below the floor the goal stops growing (22% hit, 1% unremovable): 77%.
    CHECK(a::SpellHitCap(1) > 76.99 && a::SpellHitCap(1) < 77.01);
    // Same-level opponents: 96% hit, so 3%.
    CHECK(a::SpellHitCap(60, 60) > 2.99 && a::SpellHitCap(60, 60) < 3.01);
    CHECK(a::SpellHitCap(59, 62) > 15.99 && a::SpellHitCap(59, 62) < 16.01);
}

static void TestDefenseCap()
{
    // 63 * 5 defense + 5% creature crit / 0.04% = 440 at 60; 62 * 5 + 125 = 435 one level down.
    CHECK(a::DefenseCritCap() == 440);
    CHECK(a::DefenseCritCap(62) == 435);
}

static void TestHitCapDispatch()
{
    CHECK(a::HitCap(a::HitKind::Melee, 300.0, 60, 63) > 8.99 && a::HitCap(a::HitKind::Melee, 300.0, 60, 63) < 9.01);
    CHECK(a::HitCap(a::HitKind::Ranged, 300.0, 60, 63) > 8.99 && a::HitCap(a::HitKind::Ranged, 300.0, 60, 63) < 9.01);
    CHECK(a::HitCap(a::HitKind::Spell, 0.0, 60, 63) > 15.99 && a::HitCap(a::HitKind::Spell, 0.0, 60, 63) < 16.01);
    CHECK(a::HitCap(a::HitKind::None, 300.0, 60, 63) == 0.0);
}

static void TestSlots()
{
    CHECK(a::SlotReported(a::kSlotHead));
    CHECK(!a::SlotReported(a::kSlotShirt));
    CHECK(!a::SlotReported(a::kSlotTabard));
    CHECK(!a::SlotReported(-1));
    CHECK(!a::SlotReported(19));

    std::uint32_t const all = 0x7FFFFu;   // every equipment slot has a candidate row
    CHECK(a::SlotCanTakePermanentEnchant(a::kSlotHead, all));
    CHECK(a::SlotCanTakePermanentEnchant(a::kSlotMainHand, all));
    CHECK(!a::SlotCanTakePermanentEnchant(a::kSlotNeck, all));
    CHECK(!a::SlotCanTakePermanentEnchant(a::kSlotFinger1, all));
    CHECK(!a::SlotCanTakePermanentEnchant(a::kSlotTrinket2, all));
    CHECK(!a::SlotCanTakePermanentEnchant(a::kSlotHead, 0));
    CHECK(a::SlotCanTakePermanentEnchant(a::kSlotHead, 1u << a::kSlotHead));

    CHECK(a::SlotWantsPermanentEnchant(a::kSlotRanged, a::kClassHunter, all));
    CHECK(!a::SlotWantsPermanentEnchant(a::kSlotRanged, a::kClassMage, all));
    CHECK(a::SlotWantsPermanentEnchant(a::kSlotChest, a::kClassMage, all));

    CHECK(a::ItemTakesSlotEnchant(a::kSlotOffHand, a::kItemClassWeapon, a::kInvTypeShield));
    CHECK(a::ItemTakesSlotEnchant(a::kSlotOffHand, a::kItemClassWeapon, 13));   // one-hand weapon
    CHECK(!a::ItemTakesSlotEnchant(a::kSlotOffHand, a::kItemClassWeapon, a::kInvTypeTwoHand));
    CHECK(!a::ItemTakesSlotEnchant(a::kSlotOffHand, 4, 23));                     // held-in-off-hand frill
    CHECK(a::ItemTakesSlotEnchant(a::kSlotMainHand, a::kItemClassWeapon, 13));
    CHECK(!a::ItemTakesSlotEnchant(a::kSlotMainHand, 4, 1));

    CHECK(a::OffHandIsIntentional(a::kInvTypeTwoHand));
    CHECK(!a::OffHandIsIntentional(13));

    CHECK(a::SlotMiss(false, true, false) == a::kMissEmpty);
    CHECK(a::SlotMiss(true, true, false) == a::kMissEnchant);
    CHECK(a::SlotMiss(true, true, true) == a::kMissNone);
    CHECK(a::SlotMiss(true, false, false) == a::kMissNone);
}

static void TestSpecRead()
{
    CHECK(std::string(a::ResolveSpecRole(a::kClassWarrior, 2, false).role) == "tank");
    CHECK(std::string(a::ResolveSpecRole(a::kClassWarrior, 0, false).spec) == "Arms");
    CHECK(a::ResolveSpecRole(a::kClassWarrior, 0, false).hitKind == a::HitKind::Melee);

    CHECK(std::string(a::ResolveSpecRole(a::kClassPaladin, 0, false).role) == "healer");
    CHECK(a::ResolveSpecRole(a::kClassPaladin, 0, false).hitKind == a::HitKind::None);

    CHECK(a::ResolveSpecRole(a::kClassHunter, 1, false).hitKind == a::HitKind::Ranged);
    CHECK(a::ResolveSpecRole(a::kClassMage, 2, false).hitKind == a::HitKind::Spell);
    CHECK(std::string(a::ResolveSpecRole(a::kClassMage, 2, false).spec) == "Frost");

    // Feral and Enhancement share a tab: the tank flag decides bear/cat and shaman tank.
    CHECK(std::string(a::ResolveSpecRole(a::kClassDruid, 1, true).role) == "tank");
    CHECK(std::string(a::ResolveSpecRole(a::kClassDruid, 1, false).role) == "melee");
    CHECK(std::string(a::ResolveSpecRole(a::kClassShaman, 1, true).role) == "tank");
    CHECK(std::string(a::ResolveSpecRole(a::kClassShaman, 1, false).role) == "melee");

    // An unknown class or tab reads no role and no goal.
    CHECK(std::string(a::ResolveSpecRole(6, 0, false).role) == "-");
    CHECK(a::ResolveSpecRole(a::kClassWarrior, 5, false).hitKind == a::HitKind::None);
    CHECK(std::string(a::ResolveSpecRole(a::kClassWarrior, 5, false).spec) == "-");
}

int main()
{
    TestTargetLevel();
    TestMeleeCap();
    TestSpellCap();
    TestDefenseCap();
    TestHitCapDispatch();
    TestSlots();
    TestSpecRead();
    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
