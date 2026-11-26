#pragma once
#include "playerbot/playerbot.h"

#include <algorithm>

namespace ai
{
    // Whether `spellInfo` damages enemies in an area. The ACTION_THREAT_AOE mark covers almost no real area spell in
    // this tree (only blizzard carries it), so keying a veto on the mark alone lets flamestrike, volley, hurricane and
    // the like through: detect area damage from the spell data instead, any effect enumerating enemy units in an area.
    // Threat marks stay untouched (no blast radius into the threat veto).
    //
    // Review PR #584: chains resolve via single-enemy target + jump count (core Spell.cpp:2085-2086,2369-2393), not
    // via area enums, so a chain lightning jump breaks a sheep without ever looking like an area spell. Chain heal is
    // safe: healing actions return early in the callers.
    inline bool IsEnemyAreaSpell(SpellInfo const* spellInfo)
    {
        if (!spellInfo)
            return false;

        auto const& effects = spellInfo->GetEffects();
        size_t const effectCount = std::min<size_t>(MAX_EFFECT_INDEX, effects.size());
        for (size_t i = 0; i < effectCount; ++i)
        {
            uint32 target = effects[i].TargetA.GetTarget();
            if (target == TARGET_UNIT_SRC_AREA_ENEMY ||
                target == TARGET_UNIT_DEST_AREA_ENEMY ||
                target == TARGET_UNIT_CONE_ENEMY_24 ||
                target == TARGET_DEST_DYNOBJ_ENEMY ||
                target == TARGET_DEST_CASTER_UNK_36)
                return true;
            if (effects[i].ChainTargets > 1)
                return true;
        }

        return false;
    }

    inline bool IsEnemyAreaSpell(SpellEntry const* spellInfo)
    {
        return spellInfo ? IsEnemyAreaSpell(GetSpellInfoCompat(spellInfo)) : false;
    }

    // The enemy area of `spellInfo` as the crowd-control guards need it: whether
    // it stands at the cast's destination (else around the caster) and its radius
    // in yards. False when the spell hits no enemy area. Same shape rules as
    // BreaksCcInArea (GenericSpellActions.cpp): dest/ground areas use the spell's
    // target, caster-centred areas and cones the caster, chains jump from the
    // target.
    inline bool EnemyAreaOf(SpellInfo const* spellInfo, bool& atTarget, float& radius)
    {
        if (!spellInfo)
            return false;
        bool area = false;
        atTarget = false;
        radius = 0.0f;
        auto const& effects = spellInfo->GetEffects();
        size_t const effectCount = std::min<size_t>(MAX_EFFECT_INDEX, effects.size());
        for (size_t i = 0; i < effectCount; ++i)
        {
            uint32 const targetA = effects[i].TargetA.GetTarget();
            uint32 const targetB = effects[i].TargetB.GetTarget();
            uint32 const enemyArea =
                (targetA == TARGET_UNIT_SRC_AREA_ENEMY || targetA == TARGET_UNIT_DEST_AREA_ENEMY ||
                 targetA == TARGET_UNIT_CONE_ENEMY_24 || targetA == TARGET_DEST_DYNOBJ_ENEMY ||
                 targetA == TARGET_DEST_CASTER_UNK_36) ? targetA :
                (targetB == TARGET_UNIT_SRC_AREA_ENEMY || targetB == TARGET_UNIT_DEST_AREA_ENEMY ||
                 targetB == TARGET_UNIT_CONE_ENEMY_24 || targetB == TARGET_DEST_DYNOBJ_ENEMY ||
                 targetB == TARGET_DEST_CASTER_UNK_36) ? targetB : 0;
            float effectRadius = effects[i].TargetARadiusEntry ? effects[i].TargetARadiusEntry->Radius : 0.0f;
            if (enemyArea)
            {
                area = true;
                // The pair goes together: the widest effect decides both the radius and where it is centred, so a
                // spell with a destination area and a caster-centred one is judged at the right place.
                bool const atDest = (enemyArea == TARGET_UNIT_DEST_AREA_ENEMY ||
                    enemyArea == TARGET_DEST_DYNOBJ_ENEMY) && targetA != TARGET_SRC_CASTER &&
                    targetA != TARGET_DEST_CASTER;
                if (effectRadius <= 0.0f)
                    if (SpellRangeEntry const* rangeEntry = spellInfo->RangeEntry)
                        effectRadius = SpellRangeMax(rangeEntry);
                if (effectRadius > radius)
                {
                    radius = effectRadius;
                    atTarget = atDest;
                }
            }
            else if (targetA == TARGET_UNIT_TARGET_ENEMY && effects[i].ChainTargets > 1)
            {
                area = true;
                float const chainRadius = spellInfo->DmgClass == SPELL_DAMAGE_CLASS_MELEE ?
                    float(ATTACK_DISTANCE) : float(CHAIN_SPELL_JUMP_RADIUS);
                if (chainRadius > radius)
                {
                    radius = chainRadius;
                    atTarget = true; // a chain jumps from the target
                }
            }
        }
        return area;
    }

    inline bool EnemyAreaOf(SpellEntry const* spellInfo, bool& atTarget, float& radius)
    {
        return spellInfo ? EnemyAreaOf(GetSpellInfoCompat(spellInfo), atTarget, radius) : false;
    }
}
