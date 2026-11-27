// Level-appropriate permanent enchant selection for gear seeding and regear
// when the level-60 armory spec table (TbSpecEnchantPure.h) has no rule for
// the bot's level or slot. Core-free so the rules stay unit tested standalone
// (forever/tools/test_gear_enchant_policy.cpp).
#pragma once

#include "host/TbSpecEnchantPure.h"
#include "runtime/GuildOrderEnchantPolicy.h"

#include <cstdint>
#include <string_view>

namespace TortoiseBots
{
namespace gear
{

// EquipmentSlots values mirrored as literals so this header never includes a
// core header.
inline constexpr std::uint8_t kEquipSlotHead = 0;
inline constexpr std::uint8_t kEquipSlotNeck = 1;
inline constexpr std::uint8_t kEquipSlotShoulders = 2;
inline constexpr std::uint8_t kEquipSlotChest = 4;
inline constexpr std::uint8_t kEquipSlotLegs = 6;
inline constexpr std::uint8_t kEquipSlotFeet = 7;
inline constexpr std::uint8_t kEquipSlotWrists = 8;
inline constexpr std::uint8_t kEquipSlotHands = 9;
inline constexpr std::uint8_t kEquipSlotBack = 14;
inline constexpr std::uint8_t kEquipSlotMainHand = 15;
inline constexpr std::uint8_t kEquipSlotOffHand = 16;
inline constexpr std::uint8_t kEquipSlotRanged = 17;

// Minimum character level implied by an enchanting skill requirement:
// Classic/Forever profession skill caps at 5x character level.
inline std::uint32_t EnchantMinLevelForSkill(std::uint32_t reqSkill)
{
    if (reqSkill == 0)
        return 0;
    std::uint32_t const level = (reqSkill + 4u) / 5u;
    return level > 60u ? 60u : level;
}

// Minimum character level for a non-Enchanting permanent enchant item (armor
// kits, scopes, shield spikes, arcanums, shoulder enchants): uses RequiredLevel
// when set, else ItemLevel, clamped to 60.
inline std::uint32_t NonEnchantingItemMinLevel(std::uint32_t requiredLevel, std::uint32_t itemLevel)
{
    std::uint32_t const raw = requiredLevel > 0 ? requiredLevel : itemLevel;
    return raw > 60u ? 60u : raw;
}

// Rejects placeholder, test and enchanting-vellum scroll items when scanning
// non-Enchanting permanent enchant items.
inline bool IsExcludedEnchantItemName(std::string_view name)
{
    if (name.empty())
        return true;
    if (name.find("[PH]") != std::string_view::npos)
        return true;
    if (name.find("Scroll of Enchant") != std::string_view::npos)
        return true;
    if (name.find("QA") != std::string_view::npos)
        return true;
    if (name.find("Test") != std::string_view::npos || name.find("TEST") != std::string_view::npos)
        return true;
    return false;
}

// Bitmask of EquipmentSlots that a permanent enchant spell's equipped-item
// masks can land on. Covers all 12 enchantable slots (head, neck, shoulders,
// chest, legs, feet, wrists, hands, back, main hand, off hand, ranged); the
// core Item::IsFitToSpellRequirements check still runs afterwards.
inline std::uint32_t EnchantEquipSlotMaskForMasks(std::int32_t itemClass, std::int32_t subMask, std::int32_t invMask)
{
    if (itemClass == 2) // ITEM_CLASS_WEAPON
    {
        // Bow (1<<2) | Gun (1<<3) | Crossbow (1<<18)
        constexpr std::int32_t kRangedWeaponMask = (1 << 2) | (1 << 3) | (1 << 18);
        if (subMask != 0 && (subMask & kRangedWeaponMask) != 0 && (subMask & ~kRangedWeaponMask) == 0)
            return std::uint32_t(1u) << kEquipSlotRanged;
        // Two-hand-only masks: 1378 (all 2H weapons) and 354 (2H axe/mace/sword).
        if (subMask == 1378 || subMask == 354)
            return std::uint32_t(1u) << kEquipSlotMainHand;
        std::uint32_t mask = (std::uint32_t(1u) << kEquipSlotMainHand) | (std::uint32_t(1u) << kEquipSlotOffHand);
        if ((subMask & kRangedWeaponMask) != 0)
            mask |= (std::uint32_t(1u) << kEquipSlotRanged);
        return mask;
    }

    std::uint32_t mask = 0;
    if (invMask & (1 << 1))                          // INVTYPE_HEAD
        mask |= std::uint32_t(1u) << kEquipSlotHead;
    if (invMask & (1 << 2))                          // INVTYPE_NECK
        mask |= std::uint32_t(1u) << kEquipSlotNeck;
    if (invMask & (1 << 3))                          // INVTYPE_SHOULDERS
        mask |= std::uint32_t(1u) << kEquipSlotShoulders;
    if (invMask & ((1 << 5) | (1 << 20)))            // INVTYPE_CHEST, INVTYPE_ROBE
        mask |= std::uint32_t(1u) << kEquipSlotChest;
    if (invMask & (1 << 7))                          // INVTYPE_LEGS
        mask |= std::uint32_t(1u) << kEquipSlotLegs;
    if (invMask & (1 << 8))                          // INVTYPE_FEET
        mask |= std::uint32_t(1u) << kEquipSlotFeet;
    if (invMask & (1 << 9))                          // INVTYPE_WRISTS
        mask |= std::uint32_t(1u) << kEquipSlotWrists;
    if (invMask & (1 << 10))                         // INVTYPE_HANDS
        mask |= std::uint32_t(1u) << kEquipSlotHands;
    if (invMask & ((1 << 14) | (1 << 23)))           // INVTYPE_SHIELD, INVTYPE_HOLDABLE
        mask |= std::uint32_t(1u) << kEquipSlotOffHand;
    if (invMask & (1 << 16))                         // INVTYPE_CLOAK
        mask |= std::uint32_t(1u) << kEquipSlotBack;
    if (mask == 0 && (subMask & (1 << 6)) != 0)      // ITEM_SUBCLASS_ARMOR_SHIELD
        mask |= std::uint32_t(1u) << kEquipSlotOffHand;
    return mask;
}

// Quick slot filter before Item::IsFitToSpellRequirements: narrows the
// catalogue to enchants that can land on equipSlot.
inline bool EnchantSlotMatchesEquipSlot(TortoiseBots::GuildOrders::EnchantSlot enchantSlot, std::uint8_t equipSlot)
{
    using TortoiseBots::GuildOrders::EnchantSlot;
    switch (enchantSlot)
    {
        case EnchantSlot::Chest:         return equipSlot == kEquipSlotChest;
        case EnchantSlot::Boots:         return equipSlot == kEquipSlotFeet;
        case EnchantSlot::Bracer:        return equipSlot == kEquipSlotWrists;
        case EnchantSlot::Gloves:        return equipSlot == kEquipSlotHands;
        case EnchantSlot::Cloak:         return equipSlot == kEquipSlotBack;
        case EnchantSlot::Shield:        return equipSlot == kEquipSlotOffHand;
        case EnchantSlot::Weapon:        return equipSlot == kEquipSlotMainHand || equipSlot == kEquipSlotOffHand;
        case EnchantSlot::TwoHandWeapon: return equipSlot == kEquipSlotMainHand;
        case EnchantSlot::Unknown:       return false;
    }
    return false;
}

// Whether a permanent enchant with resolved minimum character level is
// eligible for a bot's gear piece.
//
// - Bots below minEnchantingBotLevel (default 10) wear no enchants.
// - Only green (uncommon) or better items are enchanted; grey and white stay bare.
// - Quality margin mirrors SpecEnchantLevelMargin (green 5, blue+ 0).
inline bool FallbackEnchantAllowedForLevel(std::uint32_t minLevel, std::uint32_t botLevel,
    std::uint32_t minEnchantingBotLevel, std::uint8_t itemQuality)
{
    if (botLevel < minEnchantingBotLevel)
        return false;
    if (itemQuality < TortoiseBots::enchant::kQualityUncommon)
        return false;
    if (minLevel == 0)
        return false;
    std::uint32_t const margin = TortoiseBots::enchant::SpecEnchantLevelMargin(itemQuality);
    return minLevel + margin <= botLevel;
}

inline bool FallbackEnchantAllowed(std::uint32_t reqSkill, std::uint32_t botLevel,
    std::uint32_t minEnchantingBotLevel, std::uint8_t itemQuality)
{
    if (reqSkill == 0)
        return false;
    return FallbackEnchantAllowedForLevel(EnchantMinLevelForSkill(reqSkill), botLevel, minEnchantingBotLevel, itemQuality);
}

// Deterministic ranking among eligible fallback enchants:
// 1. Any spec-scored enchant (score > 0) beats a combat-fallback-only enchant (score == 0).
// 2. Higher spec stat weight wins.
// 3. Ties prefer the higher level tier so picks climb the ladder with the bot.
// 4. Remaining ties prefer the lower spell id.
inline bool FallbackEnchantRankBetter(std::uint32_t score, bool combatFallback, std::uint32_t minLevel, std::uint32_t spellId,
    std::uint32_t bestScore, std::uint32_t bestMinLevel, std::uint32_t bestSpellId)
{
    if (spellId == 0 || (score == 0 && !combatFallback))
        return false;
    if (bestSpellId == 0)
        return true;
    bool const hasScore = score > 0;
    bool const bestHasScore = bestScore > 0;
    if (hasScore != bestHasScore)
        return hasScore;
    if (hasScore && score != bestScore)
        return score > bestScore;
    if (minLevel != bestMinLevel)
        return minLevel > bestMinLevel;
    return spellId < bestSpellId;
}

inline bool FallbackEnchantBetter(std::uint32_t score, std::uint32_t reqSkill, std::uint32_t spellId,
    std::uint32_t bestScore, std::uint32_t bestReqSkill, std::uint32_t bestSpellId)
{
    return FallbackEnchantRankBetter(score, false, reqSkill, spellId, bestScore, bestReqSkill, bestSpellId);
}

} // namespace gear
} // namespace TortoiseBots
