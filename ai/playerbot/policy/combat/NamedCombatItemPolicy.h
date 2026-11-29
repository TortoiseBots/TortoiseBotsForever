#pragma once

// Pure decision rules for the named combat items the class and battleground
// kits fire: a rogue's Thistle Tea, the engineer's Goblin Sapper Charge, the
// tanks' Stoneshield Potion, the PvP Free Action Potion, and the battleground
// Goblin Rocket Boots and Battle Standard. Every gate depends only on numbers
// the caller already holds (class, level, skill, health, auras, battleground
// state), so it lives here and tools/test_named_combat_items_policy.cpp proves
// it without a core build. No core includes: the action translates the bot
// into flags.

#include "HealerItemPolicy.h"

#include <cstdint>

namespace ai
{
namespace nameditem
{
    inline constexpr std::uint32_t kThistleTeaItemId = 7676;
    inline constexpr std::uint32_t kGoblinSapperChargeItemId = 10646;
    inline constexpr std::uint32_t kStoneshieldPotionItemId = 13455;   // Greater Stoneshield Potion
    inline constexpr std::uint32_t kFreeActionPotionItemId = 5634;
    inline constexpr std::uint32_t kGoblinRocketBootsItemId = 7189;
    inline constexpr std::uint32_t kAllianceBattleStandardItemId = 18606;
    inline constexpr std::uint32_t kHordeBattleStandardItemId = 18607;

    // The buff each potion leaves behind: a second drink would only throw the
    // potion away.
    inline constexpr std::uint32_t kStoneshieldAuraSpellId = 17540;
    inline constexpr std::uint32_t kFreeActionAuraSpellId = 6615;

    // The banner each side plants. A banner of the bot's own team already
    // standing near makes the item a waste.
    inline constexpr std::uint32_t kAllianceBannerNpcEntry = 14465;
    inline constexpr std::uint32_t kHordeBannerNpcEntry = 14466;

    // Engineering 205 is the Sapper Charge's own skill gate; 1,000 health
    // keeps the 500-1,000 self-damage from killing a hurt engineer.
    inline constexpr std::uint32_t kGoblinSapperMinEngineering = 205;
    inline constexpr std::uint32_t kGoblinSapperMinHealth = 1000;

    // Required levels of the items (ItemSparse): Stoneshield 46, Free Action 20.
    inline constexpr std::uint32_t kStoneshieldMinLevel = 46;
    inline constexpr std::uint32_t kFreeActionMinLevel = 20;

    // Thistle Tea is a rogue's energy refill at the cap; the banner is a
    // level-60 battleground item.
    inline constexpr std::uint32_t kThistleTeaMinLevel = 60;
    inline constexpr std::uint32_t kBgBannerMinLevel = 60;

    inline bool ThistleTeaUseful(bool isRogue, std::uint32_t level)
    {
        return isRogue && level >= kThistleTeaMinLevel;
    }

    // Sapper charges and other area damage items never spend a healer's GCD.
    inline bool GoblinSapperChargeUseful(bool isHealer, std::uint32_t engineeringSkill, std::uint32_t health)
    {
        return DamageItemAllowed(isHealer) && engineeringSkill >= kGoblinSapperMinEngineering
            && health > kGoblinSapperMinHealth;
    }

    inline bool StoneshieldPotionUseful(std::uint32_t level, bool alreadyBuffed)
    {
        return level >= kStoneshieldMinLevel && !alreadyBuffed;
    }

    inline bool FreeActionPotionUseful(std::uint32_t level, bool alreadyBuffed, bool hasPlayerTarget)
    {
        return level >= kFreeActionMinLevel && !alreadyBuffed && hasPlayerTarget;
    }

    inline bool RocketBootsUseful(bool hasSpeedBuff)
    {
        return !hasSpeedBuff;
    }

    inline bool BgBannerUseful(bool inBattleground, std::uint32_t level, bool inCombat)
    {
        return inBattleground && level >= kBgBannerMinLevel && inCombat;
    }

    inline bool OwnBannerNear(bool isHorde, bool hordeBannerNear, bool allianceBannerNear)
    {
        return isHorde ? hordeBannerNear : allianceBannerNear;
    }
}
}
