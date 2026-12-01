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

    // Whether a reach toward `target` that stops `stopDistance` yd short of it would end inside a blast a boss of the
    // fight wears now (an avoid_cast row in mode `aura`, such as Baron Geddon's Inferno; AuraBlastHoldsReach). The
    // blast is centred on the boss's current position, so it holds wherever the boss stands. False off the maps
    // with avoid_cast rows.
    bool BossBlastHoldsReach(PlayerbotAI* ai, Player* bot, Unit* target, float stopDistance);
}
