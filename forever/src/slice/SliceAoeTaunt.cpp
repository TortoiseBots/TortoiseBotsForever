// The loose-add area-taunt verdict (AiPlayerbot area taunts): Challenging Shout and Challenging Roar fire only while 3+
// hostile units inside their 10-yard radius are hitting non-tank group members. The trigger and both area-taunt
// cast-time checks read it through AoeTauntStillNeeded, uncached, so a shout queued for loose adds stands down once the
// pack settles, even inside the "trigger active" value's one-second cache. The pure count rules are in
// playerbot/AoeTauntPolicy.h.

#include "playerbot/playerbot.h"
#include "playerbot/AoeTauntPolicy.h"
#include "playerbot/GroupMembers.h"
#include "playerbot/strategy/actions/BossTacticsActions.h"

using namespace ai;

bool ai::AoeTauntStillNeeded(PlayerbotAI*, Player* bot)
{
    if (!bot)
        return false;
    Group* group = bot->GetGroup();
    if (!group)
        return false;
    // The "attackers" value collapses to the focus RTI mark while a "focus rti targets" strategy runs, so a marked pack
    // hides its own loose adds. Count group victims straight from the core instead: every group member (and the bot)
    // reports the units attacking it, before any strategy filter runs. Players are not mobs (PvP: skip them).
    ObjectGuid seen[kAoeTauntMinLooseAdds];
    unsigned loose = 0;
    auto consider = [&](Unit* member) -> bool
    {
        if (!member || !member->IsInWorld())
            return false;
        for (Unit* attacker : member->getAttackers())
        {
            if (!attacker || !attacker->IsAlive() || attacker->IsPlayer() || !attacker->IsInWorld())
                continue;
            bool alreadySeen = false;
            for (unsigned i = 0; i < loose; ++i)
                if (seen[i] == attacker->GetGUID())
                    alreadySeen = true;
            if (alreadySeen)
                continue;
            Unit* const victim = attacker->GetVictim();
            Player* const victimPlayer = victim ? victim->ToPlayer() : nullptr;
            if (!victimPlayer || !group->IsMember(victimPlayer->GetGUID()))
                continue;
            LooseAddCandidate const candidate{ true, PlayerbotAI::IsTank(victimPlayer), bot->GetDistance(attacker) };
            if (!CountsAsLooseAdd(candidate))
                continue;
            seen[loose++] = attacker->GetGUID();
            if (ShouldAoeTaunt(loose))
                return true;
        }
        return false;
    };
    if (consider(bot))
        return true;
    for (Player* member : LiveGroupMembers(group))
        if (consider(member))
            return true;
    return false;
}
