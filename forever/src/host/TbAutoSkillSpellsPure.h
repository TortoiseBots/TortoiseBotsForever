// Core-free rules of the skill-rewarded spell pass (forever/src/host/TbAutoSkillSpells.cpp):
// the Dual Wield class/level thresholds and the hunter ranged weapon skill seed,
// tested standalone by forever/tools/test_autoskillspells.cpp.
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace tbhost
{
namespace skillspells
{

// The class ids these rules name, from the core's SharedDefines.h; the header stays core-free
// for the standalone test.
enum class PlayerClass : std::uint8_t
{
    Warrior = 1,
    Paladin = 2,
    Hunter  = 3,
    Rogue   = 4,
    Priest  = 5,
    Shaman  = 7,
    Mage    = 8,
    Warlock = 9,
    Druid   = 11,
};

inline constexpr std::uint32_t kSkillSwords        = 43;
inline constexpr std::uint32_t kSkillAxes          = 44;
inline constexpr std::uint32_t kSkillBows          = 45;
inline constexpr std::uint32_t kSkillGuns          = 46;
inline constexpr std::uint32_t kSkillMaces         = 54;
inline constexpr std::uint32_t kSkill2HSwords      = 55;
inline constexpr std::uint32_t kSkillDefense       = 95;
inline constexpr std::uint32_t kSkillStaves        = 136;
inline constexpr std::uint32_t kSkill2HMaces       = 160;
inline constexpr std::uint32_t kSkillUnarmed       = 162;
inline constexpr std::uint32_t kSkill2HAxes        = 172;
inline constexpr std::uint32_t kSkillDaggers       = 173;
inline constexpr std::uint32_t kSkillThrown        = 176;
inline constexpr std::uint32_t kSkillCrossbows     = 226;
inline constexpr std::uint32_t kSkillWands         = 228;
inline constexpr std::uint32_t kSkillPolearms      = 229;
inline constexpr std::uint32_t kSkillFistWeapons   = 473;

inline constexpr std::uint16_t kMaxClassicCombatSkill = 300;

inline std::uint16_t CombatSkillMaxForLevel(std::uint32_t level)
{
    std::uint32_t const clamped = std::max<std::uint32_t>(level, 1u);
    return static_cast<std::uint16_t>(std::min<std::uint32_t>(kMaxClassicCombatSkill, clamped * 5u));
}

inline bool ShouldRaiseCombatSkill(std::uint16_t currentValue, std::uint16_t currentMax, std::uint16_t targetMax)
{
    return currentValue < targetMax || currentMax < targetMax;
}

// Defense, Unarmed, and every Classic weapon skill the class can use (matches TB PlayerbotFactory::InitSkills).
inline std::vector<std::uint32_t> const& CombatSkillsForClass(std::uint8_t playerClass)
{
    static std::vector<std::uint32_t> const kEmpty;
    static std::vector<std::uint32_t> const kWarrior = {
        kSkillDefense, kSkillUnarmed, kSkillSwords, kSkillAxes, kSkillBows, kSkillGuns,
        kSkillMaces, kSkill2HSwords, kSkillStaves, kSkill2HMaces, kSkill2HAxes,
        kSkillDaggers, kSkillCrossbows, kSkillPolearms, kSkillFistWeapons, kSkillThrown
    };
    static std::vector<std::uint32_t> const kPaladin = {
        kSkillDefense, kSkillUnarmed, kSkillSwords, kSkillAxes, kSkillMaces,
        kSkill2HSwords, kSkill2HMaces, kSkill2HAxes, kSkillPolearms
    };
    static std::vector<std::uint32_t> const kHunter = {
        kSkillDefense, kSkillUnarmed, kSkillSwords, kSkillAxes, kSkillBows, kSkillGuns,
        kSkill2HSwords, kSkillStaves, kSkill2HAxes, kSkillDaggers, kSkillCrossbows,
        kSkillPolearms, kSkillFistWeapons, kSkillThrown
    };
    static std::vector<std::uint32_t> const kRogue = {
        kSkillDefense, kSkillUnarmed, kSkillSwords, kSkillBows, kSkillGuns, kSkillMaces,
        kSkillDaggers, kSkillCrossbows, kSkillFistWeapons, kSkillThrown
    };
    static std::vector<std::uint32_t> const kPriest = {
        kSkillDefense, kSkillUnarmed, kSkillMaces, kSkillStaves, kSkillDaggers, kSkillWands
    };
    static std::vector<std::uint32_t> const kShaman = {
        kSkillDefense, kSkillUnarmed, kSkillAxes, kSkillMaces, kSkillStaves,
        kSkill2HMaces, kSkill2HAxes, kSkillDaggers, kSkillFistWeapons
    };
    static std::vector<std::uint32_t> const kMageWarlock = {
        kSkillDefense, kSkillUnarmed, kSkillSwords, kSkillStaves, kSkillDaggers, kSkillWands
    };
    static std::vector<std::uint32_t> const kDruid = {
        kSkillDefense, kSkillUnarmed, kSkillMaces, kSkillStaves, kSkill2HMaces,
        kSkillDaggers, kSkillFistWeapons
    };

    switch (playerClass)
    {
    case std::uint8_t(PlayerClass::Warrior): return kWarrior;
    case std::uint8_t(PlayerClass::Paladin): return kPaladin;
    case std::uint8_t(PlayerClass::Hunter):  return kHunter;
    case std::uint8_t(PlayerClass::Rogue):   return kRogue;
    case std::uint8_t(PlayerClass::Priest):  return kPriest;
    case std::uint8_t(PlayerClass::Shaman):  return kShaman;
    case std::uint8_t(PlayerClass::Mage):
    case std::uint8_t(PlayerClass::Warlock): return kMageWarlock;
    case std::uint8_t(PlayerClass::Druid):   return kDruid;
    default:                                 return kEmpty;
    }
}

// True when a hunter knows no bow, gun or crossbow skill at all: the only state the
// ranged-skill seed answers. Undead and Gnome hunters are new race/class pairs on
// this game version, and the client carries neither a CharacterLoadout row nor a
// create-time weapon skill for them, so they begin with an empty ranged slot and
// no skill Auto Shot could use.
inline bool HunterRangedSkillOwed(std::uint8_t playerClass, std::uint32_t bowsSkill,
    std::uint32_t gunsSkill, std::uint32_t crossbowsSkill)
{
    return playerClass == std::uint8_t(PlayerClass::Hunter) && !bowsSkill && !gunsSkill && !crossbowsSkill;
}

// The skill line a hunter's ranged slot asks for: its own when the weapon is a bow,
// gun or crossbow, otherwise Bows - the Worn Shortbow the starter path and the spawn
// kit equip once the hunter is proficient.
inline std::uint32_t HunterRangedSkill(std::uint32_t rangedWeaponSkill)
{
    switch (rangedWeaponSkill)
    {
    case 46:  return 46;  // SKILL_GUNS
    case 226: return 226; // SKILL_CROSSBOWS
    default:  return 45;  // SKILL_BOWS
    }
}

// The same class thresholds the legacy factory applies for Dual Wield: warrior and rogue
// at 10, hunter at 20. SkillRaceClassInfo id 131 says rogue 10 and id 132 says 20 for the
// warrior/hunter row, but the owner's rule (and the trainer data, npc_trainer for the
// teaching spell 1424) puts a warrior at 10, so the threshold cannot come from the store.
inline std::uint32_t DualWieldLevelForClass(std::uint8_t playerClass)
{
    switch (playerClass)
    {
    case std::uint8_t(PlayerClass::Warrior):
    case std::uint8_t(PlayerClass::Rogue):
        return 10;
    case std::uint8_t(PlayerClass::Hunter):
        return 20;
    default:
        return 0;   // the class cannot train Dual Wield at all
    }
}

// True when the class trains Dual Wield and the bot has reached its level.
inline bool DualWieldOwed(std::uint8_t playerClass, std::uint32_t level)
{
    std::uint32_t const requiredLevel = DualWieldLevelForClass(playerClass);
    return requiredLevel != 0 && level >= requiredLevel;
}

} // namespace skillspells
} // namespace tbhost
