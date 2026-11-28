// The bot AI's death bookkeeping on ForeverCore: see host/TbHostBehaviourFeed.h. Built only with TORTOISEBOTS_SLICE1
// (CMakeLists.txt): the AI that owns the two fields does not exist in the option-OFF build.
#include "host/TbHostBehaviourFeed.h"

#include "Player.h"
#include "Unit.h"

#include "playerbot/PlayerbotAI.h"
#include "PlayerbotAIStorage.h"

namespace tbhost
{
namespace botai
{

void NoteDamager(Unit* victim, Unit* attacker)
{
    if (!victim || !attacker || attacker == victim || !victim->IsPlayer())
        return;
    if (PlayerbotAI* ai = GET_PLAYERBOT_AI(victim->ToPlayer()))
        ai->NoteDamager(attacker);
}

void NoteKiller(Unit* victim, Unit* killer)
{
    if (!victim || !victim->IsPlayer())
        return;
    if (PlayerbotAI* ai = GET_PLAYERBOT_AI(victim->ToPlayer()))
        ai->SetLastKiller(killer);
}

} // namespace botai
} // namespace tbhost
