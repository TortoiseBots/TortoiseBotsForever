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

inline constexpr std::uint8_t kQualityRare = 3;
inline constexpr std::uint8_t kQualityEpic = 4;

// Three permanent-enchant classes mirroring TB's candidate model:
// - Base: any bot on green+ gear (subject to the level margin).
// - Premium: blue or epic gear only (green items stay on fitting base enchants).
// - HireTier: hired mercenaries only, once their contract tier unlocks that raid/reputation.
enum class EnchantClass : std::uint8_t
{
    Base = 0,
    Premium = 1,
    HireTier = 2,
};

// Premium enchants (blue/epic items only), mirrored from TB's curated premium
// set and mapped to ForeverCore spell ids, plus Forever-only enchants that are
// stronger than the Classic 1.12 enchant for the same slot and level. Green
// gear stays on realistic base enchants (Fiery Weapon, Striking/Impact, common
// armor kits, etc.).
inline bool IsPremiumEnchantSpell(std::uint32_t spellId)
{
    switch (spellId)
    {
        // Armor kits (Forever top-tier)
        case 1254770: // Mystic Rugged Armor Kit (+40 Armor, +6 SP)
        case 1254772: // Forceful Rugged Armor Kit (+40 Armor, +10 AP)
        case 1306907: // Wild Leather Armor Kit (+4 Def, +10 Sta)
        // Boots
        case 1328948: // Enchant Boots - Speed
        // Bracer
        case 20010:   // Enchant Bracer - Superior Strength
        case 20011:   // Enchant Bracer - Superior Stamina
        case 23801:   // Enchant Bracer - Mana Regeneration
        case 23802:   // Enchant Bracer - Healing Power
        case 1217189: // Enchant Bracer - Spell Power
        case 1217203: // Enchant Bracer - Agility (+9 Agi)
        case 1220624: // Enchant Bracer - Greater Spellpower
        case 1248498: // Enchant Bracer - Lesser Healing Power (+16 Heal/+6 SP)
        case 1248500: // Enchant Bracer - Greater Agility (+7 Agi)
        case 1248599: // Enchant Bracer - Superior Agility (+9 Agi)
        case 1248661: // Enchant Bracer - Superior Intellect (+9 Int)
        case 1248665: // Enchant Bracer - Superior Deflection (+9 Def)
        // Chest
        case 20025:   // Enchant Chest - Greater Stats
        case 435903:  // Enchant Chest - Retricutioner
        case 1213616: // Enchant Chest - Living Stats
        // Cloak
        case 25084:   // Enchant Cloak - Subtlety
        case 1219587: // Enchant Cloak - Agility (+5 Agi)
        // Gloves
        case 25072:   // Enchant Gloves - Threat
        case 25073:   // Enchant Gloves - Shadow Power
        case 25074:   // Enchant Gloves - Frost Power
        case 25078:   // Enchant Gloves - Fire Power
        case 25079:   // Enchant Gloves - Healing Power
        case 25080:   // Enchant Gloves - Superior Agility
        case 1213622: // Enchant Gloves - Holy Power
        case 1213626: // Enchant Gloves - Arcane Power
        case 1248640: // Enchant Gloves - Superior Strength
        case 1248645: // Enchant Gloves - Natural Power
        case 1294054: // Enchant Gloves - Lotus Claw
        // Head
        case 432190:  // Wolfshead Trophy
        // Necklace (Forever-only; Classic 1.12 had no neck enchants)
        case 1249019: // Enchant Necklace - Strength
        case 1249057: // Enchant Necklace - Spell Power
        case 1249058: // Enchant Necklace - Healing Power
        case 1249059: // Enchant Necklace - Agility
        case 1249060: // Enchant Necklace - Deflection
        // Off-Hand frill & Shield (Forever-only above Classic)
        case 1219577: // Enchant Off-Hand - Superior Intellect
        case 1219578: // Enchant Off-Hand - Excellent Spirit
        case 1219579: // Enchant Off-Hand - Wisdom
        case 1219581: // Enchant Shield - Excellent Stamina (+12 Sta)
        case 1220623: // Enchant Shield - Critical Strike
        // Ranged
        case 1307050: // SAF-T Ultra Precision Scope (+2% Crit)
        // Weapon / 2H Weapon
        case 20029:   // Enchant Weapon - Icy Chill
        case 20030:   // Enchant 2H Weapon - Superior Impact
        case 20031:   // Enchant Weapon - Superior Striking
        case 20032:   // Enchant Weapon - Lifestealing
        case 20033:   // Enchant Weapon - Unholy Weapon
        case 20034:   // Enchant Weapon - Crusader
        case 22749:   // Enchant Weapon - Spell Power
        case 22750:   // Enchant Weapon - Healing Power
        case 23799:   // Enchant Weapon - Strength
        case 23800:   // Enchant Weapon - Agility
        case 23803:   // Enchant Weapon - Mighty Spirit
        case 23804:   // Enchant Weapon - Mighty Intellect
        case 27837:   // Enchant 2H Weapon - Agility
        case 435481:  // Enchant Weapon - Dismantle
        case 1219580: // Enchant 2H Weapon - Spellblasting
        case 1231128: // Enchant Weapon - Grand Crusader
        case 1231139: // Enchant 2H Weapon - Grand Arcanist
        case 1231164: // Enchant Weapon - Grand Sorcerer
        case 1232172: // Enchant 2H Weapon - Grand Inquisitor
        case 1248510: // Enchant 2H Weapon - Lesser Agility (+15 Agi)
        case 1248511: // Enchant 2H Weapon - Lesser Strength (+15 Str)
        case 1248607: // Enchant 2H Weapon - Mighty Spell Power
        case 1248636: // Enchant 2H Weapon - Mighty Healing Power
        case 1248668: // Enchant 2H Weapon - Strength (+25 Str)
            return true;
        default:
            return false;
    }
}

// Minimum mercenary hire tier (TbHireTiersPure.h: 1 Pre-raid, 2 Zul'Gurub,
// 3 Molten Core, 4 Blackwing Lair, 5 Ahn'Qiraj, 6 Naxxramas) for a faction
// reputation requirement on a formula or enchant item. Any unknown non-zero
// faction defaults to tier 1 so pool bots never receive reputation enchants.
inline std::uint8_t EnchantTierForReputationFaction(std::uint32_t factionId)
{
    switch (factionId)
    {
        case 0:   return 0;
        case 529: return 1; // Argent Dawn
        case 270: return 2; // Zandalar Tribe
        case 59:  return 3; // Thorium Brotherhood
        case 576: return 3; // Timbermaw Hold
        case 609: return 5; // Cenarion Circle
        case 910: return 5; // Brood of Nozdormu
        default:  return 1;
    }
}

// Minimum mercenary hire tier required to wear an enchant spell (0 = base,
// available to any bot). Raid and reputation enchants whose items carry no
// MinFactionID in client data (ZG arcanums/signets, Sapphiron Scourge
// shoulders, Argent Dawn mantles, MC/AQ40 boss drops) are gated here by spell.
inline std::uint8_t EnchantRequiredHireTier(std::uint32_t spellId, std::uint32_t reqRepFaction = 0)
{
    std::uint8_t spellTier = 0;
    switch (spellId)
    {
        // Tier 1 (Pre-raid / Argent Dawn)
        case 22593: // Flame Mantle of the Dawn
        case 22594: // Frost Mantle of the Dawn
        case 22596: // Shadow Mantle of the Dawn
        case 22597: // Nature Mantle of the Dawn
        case 22598: // Arcane Mantle of the Dawn
        case 22599: // Chromatic Mantle of the Dawn
        case 23801: // Enchant Bracer - Mana Regeneration
        case 23802: // Enchant Bracer - Healing Power
        case 460963: // Blessed Flame Mantle of the Dawn
            spellTier = 1;
            break;

        // Tier 2 (Zul'Gurub)
        case 24149:  // Presence of Might
        case 24160:  // Syncretist's Sigil
        case 24161:  // Death's Embrace
        case 24162:  // Falcon's Call
        case 24163:  // Vodouisant's Vigilant Embrace
        case 24164:  // Presence of Sight
        case 24165:  // Hoodoo Hex
        case 24167:  // Prophetic Aura
        case 24168:  // Animist's Caress
        case 24420:  // Zandalar Signet of Serenity
        case 24421:  // Zandalar Signet of Mojo
        case 24422:  // Zandalar Signet of Might
        case 28161:  // Savage Guard
        case 432190: // Wolfshead Trophy
        case 468318: // Animist's Balance
        case 468321: // Animist's Fury
        case 468323: // Animist's Roar
        case 468325: // Falcon's Call
        case 468330: // Syncretist's Sigil
        case 468332: // Syncretist's Crest
        case 468339: // Syncretist's Emblem
        case 468342: // Prophetic Aura
        case 468347: // Death's Embrace
        case 468354: // Vodouisant's Shroud
        case 468359: // Vodouisant's Charm
        case 468362: // Vodouisant's Vigilance
        case 468365: // Hoodoo Hex
        case 468373: // Presence of Might
        case 468380: // Presence of Sight
            spellTier = 2;
            break;

        // Tier 3 (Molten Core / Timbermaw Hold / Thorium Brotherhood / Forever raid-level equivalents)
        case 22725:   // Core Armor Kit
        case 22749:   // Enchant Weapon - Spell Power
        case 22750:   // Enchant Weapon - Healing Power
        case 22779:   // Biznicks 247x128 Accurascope
        case 23799:   // Enchant Weapon - Strength
        case 23800:   // Enchant Weapon - Agility
        case 23803:   // Enchant Weapon - Mighty Spirit
        case 23804:   // Enchant Weapon - Mighty Intellect
        case 27837:   // Enchant 2H Weapon - Agility
        case 463871:  // Enchant Shield - Law of Nature
        case 1219580: // Enchant 2H Weapon - Spellblasting (+65 SP)
        case 1248607: // Enchant 2H Weapon - Mighty Spell Power (+55 SP)
        case 1248636: // Enchant 2H Weapon - Mighty Healing Power (+100 Heal/+34 SP)
        case 1248668: // Enchant 2H Weapon - Strength (+25 Str)
        case 1306907: // Wild Leather Armor Kit (+4 Def, +10 Sta)
        case 1307050: // SAF-T Ultra Precision Scope (+2% Crit)
            spellTier = 3;
            break;

        // Tier 5 (Ahn'Qiraj / Cenarion Circle / Forever AQ40-equivalent glove enchants)
        case 25072:   // Enchant Gloves - Threat
        case 25073:   // Enchant Gloves - Shadow Power
        case 25074:   // Enchant Gloves - Frost Power
        case 25078:   // Enchant Gloves - Fire Power
        case 25079:   // Enchant Gloves - Healing Power
        case 25080:   // Enchant Gloves - Superior Agility
        case 25081:   // Enchant Cloak - Greater Fire Resistance
        case 25082:   // Enchant Cloak - Greater Nature Resistance
        case 25083:   // Enchant Cloak - Stealth
        case 25084:   // Enchant Cloak - Subtlety
        case 25086:   // Enchant Cloak - Dodge
        case 1213622: // Enchant Gloves - Holy Power (+20 Holy)
        case 1213626: // Enchant Gloves - Arcane Power (+20 Arcane)
        case 1248640: // Enchant Gloves - Superior Strength (+15 Str)
        case 1248645: // Enchant Gloves - Natural Power (+20 Nature)
            spellTier = 5;
            break;

        // Tier 6 (Naxxramas / Forever endgame Grand weapon procs)
        case 28163:   // Ice Guard
        case 28165:   // Shadow Guard
        case 29467:   // Power of the Scourge
        case 29475:   // Resilience of the Scourge
        case 29480:   // Fortitude of the Scourge
        case 29483:   // Might of the Scourge
        case 1219511: // Fortitude of the Scourge
        case 1219512: // Might of the Scourge
        case 1231128: // Enchant Weapon - Grand Crusader
        case 1231139: // Enchant 2H Weapon - Grand Arcanist
        case 1231164: // Enchant Weapon - Grand Sorcerer
        case 1232172: // Enchant 2H Weapon - Grand Inquisitor
            spellTier = 6;
            break;

        default:
            break;
    }

    std::uint8_t const repTier = EnchantTierForReputationFaction(reqRepFaction);
    return spellTier > repTier ? spellTier : repTier;
}

inline EnchantClass ClassifyEnchantSpell(std::uint32_t spellId, std::uint32_t reqRepFaction = 0)
{
    if (EnchantRequiredHireTier(spellId, reqRepFaction) > 0)
        return EnchantClass::HireTier;
    if (IsPremiumEnchantSpell(spellId))
        return EnchantClass::Premium;
    return EnchantClass::Base;
}

// Quality and hire-tier gate applied to both spec-table and catalogue picks:
// - Grey and white items stay bare.
// - Premium enchants land only on blue or epic items.
// - Reputation and raid enchants land only on hired mercenaries whose contract
//   tier unlocks that content.
inline bool EnchantPolicyAllowed(bool premium, std::uint8_t requiredHireTier,
    std::uint8_t itemQuality, bool isHired, std::uint8_t hireTier)
{
    if (itemQuality < TortoiseBots::enchant::kQualityUncommon)
        return false;
    if (premium && itemQuality < kQualityRare)
        return false;
    if (requiredHireTier > 0 && (!isHired || hireTier < requiredHireTier))
        return false;
    return true;
}

inline bool EnchantSpellPolicyAllowed(std::uint32_t spellId, std::uint32_t reqRepFaction,
    std::uint8_t itemQuality, bool isHired, std::uint8_t hireTier)
{
    return EnchantPolicyAllowed(
        IsPremiumEnchantSpell(spellId),
        EnchantRequiredHireTier(spellId, reqRepFaction),
        itemQuality, isHired, hireTier);
}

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

inline bool FallbackEnchantAllowedWithPolicy(std::uint32_t minLevel, bool premium, std::uint8_t requiredHireTier,
    std::uint32_t botLevel, std::uint32_t minEnchantingBotLevel, std::uint8_t itemQuality,
    bool isHired, std::uint8_t hireTier)
{
    if (!EnchantPolicyAllowed(premium, requiredHireTier, itemQuality, isHired, hireTier))
        return false;
    return FallbackEnchantAllowedForLevel(minLevel, botLevel, minEnchantingBotLevel, itemQuality);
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
