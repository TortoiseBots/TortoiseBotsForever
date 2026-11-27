
#include "playerbot/playerbot.h"
#include "PartyMemberToResurrect.h"

#include <algorithm>

#include "playerbot/ServerFacade.h"
using namespace ai;

class IsTargetOfResurrectSpell : public SpellEntryPredicate
{
public:
    virtual bool Check(SpellInfo const* spell) override
    {
        for (size_t i = 0, n = std::min<size_t>(3, spell->GetEffects().size()); i < n; ++i)
        {
            uint32 eff = spell->GetEffects()[i].Effect;
            if (eff == SPELL_EFFECT_RESURRECT ||
                eff == SPELL_EFFECT_RESURRECT_NEW ||
                eff == SPELL_EFFECT_SELF_RESURRECT)
                return true;
        }
        return false;
    }

};

class FindDeadPlayer : public FindPlayerPredicate, public PlayerbotAIAware
{
public:
    FindDeadPlayer(PlayerbotAI* ai, PartyMemberValue* value) : PlayerbotAIAware(ai), value(value) {}

    virtual bool Check(Unit* unit) override
    {
        Player* player = dynamic_cast<Player*>(unit);

        if (player)
        {
			if (player->HasPlayerFlag(static_cast<PlayerFlags>(PLAYER_FLAGS_GHOST)) && player->InBattleground())
				return false;
		}

        // Leave range handling to the resurrection action's reach prerequisite.
        // Filtering here made a corpse disappear before the mature movement
        // action could close to spell range.
        return player && !player->IsResurrectRequested() &&
            sServerFacade.getDeathState(player) == CORPSE &&
            !value->IsTargetOfSpellCast(player, predicate);
    }

private:
    PartyMemberValue* value;
    IsTargetOfResurrectSpell predicate;
};

Unit* PartyMemberToResurrect::Calculate()
{
	FindDeadPlayer finder(ai, this);
    return FindPartyMember(finder);
}
