#pragma once

// Game-state translation of the ai_boss_stand rows (BossStandPolicy.h): where
// a bot stands while a boss is at an anchor and casting the row's window
// spell. The seat rules are pure and tested on their own
// (tools/test_boss_stand_reader.cpp, tools/test_boss_stand_policy.cpp); the
// translation is FindBossStand in forever/src/slice/SliceBossTactics.cpp.
//
// Declarations only, so the reach actions and the reactive boss dodge can ask
// without pulling in the action headers.

class PlayerbotAI;
class Player;
class Unit;

namespace ai
{
    struct BossStandTarget
    {
        bool valid = false;  // a stand row applies to this bot and seats it
        bool stay = false;   // S2's stay chose the bot's own position instead of a seat: it is not a seat to yield a post to
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;      // the row's floor; the mover snaps it to the ground again
    };

    // The seat of `bot` among the bots of its group with the same role, or
    // invalid: no row applies (map, strategy, boss, role, window), or every
    // seat is taken. Invalid changes nothing for the bot.
    BossStandTarget FindBossStand(PlayerbotAI* ai, Player* bot);

    // Whether this bot's seat stops the caster reach: the seat is valid and, with the movement owner rule on
    // (BossMovementOwnerPolicy.h), the kill-pick reach does not own the bot. Rule off: the seat alone, as before.
    bool BossSeatVetoesReach(PlayerbotAI* ai, Player* bot);

    // Whether `unit` is the one supported passive kill_first add (a Viscidus glob while the encounter is in progress,
    // bot in combat, the glob alive and attackable): kill_first picks it before it fights anybody, and the current
    // target check (InvalidTargetValue) keeps it until the first damage lands instead of dropping it as out of combat.
    // Defined in forever/src/slice/SliceBossTactics.cpp.
    bool PassiveKillFirstTarget(PlayerbotAI* ai, Player* bot, Unit* unit);

    // With the movement owner rule on, whether the owner keeps the caster reach from moving the bot (or stopping its
    // spline) toward `target` this tick. Rule off: false, the reach runs as before.
    bool BossOwnerHoldsCasterReach(PlayerbotAI* ai, Player* bot, Unit* target);

    // The same question for the heal reach (HealReachHeld): a post healer may walk only toward its holder.
    bool BossOwnerHoldsHealReach(PlayerbotAI* ai, Player* bot, Unit* target);

    // The same for the melee reach (MeleeReachHeld), which AttackAction and the target choosers also run directly.
    bool BossOwnerHoldsMeleeReach(PlayerbotAI* ai, Player* bot, Unit* target);

    // Whether any boss tactic's movement owner holds this bot this tick (BossMovementOwnerOf, BossMovementOwnerPolicy.h): a
    // post, the seek, the kill-pick reach, a seat or the spread. The run's water teleport leaves such a bot alone.
    bool BossMovementOwnedByTactics(PlayerbotAI* ai, Player* bot);
}
