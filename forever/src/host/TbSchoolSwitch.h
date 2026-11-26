// The core reads of the spell-school switch (host/TbSchool.cpp): one immunity source per read and one name lookup.
//
//   * the template mask: the creature's CreatureImmunities row, rebuilt into `1 << school` bits (the same read the damage
//     rotation's own immunity gate uses);
//   * the aura read: Unit::IsImmunedToDamage(SpellSchoolMask), the core's own "this school does nothing to it", which also
//     covers an aura applied after the template (Ice Block, a scripted immunity) and the template row again;
//   * the damage-taken multiplier: Unit::GetTotalAuraMultiplierByMiscMask(SPELL_AURA_MOD_DAMAGE_PERCENT_TAKEN, 1 << school),
//     the exact factor Unit::CalculateDamageTaken multiplies by, so the Death Talon frost vulnerability (spells 22277-22281)
//     is the number the bot compares.
//
// The name lookup is the only place a CSV row is turned into an id: the spell store is scanned once per wanted name (the table
// is 22 names, at OnWorldInitialized only) and the id handed to the spell mirror, whose `School` field is what the row is
// compared against (never a guess from the name).
#pragma once

#include "Creature.h"
#include "CreatureData.h"
#include "SharedDefines.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "Unit.h"

#include "compat/TbSpellEntry.h"        // SpellProto: the mirror the school compares against

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

namespace TbSchoolSwitch
{
// The creature template's school immunity: 0 for a unit that is not a creature, has no template or has no row.
inline std::uint32_t TemplateImmuneMask(Unit const* target)
{
    if (!target || !target->IsCreature())
        return 0;
    CreatureTemplate const* const info = static_cast<Creature const*>(target)->GetCreatureTemplate();
    CreatureImmunities const* const row = info ? SpellMgr::GetCreatureImmunities(info->CreatureImmunitiesId) : nullptr;
    if (!row)
        return 0;
    std::uint32_t mask = 0;
    for (std::size_t school = 0; school < row->School.size() && school < 7; ++school)
        if (row->School[school])
            mask |= 1u << school;
    return mask;
}

// The core's own immunity answer for one school (its auras and its template row).
inline bool AuraImmune(Unit const* target, int school)
{
    if (!target || school < 0 || school >= 7)
        return false;
    return target->IsImmunedToDamage(SpellSchoolMask(1u << school));
}

// 100 * the core's damage-taken multiplier for one school, rounded and kept inside an int16 (100 = plain damage).
inline int TakenPct(Unit const* target, int school)
{
    if (!target || school < 0 || school >= 7)
        return 100;
    float const multiplier = target->GetTotalAuraMultiplierByMiscMask(SPELL_AURA_MOD_DAMAGE_PERCENT_TAKEN, 1u << school);
    long const pct = std::lround(100.0f * multiplier);
    if (pct < 0)
        return 0;
    if (pct > 32767)
        return 32767;
    return int(pct);
}

// Resolve a spell name to the id of the first (lowest) spell of that name and the school the mirror has for it. False when
// no spell carries the name.
inline bool ResolveByName(std::string const& name, std::uint32_t& spellId, std::uint32_t& school)
{
    spellId = 0;
    school = 0;
    if (name.empty() || !sSpellMgr)
        return false;
    std::uint32_t best = 0;
    sSpellMgr->ForEachSpellInfo([&name, &best](SpellInfo const* info)
    {
        if (best || !info || !info->SpellName)
            return;
        char const* const text = (*info->SpellName)[LOCALE_enUS];
        if (text && name == text)
            best = info->Id;
    });
    if (!best)
        return false;
    SpellEntry const* const entry = tbcompat::SpellProto(best);
    if (!entry)
        return false;
    spellId = entry->Id;
    school = entry->School;
    return true;
}
} // namespace TbSchoolSwitch
