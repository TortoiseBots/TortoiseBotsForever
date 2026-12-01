#pragma once

// Game-state translation of the ai_boss_stand rows (BossStandPolicy.h): where
// a bot stands while a boss is at an anchor and casting the row's window
// spell. The seat rules are pure and tested on their own
// (tools/test_boss_stand_reader.cpp, tools/test_boss_stand_policy.cpp); the
// translation is FindBossStand in forever/src/slice/SliceBossTactics.cpp.
//
// Declarations only, so the reach actions and the reactive boss dodge can ask
// without pulling in the action headers.

#include <string>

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

    // One "FiveMan tactic bot=.. map=.. rule=.. target=.. <detail>" log line, at most once per bot and rule per
    // kTacticNoteEveryMs (BossTacticsPolicy.h TacticNoteDue): for the raid moves that act every tick (BWL step-outs,
    // the raid spread and bomb runout reactions), so a live check sees them without a flood.
    void NoteBossTacticEvery(Player* bot, char const* rule, Unit* target, std::string const& detail);

    // Whether a reach toward `target` (range `stopDistance`) is held by a blast a boss of the fight wears now (an
    // avoid_cast row in mode `aura`, such as Baron Geddon's Inferno): the navmesh route to the target passes through
    // it (AuraBlastHoldsReach). The blast is centred on the boss's current position, so it holds wherever the boss
    // stands. False off the maps with avoid_cast rows and while no blast is worn.
    bool BossBlastHoldsReach(PlayerbotAI* ai, Player* bot, Unit* target, float stopDistance);

    // Whether a move of `bot` to (x, y, z) is held by such a blast: its navmesh route ends in it or passes through it
    // (AuraBlastHoldsPath). The spread step, the seat walk and the bomb runout ask it.
    bool BossBlastHoldsMove(PlayerbotAI* ai, Player* bot, float x, float y, float z);

    // Whether a worn blast now covers the bot or its walk under way (BlastBreaksWalk): a runout reaction that started
    // before the blast ends, so the walk-out can take over.
    bool BossBlastBreaksWalk(PlayerbotAI* ai, Player* bot);

    // BossBlastBreaksWalk, and when it holds, the bot's walk is stopped (movement generator cleared, spline stopped):
    // the ReactionAborted() of a runout reaction, so the aborted walk does not carry on into the blast.
    bool BossBlastAbortsWalk(PlayerbotAI* ai, Player* bot);

    // A Burning Adrenaline carrier that the boss has turned to (BombCarrierHolds) while its runout is under way: the walk
    // is stopped (movement generator cleared, spline stopped) and the held runout reaction ends, so the carrier does not
    // drag Vaelastrasz's breath and Cleave after it. The runouts' ReactionAborted(), next to BossBlastAbortsWalk.
    bool BossCarrierHoldAbortsWalk(PlayerbotAI* ai, Player* bot);

    // The runout's walk outlives its reaction (WaitForReach is capped at MaxWaitForMove): RunOutFromGroup notes the
    // spline it launched, and the carrier's triggers (bomb debuff, flee) stop exactly that spline once the boss turns
    // to the carrier (CarrierRunoutWalkStops). True when a walk was stopped.
    // Whether `unit` is a live, non-evading creature fighting this bot or its group: the test ScanBossTactics puts on
    // every unit it reads, for the raid strategies that find their boss outside the row scan (BWL's step-outs).
    bool BossTacticsUnitEngaged(Player* bot, Unit* unit);

    void NoteRunoutWalk(Player* bot);
    bool BossCarrierHoldStopsRunout(PlayerbotAI* ai, Player* bot);
}
