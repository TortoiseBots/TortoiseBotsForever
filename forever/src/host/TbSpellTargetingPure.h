// Which side of the cast gate a spell may be aimed at. Core-free, so a unit test proves it (forever/tools/test_spell_targeting.cpp);
// both target-alignment gates in PlayerbotAISpells.cpp ask it before they answer SPELL_FAILED_TARGET_ENEMY / _FRIENDLY.
#pragma once

#include <cstdint>

namespace TortoiseBots
{
namespace spelltarget
{
// The core classifies a spell from its effects, and that answer is right for
// every spell but the ones listed below. Victory Rush (402927) is an attack on
// an enemy that also heals the warrior; SpellInfo::IsPositive() reports it
// positive because of the heal, so the gate refused every cast on a mob with
// SPELL_FAILED_TARGET_ENEMY (134) - 176 times in one live window with the
// killing-blow aura up and a target in melee. Swift Judgement (1310994) has one
// script effect on an enemy target and no effect the core reads as harmful
// (SpellEffect.db2: effect 77, implicit target 6), so SpellInfo::IsPositive()
// answers positive and the gate refused it on a mob - the Protection row was
// never a candidate in a live window. Aspect of the Viper (415423) is the other
// way round: a self mana-regen aspect the core reads as harmful, so the gate
// refused every self cast with SPELL_FAILED_TARGET_FRIENDLY (136) and the
// low-mana row could never fire. A listed spell is harmful (or friendly) for
// targeting regardless of the core's answer. The list changes only which
// target the gate accepts, never what the spell does, and a spell that is not
// listed keeps the core's answer.
inline bool TargetsEnemy(std::uint32_t spellId, bool positiveByCore)
{
    switch (spellId)
    {
        case 402927: // Victory Rush (Warrior): damage plus a self heal, enemy target
            return true;
        case 1310994: // Swift Judgement (Paladin): a script effect on an enemy, no harmful effect the core sees
            return true;
        case 20271:   // Judgement (Paladin): the same shape as Swift Judgement (one script effect that casts the seal's
                      // judgement on the enemy, classic_spell_pal_judgement); the gate refused it on every mob, 134
            return true;
        case 415423: // Aspect of the Viper (Hunter): a self buff the core reads as harmful
            return false;
        default:
            return !positiveByCore;
    }
}
}
}
