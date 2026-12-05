#pragma once
#include <cstdint>

namespace TortoiseBots {

// The donor summon-condition dials (AiPlayerbot.OwnedBotSummon*): plain data the accept hook and `.bot summon` fill
// from configuration, and PlanSummon below decides on.
struct SummonConditions
{
    bool allowInCombat = false;
    bool allowMasterDead = false;
    bool allowBotDead = false;
    bool revive = false;
    bool repair = false;
    // Seconds between group summons per bot (0 = no cooldown). RequestGroupSummon enforces it; `.bot summon` keeps its
    // own documented wait and passes 0.
    std::uint32_t cooldown = 0;
};

// What the world says about the two characters, read by the caller (no core types here).
struct SummonConditionFacts
{
    bool masterAlive = true;
    bool masterInCombat = false;
    bool botAlive = true;
    bool botInCombat = false;
    bool cooldownActive = false;
};

enum class SummonGate : std::uint8_t
{
    Allowed,
    MasterDead,    // a dead master, and allowMasterDead is off
    InCombat,      // either side fights, and allowInCombat is off
    Cooldown,      // the per-bot wait has not run out
    BotDead,       // a dead bot, and allowBotDead is off
    NotRevivable   // allowBotDead is on but revive is not, so the bot stays dead
};

struct SummonConditionPlan
{
    SummonGate gate = SummonGate::Allowed;
    bool revive = false;   // raise the bot before the teleport
    bool repair = false;   // repair it after arrival
    bool allowed() const { return gate == SummonGate::Allowed; }
};

// The donor order: master (alive/combat), bot (combat), the per-bot wait, then the dead bot (revive when opened). A
// combat summon is a reposition, never a free rez: revive only runs for a fight the switch opened.
//
// Plain data and a pure answer, so tools/test_summon_conditions.cpp can exercise every gate standalone.
inline SummonConditionPlan PlanSummon(SummonConditionFacts const& facts, SummonConditions const& conditions)
{
    SummonConditionPlan plan;
    bool const inCombat = facts.masterInCombat || facts.botInCombat;

    if (!facts.masterAlive && !conditions.allowMasterDead)
        plan.gate = SummonGate::MasterDead;
    else if (inCombat && !conditions.allowInCombat)
        plan.gate = SummonGate::InCombat;
    else if (conditions.cooldown > 0 && facts.cooldownActive)
        plan.gate = SummonGate::Cooldown;
    else if (!facts.botAlive)
    {
        if (!conditions.allowBotDead)
            plan.gate = SummonGate::BotDead;
        else if (!conditions.revive)
            plan.gate = SummonGate::NotRevivable;
        else
            plan.revive = true;
    }

    if (plan.allowed())
        plan.repair = conditions.repair && (!inCombat || conditions.allowInCombat);
    return plan;
}

// `.bot summon` (#842): the owner dials follow the caller's own rights. A caller who may not `.bot revive` the bot (a party member
// summoning a world pool bot nobody owns) gets none of them: no raise of a dead bot, no summon in a fight, no repair. The caller's own
// side (allowMasterDead) and the wait are the command's, unchanged.
inline SummonConditions SummonDialsFor(SummonConditions dials, bool ownRights)
{
    if (!ownRights)
    {
        dials.allowInCombat = false;
        dials.allowBotDead = false;
        dials.revive = false;
        dials.repair = false;
    }
    return dials;
}

} // namespace TortoiseBots
