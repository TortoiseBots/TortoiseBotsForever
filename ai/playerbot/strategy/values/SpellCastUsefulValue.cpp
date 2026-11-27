
#include "playerbot/playerbot.h"
#include "SpellCastUsefulValue.h"
#include "LastSpellCastValue.h"
#include "playerbot/ServerFacade.h"
#include "host/TbSpellHelpers.h"
#include "Spell.h"

using namespace ai;

bool SpellCastUsefulValue::Calculate()
{
    uint32 spellid = AI_VALUE2(uint32, "spell id", qualifier);
	if (!spellid)
		return true; // there can be known alternatives

	SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellid, DIFFICULTY_NONE);
	if (!spellInfo)
		return true; // there can be known alternatives

	if (spellInfo->Attributes & SPELL_ATTR0_ON_NEXT_SWING_NO_DAMAGE ||
		spellInfo->Attributes & SPELL_ATTR0_ON_NEXT_SWING)
	{
		Spell* spell = bot->GetCurrentSpell(CURRENT_MELEE_SPELL);
		if (spell && spell->m_spellInfo && spell->m_spellInfo->Id == spellid && spell->m_spellInfo->IsNextMeleeSwingSpell() && bot->HasUnitState(UNIT_STATE_MELEE_ATTACKING))
			return false;
	}
	else
	{
        uint32 lastSpellId = AI_VALUE(LastSpellCast&, "last spell cast").id;
        if (spellid == lastSpellId)
        {
            Spell* const pSpell = bot->FindCurrentSpellBySpellId(lastSpellId);
            if (pSpell && pSpell->getState() == SPELL_STATE_CHANNELING)
                return false;
        }
	}

    if (spellInfo->IsAutoRepeatRangedSpell() && bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) &&
            bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL)->m_spellInfo &&
            bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL)->m_spellInfo->Id == spellid)
    {
        return false;
    }

    // TODO: workaround
    if (qualifier == "windfury weapon" || qualifier == "flametongue weapon" || qualifier == "frostbrand weapon" ||
            qualifier == "rockbiter weapon" || qualifier == "spellstone")
    {
        Item *item = AI_VALUE2(Item*, "item for spell", spellid);
        if (item && item->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT))
            return false;
    }

    std::set<uint32>& skipSpells = AI_VALUE(std::set<uint32>&, "skip spells list");
    if (skipSpells.find(spellid) != skipSpells.end())
        return false;

    const std::string spellName = TbSpellHelpers::SpellName(spellInfo);
    for (std::set<uint32>::iterator i = skipSpells.begin(); i != skipSpells.end(); ++i)
    {
        SpellInfo const* spell = sSpellMgr->GetSpellInfo(*i, DIFFICULTY_NONE);
        if (!spell)
            continue;

        std::wstring wnamepart;
        if (!Utf8toWStr(TbSpellHelpers::SpellName(spell), wnamepart))
            continue;

        wstrToLower(wnamepart);
        if (!spellName.empty() && spellName.length() == wnamepart.length() && Utf8FitTo(spellName, wnamepart))
            return false;
    }

	return true;
}

bool SpellReadyValue::Calculate()
{
    uint32 spellid = stoi(qualifier);
    if (!spellid)
        return false;

    return sServerFacade.IsSpellReady(bot, spellid);
}
