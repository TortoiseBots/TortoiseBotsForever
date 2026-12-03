#pragma once

#include <cstdint>
#include <string>

// Pure policy for the combat-stuck give-up (m-stuck section 5.3, finding 5):
// the combat-stuck handler only reset, leaving the attacker, so the bot
// re-engaged the same mob until a long-stuck rescue fired - 2,670
// combat-stuck trips (78.9% of stuck episodes) against 371 ReachGiveUps.
// Mirror ReachTargetAction's give-up instead: blacklist the combat target
// (guid + creature kind) for five minutes and drop the order with it, so
// target selection steers elsewhere. AttackersValue::IgnoreTarget still lets
// a mob that is genuinely fighting the bot (victim, line of sight,
// reachable) back in, so giving up is safe mid-fight. The world-facing parts
// (AI values, AttackStop, logEvent) live in UnstuckAction; the decisions
// below are pure so they can be tested on their own.

namespace ai
{
    // Reach give-up window (ReachTargetActions.h): a wedged mob is left alone
    // this long, then becomes eligible again.
    constexpr std::uint32_t COMBAT_STUCK_BLACKLIST_MS = 5 * 60 * 1000;

    // A hostile target still at full health after this long in combat with the
    // bot has taken no damage from it: every swing, spell and pet hit would
    // have marked it. The combat-stuck give-up loses the tick to whatever
    // wedged action owns it (a reach prerequisite is always pushed one
    // hundredth above its own cast), so the stand-off has to be decided where
    // the engine polls regardless of priority (2026-12-03: a priest stood in
    // melee with three attackers for 39 minutes, full mana, every tick on
    // "reach spell", the targets at 100 %, and no give-up row).
    constexpr std::uint32_t COMBAT_STUCK_NO_DAMAGE_MS = 5 * 60 * 1000;

    // The trigger polls every 5 s while the bot is in combat. A longer gap
    // means the combat state was left (or the engine was idle) in between, so
    // the clock that measured the old fight must not carry over.
    constexpr std::uint32_t COMBAT_STUCK_NO_DAMAGE_POLL_GAP_MS = 30 * 1000;

    inline bool CombatStuckNoDamageElapsed(bool targetAlive, bool targetIsSelf, bool botInCombat,
        bool targetUnhurt, std::uint32_t msUnhurt)
    {
        return targetAlive && !targetIsSelf && botInCombat && targetUnhurt &&
            msUnhurt >= COMBAT_STUCK_NO_DAMAGE_MS;
    }

    // The no-damage clock belongs to the fight, not to one creature. A healer
    // that re-picks an equally untouched mob every few minutes, or clears its
    // target for a tick between picks, would otherwise restart a per-guid
    // window forever and stand in combat all session (2026-12-03: paladins ran
    // 17 and 23 minutes through a carousel of full-health wolves, no give-up).
    // It restarts only when the bot has hurt something (a real fight), when
    // the target is a player (PvP is not a wedge), or when the fight ended
    // between polls. No target while still in combat keeps it running.
    inline bool CombatStuckNoDamageClockRestarts(bool botInCombat, bool hasTarget, bool targetIsCreature,
        bool targetUnhurt, std::uint32_t msSincePoll)
    {
        if (!botInCombat || msSincePoll > COMBAT_STUCK_NO_DAMAGE_POLL_GAP_MS)
            return true;
        if (!hasTarget)
            return false;
        if (!targetIsCreature)
            return true;
        return !targetUnhurt;
    }

    inline std::uint32_t CombatStuckBlacklistExpiry(std::uint32_t nowMs)
    {
        return nowMs + COMBAT_STUCK_BLACKLIST_MS;
    }

    // Give up only on something real: no target means nothing to blacklist, a
    // corpse needs looting (SelectNewTargetAction saves it from the order we
    // would clear), and the bot itself must never be blacklisted. A mob that is
    // hitting the bot is usually a fight, not a wedge: dropping it left the bot
    // taking hits without answering (live 2026-10-03: 19% of deaths within a
    // minute of such a give-up), so such a target is only dropped when the
    // fight has made no damage progress at all (targetUnhurt, below).
    //
    // targetUnhurt: the target is at full health when the combat-stuck window
    // expires. In five minutes of combat the bot's every swing, spell and
    // pet hit would have taken some of it; a target still untouched cannot be
    // damaged by this bot (a movement-wedged cast, no line of sight, a locked
    // school), and a healer in particular then stands in the fight forever,
    // because its only damage rows are the ones being refused. Giving up ends
    // the standoff; a mob that is in fact fighting the bot is left alone only
    // when the bot has hurt it, which is what keeps this from abandoning a
    // real fight.
    inline bool ShouldGiveUpCombatStuckTarget(bool hasTarget, bool targetAlive, bool targetIsSelf,
        bool targetAttacksBot, bool targetUnhurt = false)
    {
        return hasTarget && targetAlive && !targetIsSelf &&
            (!targetAttacksBot || targetUnhurt);
    }

    // Only the one wedged mob is dropped, never its whole kind: an entry
    // blacklist also drops the grind destination (GrindTravelDestination::
    // IsActive), and common starter mobs (Mangy Wolf, Plainstrider) got
    // blacklisted pool-wide within minutes, pushing bots onto harder mobs.
    inline bool ShouldBlacklistCombatStuckEntry(bool targetIsCreature)
    {
        (void)targetIsCreature;
        return false;
    }

    // Logged under ReachGiveUp so the give-up stays in the one funnel the
    // dashboard and m-stuck queries already read, separable by reason.
    inline std::string CombatStuckGiveUpReason()
    {
        return "combat-stuck";
    }
}
