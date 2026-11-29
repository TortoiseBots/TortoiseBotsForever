#include "playerbot/playerbot.h"
#include "CastCustomSpellAction.h"

#include "playerbot/CastRequestPolicy.h"

using namespace ai;

// The `cast` the two `.bot service` paths and the whisper word run. It takes
// a spell id (or a name the bot knows) and one cast attempt, through the same
// PlayerbotAI::CastSpell the addon's service verb uses, so both surfaces share
// the game's own checks: known spell, cooldown, global cooldown and a cast
// already running. A `.bot service` cast always lands on the bot itself; a
// whisper follows the caller's target.
bool CastCustomSpellAction::Execute(Event& event)
{
    if (!bot || !bot->IsInWorld())
        return false;

    std::string const qualifier = getQualifier();
    std::string const word = castreq::SpellWord(qualifier.empty() ? event.GetParam() : qualifier);
    if (word.empty())
        return false;

    uint32 spellId = castreq::SpellIdWord(word);
    if (!spellId)
        spellId = AI_VALUE2(uint32, "spell id", word);
    if (!spellId)
        return false;

    if (!bot->IsAlive())
        return false;

    Unit* target = nullptr;
    if (!castreq::CastsOnSelf(event.getSource()))
    {
        Player* requester = event.GetOwner();
        if (requester && !requester->GetTarget().IsEmpty())
            target = ai->GetUnit(requester->GetTarget());
        if (!target)
            target = GetTarget();
    }
    if (!target)
        target = bot;

    // Stand and stop before the attempt: the game refuses a moving cast, and a
    // seated bot (drinking) stands up and loses its one attempt.
    if (bot->isMoving())
        ai->StopMoving();
    if (bot->GetStandState() != UNIT_STAND_STATE_STAND)
        bot->SetStandState(UNIT_STAND_STATE_STAND);

    return ai->CastSpell(spellId, target);
}
