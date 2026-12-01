#pragma once
#include "BossTacticsPolicy.h"
namespace ai
{
inline bool FiveManMap(uint32_t map)
{
    switch(map)
    {
        case 33: case 34: case 36: case 43: case 47: case 48: case 70: case 90:
        case 109: case 129: case 189: case 209: case 229: case 230: case 289:
        case 329: case 349: case 389: case 429: return true;
        default: return false;
    }
}
// The seven classic raid maps whose bosses carry rows: Onyxia's Lair, Zul'Gurub, Molten Core, Blackwing Lair, the Ruins and the
// Temple of Ahn'Qiraj and Naxxramas. The custom raids (Emerald Sanctum, Lower Karazhan) stay out until their own tickets.
inline bool RaidTacticsMap(uint32_t map)
{
    switch(map)
    {
        case 249: case 309: case 409: case 469: case 509: case 531: case 533: return true;
        default: return false;
    }
}
// A map whose boss rows may run: the five-man subset keeps its own mechanics, a raid map takes every ported kind.
inline bool BossTacticsMap(uint32_t map) { return FiveManMap(map) || RaidTacticsMap(map); }
inline bool FiveManKind(BossTacticKind kind)
{
    return kind==BossTacticKind::Interrupt || kind==BossTacticKind::KillFirst ||
        kind==BossTacticKind::Behind || kind==BossTacticKind::AvoidCast;
}
// Kinds that run on a raid map: the five-man four plus every raid kind whose action and trigger are in the slice. Pull
// gates, seek pulls and add crews stay out until the raids that use them bring their own actions.
inline bool RaidKind(BossTacticKind kind)
{
    switch(kind)
    {
        case BossTacticKind::Interrupt: case BossTacticKind::KillFirst: case BossTacticKind::Behind:
        case BossTacticKind::AvoidCast: case BossTacticKind::TankHold: case BossTacticKind::HoldKill:
        case BossTacticKind::OneAtATime: case BossTacticKind::LinkedDeath: case BossTacticKind::DpsHoldAfter:
        case BossTacticKind::DispelPriority: case BossTacticKind::FleeOnAura: case BossTacticKind::FreezeOnAura:
        case BossTacticKind::TauntAfterCast: case BossTacticKind::SwapOnAura: case BossTacticKind::UseObject:
        case BossTacticKind::SeekAura: case BossTacticKind::Spread: case BossTacticKind::NeedsAura:
        case BossTacticKind::BurnMana: case BossTacticKind::RangedOnly: case BossTacticKind::ThreatSuccessor:
        case BossTacticKind::Anchor: case BossTacticKind::TankIgnore: case BossTacticKind::GateHold:
        case BossTacticKind::TankPost: case BossTacticKind::HealReserve: return true;
        default: return false;
    }
}
inline bool TacticKindRuns(uint32_t map,BossTacticKind kind)
{
    return FiveManMap(map)?FiveManKind(kind):RaidTacticsMap(map)&&RaidKind(kind);
}
inline bool FiveManSafetyAction(std::string const& name)
{
    return name=="boss tactics stand" || name=="boss tactics step behind" || name=="boss tactics avoid cast";
}
// Nobody is sent after a kill-first add further away than this.
constexpr float kFiveManKillFirstRangeYd = 40.0f;

// One live unit the kill-first pick may consider.
struct FiveManKillFirstCandidate
{
    int priority = 256;          // the lowest priority of the kill_first rows naming the unit; 256 = no row names it
    float distanceYd = 0.0f;     // distance from the bot
    bool victimIsHealer = false; // its current victim is one of the party's healers
};

// The running kill-first pick: `index` is the caller's slot for the chosen candidate, -1 before one is chosen.
struct FiveManKillFirstPick
{
    int index = -1;
    int priority = 256;
    float distanceYd = 0.0f;
    bool victimIsHealer = false;
};

// Fold one candidate into the pick: the lowest priority wins, then a candidate whose victim is one of the party's
// healers, then the nearer one; nothing beyond kFiveManKillFirstRangeYd is ever chosen. Folding (rather than building
// a list) keeps the per-tick picker allocation-free. Returns whether the candidate became the pick.
inline bool ConsiderFiveManKillFirst(FiveManKillFirstPick& pick, int index, FiveManKillFirstCandidate const& candidate)
{
    if (candidate.priority >= 256 || !(candidate.distanceYd <= kFiveManKillFirstRangeYd))
        return false;
    if (pick.index >= 0)
    {
        if (candidate.priority > pick.priority)
            return false;
        if (candidate.priority == pick.priority)
        {
            if (candidate.victimIsHealer != pick.victimIsHealer)
            {
                if (!candidate.victimIsHealer)
                    return false;
            }
            else if (!(candidate.distanceYd < pick.distanceYd))
            {
                return false;
            }
        }
    }
    pick.index = index;
    pick.priority = candidate.priority;
    pick.distanceYd = candidate.distanceYd;
    pick.victimIsHealer = candidate.victimIsHealer;
    return true;
}

// What a temporary pull wait (WaitForAttackMultiplier) still lets through on a five-man map: the safety movements, and the
// interrupt of a listed cast. An interrupt only ever targets a unit that is already engaged with the group (ScanBossTactics),
// so it pulls nothing new; holding it back during the wait is what let a sleep or a heal land (job lesson: a generic pull or
// wait multiplier must not block encounter actions). Kill-first and other damage stay held.
inline bool FiveManPullWaitAllowed(std::string const& name)
{
    return FiveManSafetyAction(name) || name=="boss tactics interrupt";
}
// Raid answers that only keep a bot alive and start no damage: a carrier's runout (flee_on_aura: Living Bomb, Burning
// Adrenaline), Broodlord's Blast Wave step-out and Chromaggus' Hourglass Sand. A pull wait (WaitForAttackMultiplier)
// never holds them, on any raid map and in any wait mode: the lead-keyed window now lasts the configured join delay when
// that is longer than its 10 s cap (dev #708), which can outlast a boss's first blast.
inline bool RaidPullWaitSafetyAction(std::string const& name)
{
    return name=="boss tactics flee" || name=="move away from broodlord" || name=="use hourglass sand";
}
}
