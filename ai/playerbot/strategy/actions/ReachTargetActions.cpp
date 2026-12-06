// Implemented inline by ReachTargetActions.h, except the stand-pull leash hook (#945).
#include "ReachTargetActions.h"
#include "playerbot/policy/combat/StandPullLeashPolicy.h"
#include "host/TbGuidKey.h"
#include "MotionMaster.h"
#include "host/run/TbRunPlan.h"
#include <unordered_map>

namespace
{
constexpr uint32 kStandPullWalkBackMs = 3000;
}

int ai::StandPullLeashVerdict(PlayerbotAI* ai, Player* bot, Unit* target, float reachYd, float& wx, float& wy, float& wz)
{
    if (!ai || !bot || !target || !target->IsInWorld() || target->GetMapId() != bot->GetMapId() ||
        sServerFacade.IsFriendlyTo(bot, target))
        return 0;
    // The tank picks up what hits the party; its pullback's anchor already brings it back to the stand.
    if (PlayerbotAI::IsTank(bot, true))
        return 0;
    StandPullLeash leash;
    StandPullReachFacts facts;
    uint64_t tankTarget = 0;
    if (!TortoiseBots::run::StandLeashOfMember(bot, leash.x, leash.y, leash.z, leash.fightMs, facts.tankFighting, tankTarget))
        return 0;
    leash.on = true;
    facts.melee = !ai->IsRanged(bot) && !PlayerbotAI::IsHeal(bot, true);
    facts.bx = bot->GetPositionX();
    facts.by = bot->GetPositionY();
    facts.bz = bot->GetPositionZ();
    facts.tx = target->GetPositionX();
    facts.ty = target->GetPositionY();
    facts.tz = target->GetPositionZ();
    facts.reachYd = reachYd;
    facts.tanksTarget = tankTarget && tankTarget == TortoiseBots::guid::Key(target->GetGUID());
    Unit* const victim = target->GetVictim();
    Player* const victimOwner = victim ? victim->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr;
    facts.targetHitsParty = victimOwner && (victimOwner == bot || bot->IsInSameRaidWith(victimOwner));
    StandPullReach const verdict = StandPullLeashReach(leash, facts, wx, wy, wz);
    if (verdict == StandPullReach::Free)
        return 0;
    // Held, walked to the edge or walked back: a chase of THIS target under way ends first (the core's chase follows a
    // fleeing or evading unit past the edge). Only that chase: a dodge, a follow or a run walk is left alone.
    MotionMaster& mm = *bot->GetMotionMaster();
    if (mm.GetCurrentMovementGeneratorType() == CHASE_MOTION_TYPE && sServerFacade.GetChaseTarget(bot) == target)
    {
        mm.Clear();
        mm.Clear(MOTION_SLOT_DEFAULT);
        mm.MoveIdle();
    }
    if (verdict == StandPullReach::Hold)
        return 1;
    // A point move (to the edge toward the target, or back to it): one per member per kStandPullWalkBackMs (the map's
    // own thread owns its bots: one table per thread), held in between.
    thread_local std::unordered_map<uint64, uint32> lastMove;
    uint32 const now = WorldTimer::getMSTime();
    uint64 const key = TortoiseBots::guid::Key(bot->GetGUID());
    auto const last = lastMove.find(key);
    if (last != lastMove.end() && now - last->second < kStandPullWalkBackMs)
        return 1;
    if (lastMove.size() > 4096)
        lastMove.clear();
    lastMove[key] = now;
    return 2;
}
