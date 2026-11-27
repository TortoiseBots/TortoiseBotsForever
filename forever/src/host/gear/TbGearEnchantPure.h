// Level-appropriate permanent enchant selection for gear seeding and regear
// when the level-60 armory spec table (TbSpecEnchantPure.h) has no rule for
// the bot's level or slot. Core-free so the rules stay unit tested standalone
// (forever/tools/test_gear_enchant_policy.cpp).
#pragma once

#include "host/TbSpecEnchantPure.h"
#include "runtime/GuildOrderEnchantPolicy.h"

#include <cstdint>

namespace TortoiseBots
{
namespace gear
{

// EquipmentSlots values mirrored as literals so this header never includes a
// core header.
inline constexpr std::uint8_t kEquipSlotChest = 4;
inline constexpr std::uint8_t kEquipSlotFeet = 7;
inline constexpr std::uint8_t kEquipSlotWrists = 8;
inline constexpr std::uint8_t kEquipSlotHands = 9;
inline constexpr std::uint8_t kEquipSlotBack = 14;
inline constexpr std::uint8_t kEquipSlotMainHand = 15;
inline constexpr std::uint8_t kEquipSlotOffHand = 16;

// Minimum character level implied by an enchanting skill requirement:
// Classic/Forever profession skill caps at 5x character level.
inline std::uint32_t EnchantMinLevelForSkill(std::uint32_t reqSkill)
{
    if (reqSkill == 0)
        return 0;
    std::uint32_t const level = (reqSkill + 4u) / 5u;
    return level > 60u ? 60u : level;
}

// Quick slot filter before Item::IsFitToSpellRequirements: narrows the
// catalogue to enchants that can land on equipSlot. The core fit check still
// runs afterwards so a 2H enchant never lands on a 1H weapon and a shield
// enchant never lands on an off-hand weapon.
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

// Whether a permanent enchant from the server's enchanting catalogue is
// eligible for a bot's gear piece when the level-60 spec table has no rule.
//
// - Bots below minEnchantingBotLevel (default 10) wear no enchants.
// - Poor (grey) items stay bare.
// - reqSkill == 0 entries have neither a trainer nor a recipe rank (reputation
//   and raid rewards) and are skipped so seeded gear stays world-appropriate.
// - Quality margin mirrors SpecEnchantLevelMargin (white 10, green 5, blue+ 0).
inline bool FallbackEnchantAllowed(std::uint32_t reqSkill, std::uint32_t botLevel,
    std::uint32_t minEnchantingBotLevel, std::uint8_t itemQuality)
{
    if (botLevel < minEnchantingBotLevel)
        return false;
    if (itemQuality <= TortoiseBots::enchant::kQualityPoor)
        return false;
    if (reqSkill == 0)
        return false;
    std::uint32_t const minLevel = EnchantMinLevelForSkill(reqSkill);
    std::uint32_t const margin = TortoiseBots::enchant::SpecEnchantLevelMargin(itemQuality);
    return minLevel + margin <= botLevel;
}

// Deterministic ranking among eligible fallback enchants: higher spec stat
// weight wins; ties prefer the higher skill tier so picks climb the ladder
// with the bot; remaining ties prefer the lower spell id.
inline bool FallbackEnchantBetter(std::uint32_t score, std::uint32_t reqSkill, std::uint32_t spellId,
    std::uint32_t bestScore, std::uint32_t bestReqSkill, std::uint32_t bestSpellId)
{
    if (score == 0 || spellId == 0)
        return false;
    if (bestSpellId == 0)
        return true;
    if (score != bestScore)
        return score > bestScore;
    if (reqSkill != bestReqSkill)
        return reqSkill > bestReqSkill;
    return spellId < bestSpellId;
}

} // namespace gear
} // namespace TortoiseBots
