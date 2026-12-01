#include "../ai/playerbot/AoeTauntPolicy.h"
#include "../ai/playerbot/BossTacticsFiveManPolicy.h"
#include "../ai/playerbot/CharmYieldPolicy.h"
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

    // Kill-first selection: nobody beyond 40 yd, then the lowest priority, then a healer victim, then the nearer add.
    {
        FiveManKillFirstPick pick;
        assert(!ConsiderFiveManKillFirst(pick,0,{256,5.0f,true}));          // no kill_first row names it
        assert(!ConsiderFiveManKillFirst(pick,0,{1,40.1f,true}));          // beyond the engage range
        assert(pick.index==-1);
        assert(ConsiderFiveManKillFirst(pick,1,{1,40.0f,false}));          // the edge is inclusive
        assert(pick.index==1);
        assert(!ConsiderFiveManKillFirst(pick,2,{2,1.0f,true}));           // a worse priority loses
        assert(pick.index==1);
        assert(ConsiderFiveManKillFirst(pick,3,{1,35.0f,true}));           // same priority: the healer victim wins
        assert(pick.index==3);
        assert(ConsiderFiveManKillFirst(pick,4,{1,34.0f,true}));           // same priority and victim: the nearer one
        assert(pick.index==4);
        assert(!ConsiderFiveManKillFirst(pick,5,{1,34.0f,true}));          // an equal distance keeps the first
        assert(pick.index==4);
        // The reported case: an add 60 yd away is not chosen while a same-priority add is on the healer.
        FiveManKillFirstPick heat;
        ConsiderFiveManKillFirst(heat,0,{2,60.0f,false});
        ConsiderFiveManKillFirst(heat,1,{2,25.0f,true});
        assert(heat.index==1);
        FiveManKillFirstPick far;
        ConsiderFiveManKillFirst(far,0,{2,60.0f,true});
        assert(far.index==-1);
    }

    // Loose-add count: 3+ hostile units inside 10 yd hitting non-tank group members.
    assert(!ShouldAoeTaunt(0));
    assert(!ShouldAoeTaunt(2));
    assert(ShouldAoeTaunt(3));
    assert(CountsAsLooseAdd({true,false,0.0f}));
    assert(CountsAsLooseAdd({true,false,10.0f}));
    assert(!CountsAsLooseAdd({true,false,10.1f}));
    assert(!CountsAsLooseAdd({false,false,1.0f}));   // not a group member
    assert(!CountsAsLooseAdd({true,true,1.0f}));     // the tank holds it
    {
        LooseAddCandidate const crowd[]={{true,false,1.0f},{true,false,2.0f},{true,false,3.0f}};
        unsigned loose=0;
        for (auto const& candidate:crowd) if (CountsAsLooseAdd(candidate)) ++loose;
        assert(ShouldAoeTaunt(loose));
    }
    {
        LooseAddCandidate const two[]={{true,false,1.0f},{true,false,2.0f},{true,false,12.0f}};
        unsigned loose=0;
        for (auto const& candidate:two) if (CountsAsLooseAdd(candidate)) ++loose;
        assert(!ShouldAoeTaunt(loose));
    }

    // Charmed-ally veto: an area action reaching the member, or a harmful action aimed at it; the key decides.
    assert(!CharmedAllyVetoes(false,true,true));
    assert(CharmedAllyVetoes(true,true,false));
    assert(CharmedAllyVetoes(true,false,true));
    assert(!CharmedAllyVetoes(true,false,false));     // a heal, a buff or a cure stays allowed
    assert(CharmedAllyInArea(10.0f,50.0f,false));
    assert(!CharmedAllyInArea(10.1f,50.0f,false));
    assert(CharmedAllyInArea(50.0f,10.0f,true));

    // Avoid-cast tank decision: a tank on the caster holds while the all-roles key is off; the key makes it leave.
    assert(HoldsCaster(true,true,false,false,false));
    assert(!MustLeaveCast(HoldsCaster(true,true,false,false,false),10.0f,5.0f));
    assert(!HoldsCaster(true,true,false,false,false,true));
    assert(MustLeaveCast(HoldsCaster(true,true,false,false,false,true),10.0f,5.0f));
    assert(!HoldsCaster(false,true,false,false,false));              // a non-tank never holds
    assert(MustLeaveCast(HoldsCaster(false,true,false,false,false),10.0f,5.0f));
    assert(!HoldsCaster(true,false,true,false,false));               // a tank not on the caster leaves
    assert(HoldsCaster(true,false,true,true,true));                  // a tank_hold row may hold it
    {
        BossTacticRow blast;blast.map=36;blast.bossEntry=646;blast.kind=BossTacticKind::AvoidCast;blast.spellId=6432;
        ActiveBossRows defaultBlast{&blast};
        assert(!AvoidCastAllRow(defaultBlast,646,6432,0));           // the key only clears a mode `all` row
        blast.mode=TacticMode::All;
        ActiveBossRows allBlast{&blast};
        assert(AvoidCastAllRow(allBlast,646,6432,0));
        assert(!AvoidCastAllRow(allBlast,646,0,0));
        assert(!HoldsCaster(true,true,false,false,false,AvoidCastAllRow(allBlast,646,6432,0)));
        assert(MustLeaveCast(HoldsCaster(true,true,false,false,false,AvoidCastAllRow(allBlast,646,6432,0)),12.0f,5.0f));
    }
    assert(MustLeaveCast(false,10.0f,9.9f));
    assert(!MustLeaveCast(false,10.0f,10.0f));                       // the edge is at the radius, not inside it
    assert(!MustLeaveCast(false,0.0f,5.0f));                         // no listed cast

    std::cout<<"PASS: five-man and raid scope, supported mechanics, pull movement boundary and exact interrupt binding\n";
}
