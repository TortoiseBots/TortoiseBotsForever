#pragma once

// Attack order result (AttackAction::Attack): when is an attack order on a
// target already fulfilled? The core's Unit::Attack returns false for the
// victim the unit already attacks, unless it only has to switch on the melee
// swing. The action passed that false on as a failure, so a bot already
// hitting its target logged "melee - FAILED" every time it re-picked melee
// (seen live on a tank and a rogue in Uldaman). Only explicit orders (attack
// my target, RTI) treat it as done; the melee action goes USELESS instead,
// because a success ends the engine tick (tools/test_attack_order_wiring.py).
// Pure decision logic, unit-tested in tools/test_attack_order_policy.cpp.

namespace TortoiseBots
{

// victimIsTarget: the bot's current victim is the ordered target.
// wantMelee: the order arms the melee swing (AttackAction's meleeEval).
// meleeArmed: the bot's melee swing is already on.
inline bool IsAlreadyAttackingTarget(bool victimIsTarget, bool wantMelee, bool meleeArmed)
{
    if (!victimIsTarget)
        return false;
    // Same victim, but the swing still has to be switched on: Unit::Attack
    // does that and returns true, so let it run.
    return !wantMelee || meleeArmed;
}

// Whether an order on this bot arms its auto-attack swing. A healer keeps
// its hands off the swing only while it has a party to heal: a solo healer
// has no heal rows to run, so its damage spells are all it has - and when a
// cast cannot land (a wedged movement, no line of sight, a spell school
// locked out) the healer stood in a fight it could never damage until
// someone else ended it. With the swing armed it defends itself with its
// weapon, the same fallback a caster without a wand already has.
// inGroup: the bot carries a party of its own (not necessarily a real player).
inline bool HealerMayArmMeleeSwing(bool isHealer, bool inGroup)
{
    return !isHealer || !inGroup;
}

} // namespace TortoiseBots
