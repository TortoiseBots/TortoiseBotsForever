#pragma once

#include "DB2Stores.h"
#include "ItemEnchantmentMgr.h"
#include "ItemTemplate.h"
#include "SpellInfo.h"
#include "SpellMgr.h"

#include <algorithm>
#include <string>

namespace tbhost
{
// The legacy on-use/on-equip item slots (the client's Spells[0..4]); a DB2 effect row keeps that index in LegacySlotIndex.
constexpr uint32 MAX_ITEM_EFFECT_SLOTS = 5;

namespace detail
{
inline bool DamageUsesStores(ItemTemplate const* tpl)
{
    uint32 quality = tpl->GetQuality();
    if (quality == ITEM_QUALITY_HEIRLOOM)
        quality = ITEM_QUALITY_RARE;
    if (tpl->GetClass() != ITEM_CLASS_WEAPON || quality > ITEM_QUALITY_ARTIFACT)
        return false;

    switch (tpl->GetInventoryType())
    {
        case INVTYPE_AMMO:
        case INVTYPE_2HWEAPON:
        case INVTYPE_RANGED:
        case INVTYPE_THROWN:
        case INVTYPE_RANGEDRIGHT:
        case INVTYPE_WEAPON:
        case INVTYPE_WEAPONMAINHAND:
        case INVTYPE_WEAPONOFFHAND:
            return true;
        default:
            return false;
    }
}

inline std::string MissingDamageReason(uint32 itemLevel)
{
    struct Store { char const* Name; bool Present; };
    Store const stores[] =
    {
        { "ItemDamageAmmo",          sItemDamageAmmoStore.LookupEntry(itemLevel) != nullptr },
        { "ItemDamageOneHand",       sItemDamageOneHandStore.LookupEntry(itemLevel) != nullptr },
        { "ItemDamageOneHandCaster", sItemDamageOneHandCasterStore.LookupEntry(itemLevel) != nullptr },
        { "ItemDamageTwoHand",       sItemDamageTwoHandStore.LookupEntry(itemLevel) != nullptr },
        { "ItemDamageTwoHandCaster", sItemDamageTwoHandCasterStore.LookupEntry(itemLevel) != nullptr },
    };

    std::string missing;
    for (Store const& store : stores)
    {
        if (store.Present)
            continue;
        if (!missing.empty())
            missing += ", ";
        missing += store.Name;
    }
    return missing.empty() ? std::string() : "no row for item level " + std::to_string(itemLevel) + " in " + missing;
}

inline bool ArmorUsesStores(ItemTemplate const* tpl, bool& shield)
{
    shield = false;
    uint32 quality = tpl->GetQuality();
    if (quality == ITEM_QUALITY_HEIRLOOM)
        quality = ITEM_QUALITY_RARE;
    if (quality > ITEM_QUALITY_ARTIFACT || tpl->GetClass() != ITEM_CLASS_ARMOR)
        return false;

    uint32 const subClass = tpl->GetSubClass();
    if (subClass == ITEM_SUBCLASS_ARMOR_SHIELD)
    {
        shield = true;
        return true;
    }
    return subClass >= ITEM_SUBCLASS_ARMOR_CLOTH && subClass <= ITEM_SUBCLASS_ARMOR_PLATE;
}

inline std::string MissingArmorReason(ItemTemplate const* tpl, uint32 itemLevel, bool shield)
{
    if (shield)
        return sItemArmorShieldStore.LookupEntry(itemLevel) ? std::string()
            : "no ItemArmorShield row for item level " + std::to_string(itemLevel);

    std::string reason;
    if (!sItemArmorQualityStore.LookupEntry(itemLevel))
        reason = "no ItemArmorQuality row for item level " + std::to_string(itemLevel);
    if (!sItemArmorTotalStore.LookupEntry(itemLevel))
        reason += (reason.empty() ? "" : "; ") + std::string("no ItemArmorTotal row for item level ") + std::to_string(itemLevel);

    uint32 const inventoryType = uint32(tpl->GetInventoryType());
    if (!sArmorLocationStore.LookupEntry(inventoryType == INVTYPE_ROBE ? INVTYPE_CHEST : inventoryType))
        reason += (reason.empty() ? "" : "; ") + std::string("no ArmorLocation row for inventory type ") + std::to_string(inventoryType);
    return reason;
}
} // namespace detail

inline int32 GetBaseStatValue(ItemTemplate const* tpl, uint32 index)
{
    static constexpr float Scale = 0.0001f;
    if (!tpl || index >= MAX_ITEM_PROTO_STATS)
        return 0;

    float const points = GetRandomPropertyPoints(tpl->GetBaseItemLevel(), tpl->GetQuality(), uint32(tpl->GetInventoryType()), tpl->GetSubClass());
    if (points == 0.0f)
        return 0;

    float const value = float(tpl->GetStatPercentEditor(index)) * points * Scale;
    return int32(value < 0.0f ? value - 0.5f : value + 0.5f);
}

inline int32 GetItemStatTotal(ItemTemplate const* tpl, ItemModType mod)
{
    if (!tpl)
        return 0;
    int32 total = 0;
    for (uint32 i = 0; i < MAX_ITEM_PROTO_STATS; ++i)
        if (int32(tpl->GetStatModifierBonusStat(i)) == int32(mod))
            total += GetBaseStatValue(tpl, i);
    return total;
}

inline int32 GetItemResistance(ItemTemplate const* tpl, uint32 school)
{
    if (!tpl)
        return 0;
    // "+X to all resistances" reaches fire, nature, frost, shadow and arcane, but not holy.
    switch (school)
    {
        case SPELL_SCHOOL_HOLY:
            return GetItemStatTotal(tpl, ITEM_MOD_HOLY_RESISTANCE);
        case SPELL_SCHOOL_FIRE:
            return GetItemStatTotal(tpl, ITEM_MOD_FIRE_RESISTANCE) + GetItemStatTotal(tpl, ITEM_MOD_CLASSIC_RESISTANCE_ALL_SCHOOLS);
        case SPELL_SCHOOL_NATURE:
            return GetItemStatTotal(tpl, ITEM_MOD_NATURE_RESISTANCE) + GetItemStatTotal(tpl, ITEM_MOD_CLASSIC_RESISTANCE_ALL_SCHOOLS);
        case SPELL_SCHOOL_FROST:
            return GetItemStatTotal(tpl, ITEM_MOD_FROST_RESISTANCE) + GetItemStatTotal(tpl, ITEM_MOD_CLASSIC_RESISTANCE_ALL_SCHOOLS);
        case SPELL_SCHOOL_SHADOW:
            return GetItemStatTotal(tpl, ITEM_MOD_SHADOW_RESISTANCE) + GetItemStatTotal(tpl, ITEM_MOD_CLASSIC_RESISTANCE_ALL_SCHOOLS);
        case SPELL_SCHOOL_ARCANE:
            return GetItemStatTotal(tpl, ITEM_MOD_ARCANE_RESISTANCE) + GetItemStatTotal(tpl, ITEM_MOD_CLASSIC_RESISTANCE_ALL_SCHOOLS);
        default:
            return 0;
    }
}

inline bool CheckItemCompleteness(ItemTemplate const* tpl, std::string* reason = nullptr)
{
    if (!tpl)
    {
        if (reason)
            *reason = "null template";
        return false;
    }

    uint32 const itemLevel = tpl->GetBaseItemLevel();
    std::string combined;
    if (detail::DamageUsesStores(tpl))
    {
        std::string const missing = detail::MissingDamageReason(itemLevel);
        if (!missing.empty())
            combined = missing;
    }

    bool shieldSubclass = false;
    if (detail::ArmorUsesStores(tpl, shieldSubclass))
    {
        std::string const armorMissing = detail::MissingArmorReason(tpl, itemLevel, shieldSubclass);
        if (!armorMissing.empty())
        {
            if (!combined.empty())
                combined += "; ";
            combined += armorMissing;
        }
    }

    if (reason)
        *reason = combined;
    return combined.empty();
}

inline bool IsItemTemplateUsable(ItemTemplate const* tpl)
{
    return tpl && CheckItemCompleteness(tpl);
}

// Guards ItemTemplate::GetDamage() -> GetTableDPS() against AssertEntry aborts on missing ItemDamage* rows.
inline bool GetSafeItemDamage(ItemTemplate const* tpl, float& minDamage, float& maxDamage)
{
    minDamage = 0.0f;
    maxDamage = 0.0f;
    if (!tpl)
        return false;
    if (!detail::DamageUsesStores(tpl))
        return true;

    uint32 const itemLevel = tpl->GetBaseItemLevel();
    if (!detail::MissingDamageReason(itemLevel).empty())
        return false;

    tpl->GetDamage(itemLevel, minDamage, maxDamage);
    return true;
}

// Raw stackable column clamped to >= 0; ItemTemplate::GetMaxStackSize() turns <= 0 or INT_MAX into 0x7FFFFFFE.
inline uint32 GetItemStackable(ItemTemplate const* tpl)
{
    if (!tpl || !tpl->ExtendedData)
        return 0;
    return uint32(std::max<int32>(0, tpl->ExtendedData->Stackable));
}

inline uint32 GetItemRequiredLevel(ItemTemplate const* tpl)
{
    return tpl ? uint32(std::max<int32>(0, tpl->GetBaseRequiredLevel())) : 0;
}

inline uint32 GetItemEffectSpellId(ItemEffectEntry const* effect)
{
    return effect ? uint32(std::max<int32>(0, effect->SpellID)) : 0;
}

inline uint32 GetItemEffectCategory(ItemEffectEntry const* effect)
{
    if (!effect)
        return 0;
    if (effect->SpellCategoryID)
        return effect->SpellCategoryID;
    uint32 const spellId = GetItemEffectSpellId(effect);
    if (spellId)
        if (SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE))
            return spellInfo->GetCategory();
    return 0;
}

inline ItemEffectEntry const* GetItemEffectBySlot(ItemTemplate const* tpl, uint8 slot)
{
    if (!tpl)
        return nullptr;
    for (ItemEffectEntry const* effect : tpl->Effects)
        if (effect && effect->LegacySlotIndex == slot)
            return effect;
    return nullptr;
}
} // namespace tbhost
