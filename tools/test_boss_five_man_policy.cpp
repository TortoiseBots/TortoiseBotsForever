#include "../ai/playerbot/BossTacticsFiveManPolicy.h"
#include <cassert>
#include <iostream>
using namespace ai;
int main()
{
    for (uint32_t map:{33u,34u,36u,43u,47u,48u,70u,90u,109u,129u,189u,209u,229u,230u,289u,329u,349u,389u,429u}) assert(FiveManMap(map));
    for (uint32_t map:{0u,1u,249u,309u,409u,469u,509u,531u,533u,532u,807u}) assert(!FiveManMap(map));
    for (auto kind:{BossTacticKind::Interrupt,BossTacticKind::KillFirst,BossTacticKind::Behind,BossTacticKind::AvoidCast}) assert(FiveManKind(kind));
    assert(!FiveManKind(BossTacticKind::SwapOnAura));
    assert(!FiveManKind(BossTacticKind::TankPost));
    assert(!FiveManKind(BossTacticKind::None));
    assert(FiveManSafetyAction("boss tactics stand"));
    assert(FiveManSafetyAction("boss tactics step behind"));
    assert(FiveManSafetyAction("boss tactics avoid cast"));
    assert(!FiveManSafetyAction("boss tactics kill first"));
    assert(!FiveManSafetyAction("melee"));
    // A pull wait lets the safety moves and the interrupt of a listed (already engaged) cast through, nothing that deals damage.
    assert(FiveManPullWaitAllowed("boss tactics interrupt"));
    assert(FiveManPullWaitAllowed("boss tactics stand"));
    assert(FiveManPullWaitAllowed("boss tactics avoid cast"));
    assert(!FiveManPullWaitAllowed("boss tactics kill first"));
    assert(!FiveManPullWaitAllowed("melee"));

    // Merge with dev #708 (review): the join delay can outlast the lead cap, so the raid safety answers pass any pull wait.
    assert(RaidPullWaitSafetyAction("boss tactics flee"));
    assert(RaidPullWaitSafetyAction("move away from broodlord"));
    assert(RaidPullWaitSafetyAction("use hourglass sand"));
    assert(!RaidPullWaitSafetyAction("boss tactics kill first"));
    assert(!RaidPullWaitSafetyAction("melee"));
    assert(!FiveManSafetyAction("boss tactics interrupt"));   // the kill-first multiplier still treats it as its own action
    // The raid gate: seven classic raid maps join the five-man ones, the five-man kind filter stays exactly as it was.
    for (uint32_t map:{249u,309u,409u,469u,509u,531u,533u}) { assert(RaidTacticsMap(map)); assert(BossTacticsMap(map)); }
    for (uint32_t map:{0u,1u,532u,807u}) { assert(!RaidTacticsMap(map)); assert(!BossTacticsMap(map)); }
    for (uint32_t map:{33u,389u,429u}) { assert(!RaidTacticsMap(map)); assert(BossTacticsMap(map)); }
    for (auto kind:{BossTacticKind::Interrupt,BossTacticKind::KillFirst,BossTacticKind::Behind,BossTacticKind::AvoidCast})
    { assert(TacticKindRuns(389,kind)); assert(TacticKindRuns(409,kind)); assert(!TacticKindRuns(1,kind)); assert(!TacticKindRuns(807,kind)); }
    assert(!TacticKindRuns(389,BossTacticKind::SwapOnAura));
    assert(!TacticKindRuns(0,BossTacticKind::None));
    // Every raid rule kind the slice implements runs on a raid map and none of them leaks onto a five-man map. Pull
    // gates, seek pulls and add crews stay out until the raids that use them bring their own actions.
    for (auto kind:{BossTacticKind::TankHold,BossTacticKind::HoldKill,BossTacticKind::OneAtATime,
            BossTacticKind::LinkedDeath,BossTacticKind::DpsHoldAfter,BossTacticKind::DispelPriority,
            BossTacticKind::FleeOnAura,BossTacticKind::FreezeOnAura,BossTacticKind::TauntAfterCast,
            BossTacticKind::SwapOnAura,BossTacticKind::UseObject,BossTacticKind::SeekAura,BossTacticKind::Spread,
            BossTacticKind::NeedsAura,BossTacticKind::BurnMana,BossTacticKind::RangedOnly,
            BossTacticKind::ThreatSuccessor,BossTacticKind::Anchor,BossTacticKind::TankIgnore,
            BossTacticKind::GateHold,BossTacticKind::TankPost,BossTacticKind::HealReserve})
    {
        assert(RaidKind(kind));
        assert(TacticKindRuns(409,kind));
        assert(TacticKindRuns(249,kind));
        assert(!TacticKindRuns(389,kind));
        assert(!TacticKindRuns(1,kind));
    }
    for (auto kind:{BossTacticKind::PullGate,BossTacticKind::SeekPull,BossTacticKind::AddCrew})
    { assert(!RaidKind(kind)); assert(!TacticKindRuns(409,kind)); }
    assert(!BossTacticsWanted(false,false,true));
    assert(!BossTacticsWanted(true,true,false));
    assert(BossTacticsWanted(false,true,true));
    BossTacticRow interrupt;interrupt.map=389;interrupt.bossEntry=11518;interrupt.kind=BossTacticKind::Interrupt;interrupt.spellId=20800;
    ActiveBossRows rows{&interrupt};
    assert(IsInterruptListed(rows,11518,20800));
    assert(!IsInterruptListed(rows,11519,20800));
    assert(!IsInterruptListed(rows,11518,18267));
    assert(!IsInterruptListed(rows,11518,0));
    std::cout<<"PASS: five-man and raid scope, supported mechanics, pull movement boundary and exact interrupt binding\n";
}
