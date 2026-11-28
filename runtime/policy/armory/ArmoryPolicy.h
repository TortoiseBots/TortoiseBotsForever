#pragma once

// Pure rules behind the Armory tab and the `.bot armory` stream: which
// equipment slots a row reports, when a slot counts as missing an item or a
// permanent enchant, and the hit and defense goals ForeverCore's own combat
// table asks for against an opponent three levels up. Header-only and free of
// core headers so the rules stay unit tested on their own
// (tools/test_armory_policy.cpp).

#include <cstdint>

namespace TortoiseBots
{
namespace armory
{

// Core class ids (SharedDefines.h), repeated so this header stays core-free.
constexpr std::uint8_t kClassWarrior = 1;
constexpr std::uint8_t kClassPaladin = 2;
constexpr std::uint8_t kClassHunter = 3;
constexpr std::uint8_t kClassRogue = 4;
constexpr std::uint8_t kClassPriest = 5;
constexpr std::uint8_t kClassShaman = 7;
constexpr std::uint8_t kClassMage = 8;
constexpr std::uint8_t kClassWarlock = 9;
constexpr std::uint8_t kClassDruid = 11;

// EquipmentSlots values (SharedDefines.h).
constexpr int kSlotHead = 0;
constexpr int kSlotNeck = 1;
constexpr int kSlotShoulder = 2;
constexpr int kSlotShirt = 3;
constexpr int kSlotChest = 4;
constexpr int kSlotWaist = 5;
constexpr int kSlotLegs = 6;
constexpr int kSlotFeet = 7;
constexpr int kSlotWrists = 8;
constexpr int kSlotHands = 9;
constexpr int kSlotFinger1 = 10;
constexpr int kSlotFinger2 = 11;
constexpr int kSlotTrinket1 = 12;
constexpr int kSlotTrinket2 = 13;
constexpr int kSlotBack = 14;
constexpr int kSlotMainHand = 15;
constexpr int kSlotOffHand = 16;
constexpr int kSlotRanged = 17;
constexpr int kSlotTabard = 18;
constexpr int kMaxEquipmentSlot = 18;

// Item class and inventory type mirrors (ItemTemplate.h).
constexpr std::uint32_t kItemClassWeapon = 2;
constexpr std::uint32_t kInvTypeShield = 14;
constexpr std::uint32_t kInvTypeTwoHand = 17;

// What an ARMORY_EQ miss flag means.
enum SlotMiss : std::uint8_t
{
    kMissNone = 0,
    kMissEnchant = 1,
    kMissEmpty = 2,
};

// Every slot the strip shows: all equipment slots except the shirt and
// tabard, which are cosmetic and never part of a readiness read.
inline bool SlotReported(int slot)
{
    return slot >= 0 && slot <= kMaxEquipmentSlot && slot != kSlotShirt && slot != kSlotTabard;
}

// The slots the server's permanent-enchant table has rows for.
// candidatesSlotMask is one bit per equipment slot id. Neck and ring rows are
// gemstones: optional picks, so they never make a slot look missing. Trinkets
// have no permanent enchant at all.
inline bool SlotCanTakePermanentEnchant(int slot, std::uint32_t candidatesSlotMask)
{
    if (!SlotReported(slot))
        return false;
    switch (slot)
    {
        case kSlotNeck:
        case kSlotFinger1:
        case kSlotFinger2:
        case kSlotTrinket1:
        case kSlotTrinket2:
            return false;
        default:
            return (candidatesSlotMask & (std::uint32_t(1) << slot)) != 0;
    }
}

// Whether a bot expects a permanent enchant in a slot: the data says the slot
// takes one, and the ranged slot only counts for hunters (scopes). Every
// other class can carry something in ranged, but its empty state is a
// different problem from an unenchanted scope.
inline bool SlotWantsPermanentEnchant(int slot, std::uint8_t classId, std::uint32_t candidatesSlotMask)
{
    if (!SlotCanTakePermanentEnchant(slot, candidatesSlotMask))
        return false;
    if (slot == kSlotRanged)
        return classId == kClassHunter;
    return true;
}

// Whether the equipped item itself accepts the slot's permanent enchant. An
// off hand only takes one as a shield or a one-hand weapon; a held-in-off-hand
// frill does not.
inline bool ItemTakesSlotEnchant(int slot, std::uint32_t itemClass, std::uint32_t inventoryType)
{
    switch (slot)
    {
        case kSlotMainHand:
            return itemClass == kItemClassWeapon;
        case kSlotOffHand:
            if (inventoryType == kInvTypeShield)
                return true;
            return itemClass == kItemClassWeapon && inventoryType != kInvTypeTwoHand;
        default:
            return true;
    }
}

// A two-hander in the main hand leaves the off hand intentionally empty:
// report no item and no miss instead of a missing shield.
inline bool OffHandIsIntentional(std::uint32_t mainHandInventoryType)
{
    return mainHandInventoryType == kInvTypeTwoHand;
}

inline std::uint8_t SlotMiss(bool itemPresent, bool expectsPermanentEnchant, bool hasPermanentEnchant)
{
    if (!itemPresent)
        return kMissEmpty;
    if (expectsPermanentEnchant && !hasPermanentEnchant)
        return kMissEnchant;
    return kMissNone;
}

constexpr std::uint32_t kBossLevel = 63;

// ForeverCore's Classic combat table (cite in the command docs):
// - Unit::MeleeSpellMissChance (src/server/game/Entities/Unit/Unit.cpp):
//   Unit::GetUnitMissChance is 5% flat; against a creature the miss is
//   0.1% per weapon-skill point below the victim's defense, 0.2% once the
//   deficit is more than 10. A level-63 creature has 63 * 5 = 315 defense.
// - The same function drops the first 1% of +hit (gear, talents, auras)
//   against a victim whose maximum defense is more than 10 above the
//   attacker's weapon skill, so a boss needs one point of hit more than the
//   bare miss.
// - WorldObject::MagicSpellHitResult (src/server/game/Entities/Object/Object.cpp):
//   94% hit against a creature 3 levels up, -11% per further level, never
//   below 22%; the result is clamped to 1..99% hit, so the last 1% of miss
//   can never be removed.
// - Unit::GetUnitCriticalChanceAgainst: a creature attacker starts at 5%
//   crit and a player victim loses 0.04% per defense point above the
//   attacker's skill.
constexpr double kMeleeBaseMiss = 5.0;
constexpr double kMeleeMissPerSkillPointNear = 0.1;
constexpr double kMeleeMissPerSkillPointFar = 0.2;
constexpr double kMeleeSkillGapForFarMiss = 10.0;
constexpr double kIgnoredHitNearBoss = 1.0;
constexpr double kSpellHitBase = 94.0;
constexpr double kSpellHitPerLevelPastTwo = 11.0;
constexpr double kMinSpellHitChance = 22.0;
constexpr double kUnremovableSpellMiss = 1.0;
constexpr double kCreatureBaseCrit = 5.0;
constexpr double kCritReductionPerDefense = 0.04;
constexpr double kMeleeMissCap = 60.0;

// The opponent a bot is measured against: three levels above it, which is a
// level-63 boss at 60 and keeps the goals meaningful while levelling.
inline std::uint32_t TargetLevel(std::uint32_t botLevel)
{
    return botLevel + 3;
}

inline double TargetDefenseSkill(std::uint32_t targetLevel = kBossLevel)
{
    return double(targetLevel) * 5.0;
}

// Hit bonus a melee or ranged attacker needs for its attacks to land, from
// that bot's actual weapon skill (the hit stat itself does not include it).
inline double MeleeHitCap(double weaponSkill, std::uint32_t targetLevel = kBossLevel)
{
    double const gap = weaponSkill - TargetDefenseSkill(targetLevel);
    double miss = kMeleeBaseMiss - gap * (gap < -kMeleeSkillGapForFarMiss
        ? kMeleeMissPerSkillPointFar : kMeleeMissPerSkillPointNear);
    // The core throws away the first 1% of +hit against that opponent.
    if (gap < -kMeleeSkillGapForFarMiss)
        miss += kIgnoredHitNearBoss;
    if (miss < 0.0)
        return 0.0;
    if (miss > kMeleeMissCap)
        return kMeleeMissCap;
    return miss;
}

// Spell hit bonus needed for everything the core lets a spell land.
inline double SpellHitCap(std::uint32_t botLevel, std::uint32_t targetLevel = kBossLevel)
{
    std::int32_t const levelDiff = std::int32_t(targetLevel) - std::int32_t(botLevel);
    double hit = levelDiff < 3
        ? 96.0 - levelDiff
        : kSpellHitBase - (levelDiff - 2) * kSpellHitPerLevelPastTwo;
    if (hit < kMinSpellHitChance)
        hit = kMinSpellHitChance;
    // The core caps spell hit at 99%, so the last 1% of miss can never be removed.
    double miss = 100.0 - hit - kUnremovableSpellMiss;
    return miss < 0.0 ? 0.0 : miss;
}

// Defense skill that makes an opponent three levels up unable to crit.
inline std::uint32_t DefenseCritCap(std::uint32_t targetLevel = kBossLevel)
{
    double const needed = TargetDefenseSkill(targetLevel) + kCreatureBaseCrit / kCritReductionPerDefense;
    return std::uint32_t(needed + 0.5);
}

// Which hit stat a role is measured by.
enum class HitKind : std::uint8_t
{
    None = 0,
    Melee,
    Ranged,
    Spell,
};

struct SpecRole
{
    char const* spec;
    char const* role;
    HitKind hitKind;
};

// The one spec read the gear code uses: AiFactory::GetKitSpecTab already
// folds the talents and a forced `.bot role` into a talent tab. tank
// separates the builds that share a tab (feral bear/cat, shaman tank).
inline SpecRole ResolveSpecRole(std::uint8_t classId, int tab, bool tank)
{
    switch (classId)
    {
        case kClassWarrior:
            if (tab == 0) return { "Arms", "melee", HitKind::Melee };
            if (tab == 1) return { "Fury", "melee", HitKind::Melee };
            if (tab == 2) return { "Protection", "tank", HitKind::Melee };
            break;
        case kClassPaladin:
            if (tab == 0) return { "Holy", "healer", HitKind::None };
            if (tab == 1) return { "Protection", "tank", HitKind::Melee };
            if (tab == 2) return { "Retribution", "melee", HitKind::Melee };
            break;
        case kClassHunter:
            if (tab == 0) return { "Beast Mastery", "ranged", HitKind::Ranged };
            if (tab == 1) return { "Marksmanship", "ranged", HitKind::Ranged };
            if (tab == 2) return { "Survival", "ranged", HitKind::Ranged };
            break;
        case kClassRogue:
            if (tab == 0) return { "Assassination", "melee", HitKind::Melee };
            if (tab == 1) return { "Combat", "melee", HitKind::Melee };
            if (tab == 2) return { "Subtlety", "melee", HitKind::Melee };
            break;
        case kClassPriest:
            if (tab == 0) return { "Discipline", "healer", HitKind::None };
            if (tab == 1) return { "Holy", "healer", HitKind::None };
            if (tab == 2) return { "Shadow", "caster", HitKind::Spell };
            break;
        case kClassShaman:
            if (tab == 0) return { "Elemental", "caster", HitKind::Spell };
            if (tab == 1)
                return tank ? SpecRole{ "Enhancement", "tank", HitKind::Melee }
                            : SpecRole{ "Enhancement", "melee", HitKind::Melee };
            if (tab == 2) return { "Restoration", "healer", HitKind::None };
            break;
        case kClassMage:
            if (tab == 0) return { "Arcane", "caster", HitKind::Spell };
            if (tab == 1) return { "Fire", "caster", HitKind::Spell };
            if (tab == 2) return { "Frost", "caster", HitKind::Spell };
            break;
        case kClassWarlock:
            if (tab == 0) return { "Affliction", "caster", HitKind::Spell };
            if (tab == 1) return { "Demonology", "caster", HitKind::Spell };
            if (tab == 2) return { "Destruction", "caster", HitKind::Spell };
            break;
        case kClassDruid:
            if (tab == 0) return { "Balance", "caster", HitKind::Spell };
            if (tab == 1)
                return tank ? SpecRole{ "Feral", "tank", HitKind::Melee }
                            : SpecRole{ "Feral", "melee", HitKind::Melee };
            if (tab == 2) return { "Restoration", "healer", HitKind::None };
            break;
        default:
            break;
    }
    return { "-", "-", HitKind::None };
}

// The hit goal for one spec read; healers have no goal.
inline double HitCap(HitKind kind, double weaponSkill, std::uint32_t botLevel, std::uint32_t targetLevel)
{
    switch (kind)
    {
        case HitKind::Melee:
        case HitKind::Ranged:
            return MeleeHitCap(weaponSkill, targetLevel);
        case HitKind::Spell:
            return SpellHitCap(botLevel, targetLevel);
        case HitKind::None:
            break;
    }
    return 0.0;
}

} // namespace armory
} // namespace TortoiseBots
