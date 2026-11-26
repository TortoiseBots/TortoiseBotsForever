#pragma once

#include "ClassicSpellValue.h"
#include "SharedDefines.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "Unit.h"

#include <cmath>
#include <cstring>

namespace TbSpellHelpers
{
inline uint32 SchoolId(uint32 schoolMask)
{
    if (!schoolMask)
        return 0;
    for (uint32 i = 0; i < 8; ++i)
        if (schoolMask & (1u << i))
            return i;
    return 0;
}

inline char const* SpellName(SpellInfo const* info, LocaleConstant loc = LOCALE_enUS)
{
    if (!info || !info->SpellName)
        return "";
    char const* name = (*info->SpellName)[loc];
    if (!name)
        return "";
    // hotfixes.spell_name renames Curse of Agony/Doom to Bane of Agony/Doom; legacy action lookups use the Classic names.
    if (loc == LOCALE_enUS)
    {
        if ((info->Id == 980 || info->Id == 1014) && std::strcmp(name, "Bane of Agony") == 0)
            return "Curse of Agony";
        if (info->Id == 603 && std::strcmp(name, "Bane of Doom") == 0)
            return "Curse of Doom";
    }
    return name;
}

inline int32 EffectBasePoints(SpellInfo const* info, uint32 effIdx)
{
    if (!info || effIdx >= info->GetEffects().size())
        return 0;
    if (ClassicSpellValue::Value const* vanilla = sSpellMgr->GetClassicSpellValue(info->Id, effIdx))
        return vanilla->BasePoints;
    return int32(std::lround(info->GetEffects()[effIdx].BasePoints)) - 1;
}

inline int32 EffectSimpleValue(SpellInfo const* info, uint32 effIdx)
{
    if (!info || effIdx >= info->GetEffects().size())
        return 0;
    return EffectBasePoints(info, effIdx) + 1;
}

inline int32 EffectDieSides(SpellInfo const* info, uint32 effIdx)
{
    if (!info || effIdx >= info->GetEffects().size())
        return 0;
    if (ClassicSpellValue::Value const* vanilla = sSpellMgr->GetClassicSpellValue(info->Id, effIdx))
        return vanilla->DieSides;
    return 1;
}

inline float EffectRealPointsPerLevel(SpellInfo const* info, uint32 effIdx)
{
    if (!info || effIdx >= info->GetEffects().size())
        return 0.0f;
    if (ClassicSpellValue::Value const* vanilla = sSpellMgr->GetClassicSpellValue(info->Id, effIdx))
        return vanilla->PointsPerLevel;
    return info->GetEffects()[effIdx].RealPointsPerLevel;
}

inline float EffectPointsPerComboPoint(SpellInfo const* info, uint32 effIdx)
{
    if (!info || effIdx >= info->GetEffects().size())
        return 0.0f;
    if (ClassicSpellValue::Value const* vanilla = sSpellMgr->GetClassicSpellValue(info->Id, effIdx))
        return vanilla->PointsPerCombo;
    return info->GetEffects()[effIdx].PointsPerResource;
}

inline float EffectBonusCoefficient(SpellInfo const* info, uint32 effIdx)
{
    if (!info || effIdx >= info->GetEffects().size())
        return 0.0f;
    float const fallback = info->GetEffects()[effIdx].BonusCoefficient;
    if (ClassicSpellValue::Value const* vanilla = sSpellMgr->GetClassicSpellValue(info->Id, effIdx))
        return vanilla->BonusCoefficient >= 0.0f ? vanilla->BonusCoefficient : fallback;
    return fallback;
}

inline bool IsPassive(uint32 spellId)
{
    SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    return info && info->IsPassive();
}

inline bool IsAutocastable(uint32 spellId)
{
    SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    return info && info->IsAutocastable();
}

inline Powers PowerType(SpellInfo const* info)
{
    if (!info || !info->PowerCosts[0])
        return POWER_MANA;
    return Powers(info->PowerCosts[0]->PowerType);
}

inline uint32 ManaCost(SpellInfo const* info)
{
    if (!info)
        return 0;
    SpellPowerEntry const* const power = info->PowerCosts[0];
    if (!power)
        return 0;
    if (power->PowerType == POWER_MANA && ClassicSpellValue::AppliesToSpell(info->Id))
        if (ClassicSpellValue::Cost const* vanilla = sSpellMgr->GetClassicSpellCost(info->Id))
            return uint32(vanilla->ManaCost);
    return uint32(power->ManaCost);
}

inline uint32 ManaCostPct(SpellInfo const* info)
{
    if (!info)
        return 0;
    SpellPowerEntry const* const power = info->PowerCosts[0];
    if (!power)
        return 0;
    if (power->PowerType == POWER_MANA && ClassicSpellValue::AppliesToSpell(info->Id))
        if (ClassicSpellValue::Cost const* vanilla = sSpellMgr->GetClassicSpellCost(info->Id))
            return vanilla->ManaCostPct > 0 ? uint32(vanilla->ManaCostPct) : 0;
    return power->PowerCostPct > 0.0f ? uint32(power->PowerCostPct) : 0;
}

inline uint32 PowerCost(SpellInfo const* info, Unit const* caster)
{
    if (!info || !info->PowerCosts[0])
        return 0u;
    Optional<SpellPowerCost> cost = info->CalcPowerCost(Powers(info->PowerCosts[0]->PowerType), false, caster, info->GetSchoolMask());
    return cost ? uint32(cost->Amount) : 0u;
}

inline bool IsImmuneToSpellEffect(Unit const* target, SpellInfo const* info, uint32 effIdx, bool castOnSelf, WorldObject const* caster)
{
    if (!target || !info || effIdx >= info->GetEffects().size())
        return false;
    SpellEffectInfo const& effect = info->GetEffect(SpellEffIndex(effIdx));
    if (effect.Effect == SPELL_EFFECT_INTERRUPT_CAST && (target->GetMechanicImmunityMask() & (uint64(1) << MECHANIC_INTERRUPT)))
        return true;
    return target->IsImmunedToSpellEffect(info, effect, castOnSelf ? static_cast<WorldObject const*>(target) : caster);
}

inline bool IsImmuneToSpell(Unit const* target, SpellInfo const* info, bool castOnSelf, WorldObject const* caster)
{
    if (!target || !info)
        return false;
    return target->IsImmunedToSpell(info, MAX_EFFECT_MASK, castOnSelf ? static_cast<WorldObject const*>(target) : caster);
}

inline bool IsImmuneToDamage(Unit const* target, SpellInfo const* info, WorldObject const* caster)
{
    if (!target || !info)
        return false;
    return target->IsImmunedToDamage(caster, info);
}
} // namespace TbSpellHelpers
