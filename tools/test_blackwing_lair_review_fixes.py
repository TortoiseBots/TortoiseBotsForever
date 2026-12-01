"""Regression guards for the four Blackwing Lair review findings.

These are source-shape checks because the findings sit in engine code that the
Python gate cannot execute: a protected movement call, the cast-target object
handed to the engine, the game-object state that marks a disarmed device, and
the ranged-role gate on the spread row.  Each check fails on the reviewed
revision and passes only once its fix is in place.

Run: python3 -m unittest tools.test_blackwing_lair_review_fixes
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
STRATEGY = ROOT / "forever/src/slice/SliceBlackwingLair.cpp"
POLICY = ROOT / "ai/playerbot/policy/raid/BlackwingLairPolicy.h"
SPELLS = ROOT / "ai/playerbot/PlayerbotAISpells.cpp"
BOSSPOLICY = ROOT / "ai/playerbot/BossTacticsPolicy.h"
BOSS_TACTICS = ROOT / "forever/src/slice/SliceBossTactics.cpp"


class BlackwingLairReviewFixes(unittest.TestCase):
    def test_step_away_uses_the_action_member_not_the_protected_helpers(self):
        strategy = STRATEGY.read_text()
        self.assertNotIn("mover.MoveTo", strategy,
                         "a free function cannot call the protected MovementAction::MoveTo")
        self.assertIn("StepAwayPoint(", POLICY.read_text())
        self.assertIn("StepAwayTarget(", strategy)

    def test_disarm_cast_sets_the_game_object_on_targets_sent_to_prepare(self):
        text = SPELLS.read_text()
        start = text.index("bool PlayerbotAI::CastSpell(uint32 spellId, GameObject* goTarget")
        end = text.index("bool PlayerbotAI::CastSpell(uint32 spellId, float x", start)
        block = text[start:end]
        line = "targets.SetGOTarget(goTarget);"
        self.assertIn(line, [candidate.strip() for candidate in block.splitlines()])
        self.assertLess(block.index(line), block.index("spell->prepare(targets)"),
                        "prepare replaces spell->m_targets with the targets argument")
        self.assertIn("spell->m_targets.SetGOTarget(goTarget);", block)

    def test_suppression_selection_rejects_disarmed_devices(self):
        strategy = STRATEGY.read_text()
        self.assertIn("SuppressionDeviceArmed(", POLICY.read_text())
        self.assertIn("object->GetGoState() == GO_STATE_READY", strategy)
        self.assertIn("GO_FLAG_IN_USE", strategy)
        self.assertIn("IsAtInteractDistance(bot, DisarmSpell())", strategy)

    def test_razorgore_cone_uses_the_shared_center_distance(self):
        strategy = STRATEGY.read_text()
        self.assertIn("RazorgoreConeCovers(boss->HasInArc(float(M_PI), bot), boss->GetExactDist2d(bot)", strategy)

    def test_back_off_distance_uses_the_trigger_combat_reach_convention(self):
        strategy = STRATEGY.read_text()
        self.assertIn("distance + bot->GetCombatReach() + boss->GetCombatReach()", strategy)

    def test_suppression_move_respects_a_stay_order(self):
        strategy = STRATEGY.read_text()
        start = strategy.index("bool MoveToSuppressionDeviceAction::isUseful")
        end = strategy.index("bool DisarmSuppressionDeviceAction::isPossible", start)
        block = strategy[start:end]
        self.assertIn("MovementAction::isUseful()", block)
        self.assertIn('ai->HasStrategy("stay", BotState::BOT_STATE_COMBAT)', block)
        self.assertIn("if (!isUseful())", block)

    def test_vael_flee_uses_the_runout_center_distance(self):
        text = BOSS_TACTICS.read_text()
        self.assertIn("IsBombRunoutClear(bot->GetExactDist2d(member),radius)", text)

    def test_bronze_sand_also_runs_out_of_combat(self):
        strategy = STRATEGY.read_text()
        start = strategy.index("void BlackwingLairDungeonStrategy::InitNonCombatTriggers")
        end = strategy.index("void BlackwingLairDungeonStrategy::InitReactionTriggers", start)
        block = strategy[start:end]
        self.assertIn('"chromaggus bronze affliction"', block)
        self.assertIn('"use hourglass sand"', block)

    def test_spread_trigger_and_destination_share_the_reach_convention(self):
        text = BOSS_TACTICS.read_text()
        self.assertIn("SpreadDestinationCentre(spread,bot->GetCombatReach(),member->GetCombatReach(),2.0f)", text)
        self.assertIn("!SpreadSlotClear(yd,BossSpreadYd(ai,bot,0.0f))", text)
        self.assertIn("SpreadSlotClear(yd,spread)", text)

    def test_spread_slot_is_ranged_only(self):
        self.assertIn("BossSpreadSlotApplies(", BOSSPOLICY.read_text())
        text = BOSS_TACTICS.read_text()
        self.assertGreaterEqual(text.count("BossSpreadSlotApplies(ai->IsRanged(bot)"), 2,
                                "both the spread action and its trigger must require a ranged bot")


if __name__ == "__main__":
    unittest.main()
