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
RAID_REACTIONS = ROOT / "forever/src/host/TbRaidReactions.cpp"
ACTIONS = ROOT / "ai/playerbot/strategy/actions/BlackwingLairDungeonActions.h"
BOMB = ROOT / "ai/playerbot/BombRunoutPolicy.h"


def block(text, start, end):
    a = text.index(start)
    return text[a:text.index(end, a)]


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


    def test_vael_tank_carrier_holds_on_the_flee_row(self):
        # #666 review (high): the away branch kept no victim check, so the tank Vael fights ran him into the raid.
        text = BOSS_TACTICS.read_text()
        hold = "BombCarrierHolds(CarrierIsCurrentVictim(bot->getAttackers(),bot),IsVictimHoldBombSpell(row->spellId))"
        self.assertNotIn("CarrierIsCurrentVictim(bot->getAttackers(),bot),true)", text)  # other away rows still run
        trigger = block(text, "bool BossTacticsFleeTrigger::IsActive()", "\n}\n")
        action = block(text, "bool BossTacticsFleeAction::Execute(", "\n}\n")
        self.assertIn(hold, trigger)
        self.assertLess(trigger.index(hold), trigger.index("LiveGroupMembers(group)"))
        self.assertIn(hold, action)
        self.assertLess(action.index(hold), action.index("RunOutFromGroup("))

    def test_vael_tank_carrier_holds_on_the_generic_bomb_reaction(self):
        text = RAID_REACTIONS.read_text()
        helper = block(text, "static bool HoldsAsVictim(", "\n}\n")
        self.assertIn("ai::kVictimHoldBombSpellIds", helper)
        self.assertIn("ai::CarrierIsCurrentVictim(bot->getAttackers(), bot)", helper)
        trigger = block(text, "class RaidBombDebuffTrigger", "\n};\n")
        action = block(text, "class RaidBombRunoutAction", "\n};\n")
        # The trigger returns false on the hold (after stopping a runout walk that outlived its reaction).
        held = block(trigger, "if (HoldsAsVictim(ai, bot))", "}")
        self.assertIn("return false;", held)
        self.assertLess(trigger.index("if (HoldsAsVictim(ai, bot))"), trigger.index("return NeedsBombRunout("))
        self.assertIn("!HoldsAsVictim(ai, bot)", action)
        execute = block(action, "bool Execute(", "\n    }\n")
        self.assertLess(execute.index("if (HoldsAsVictim(ai, bot))"), execute.index("RunOutFromGroup("),
                        "re-read at execution: the boss can turn to the carrier between pick and run")
        self.assertIn("kVictimHoldBombSpellIds[] = { 23620, 18173 }", BOMB.read_text())

    def test_razorgore_retreat_leaves_the_cast_and_spline_to_moveto(self):
        # #666 review (medium): as a reaction it inherited MovementAction's interrupt-on-pick, losing a heal or a
        # spline even when no retreat point existed.
        cls = block(ACTIONS.read_text(), "class RazorgoreBackOffAction", "};")
        self.assertIn("bool ShouldReactionInterruptCast() const override { return false; }", cls)
        self.assertIn("bool ShouldReactionInterruptMovement() const override { return false; }", cls)
        execute = block(STRATEGY.read_text(), "bool RazorgoreBackOffAction::Execute(", "\n}\n")
        self.assertLess(execute.index("StepAwayTarget("), execute.index("MoveTo("))


    def test_carrier_hold_stops_a_runout_already_under_way(self):
        # Merge review (#535 + #534): the trigger and Execute read the Vaelastrasz hold before the run, but a runout
        # held as a reaction (WaitForReach) kept walking when the boss turned to the carrier mid-run. The engine polls
        # ReactionAborted() every update; both runouts must answer it with the hold, and the hold must stop the walk.
        stand = (ROOT / "ai/playerbot/BossTacticsStand.h").read_text()
        self.assertIn("bool BossCarrierHoldAbortsWalk(PlayerbotAI* ai, Player* bot);", stand)
        src = BOSS_TACTICS.read_text()
        holds = block(src, "bool CarrierHoldsNow(", "\n}\n")
        self.assertIn("kVictimHoldBombSpellIds", holds)
        self.assertIn("BombCarrierHolds(holdSpell && CarrierIsCurrentVictim(bot->getAttackers(),bot),holdSpell)", holds)
        body = block(src, "bool BossCarrierHoldAbortsWalk(", "\n}\n")
        self.assertLess(body.index("if (!CarrierHoldsNow(ai,bot)) return false;"), body.index("StopMoving()"))
        self.assertIn("GetMotionMaster()->Clear()", body)
        runout = block(RAID_REACTIONS.read_text(), "class RaidBombRunoutAction", "\n};\n")
        self.assertIn("bool ReactionAborted() override { return ai::BossCarrierHoldAbortsWalk(ai, bot) ||", runout)
        flee = block((ROOT / "ai/playerbot/strategy/actions/BossTacticsActions.h").read_text(),
                     "class BossTacticsFleeAction", "};")
        self.assertIn("bool ReactionAborted() override { return BossCarrierHoldAbortsWalk(ai, bot) ||", flee)
        engine = (ROOT / "ai/playerbot/strategy/ReactionEngine.cpp").read_text()
        self.assertIn("bool const aborted = ongoing && ongoing->ReactionAborted();", engine)

    def test_carrier_hold_stops_a_runout_walk_that_outlived_its_reaction(self):
        # Merge review 2: WaitForReach is capped (MaxWaitForMove), so the runout's walk can outlive the reaction and
        # ReactionAborted is no longer asked. RunOutFromGroup notes the launched spline; both carrier triggers stop
        # exactly that spline when the hold applies.
        reactions = RAID_REACTIONS.read_text()
        runout = block(reactions, "bool RunOutFromGroup(", "\n}\n")
        self.assertLess(runout.index("mover.MoveTo("), runout.index("NoteRunoutWalk(bot);"))
        trigger = block(reactions, "class RaidBombDebuffTrigger", "\n};\n")
        self.assertLess(trigger.index("if (HoldsAsVictim(ai, bot))"), trigger.index("ai::BossCarrierHoldStopsRunout(ai, bot);"))
        src = BOSS_TACTICS.read_text()
        flee = block(src, "bool BossTacticsFleeTrigger::IsActive()", "\n}\n")
        self.assertIn("BossCarrierHoldStopsRunout(ai,bot);", flee)
        body = block(src, "bool BossCarrierHoldStopsRunout(", "\n}\n")
        self.assertIn("bot->movespline->GetId()==noted", body)
        self.assertLess(body.index("CarrierRunoutWalkStops("), body.index("StopMoving()"))
        self.assertIn("CarrierRunoutWalkStops(", BOMB.read_text())

    def test_pull_wait_never_holds_the_raid_safety_answers(self):
        # Dev merge review (#708): a lead-keyed pull window now lasts the configured join delay past its 10 s cap, and
        # WaitForAttackMultiplier zeroes every combat action it does not list. Broodlord's step-out (combat engine
        # only) and the carrier runout must pass it, ahead of the five-man-only exemption.
        combat = (ROOT / "ai/playerbot/strategy/generic/CombatStrategy.cpp").read_text()
        body = block(combat, "float WaitForAttackMultiplier::GetValue(", "\n}\n")
        self.assertIn("if (RaidPullWaitSafetyAction(actionName)) return 1.0f;", body)
        self.assertLess(body.index("RaidPullWaitSafetyAction("), body.index("WaitForAttackStrategy::ShouldWait(ai)"))
        policy = (ROOT / "ai/playerbot/BossTacticsFiveManPolicy.h").read_text()
        allowed = block(policy, "inline bool RaidPullWaitSafetyAction(", "\n}\n")
        strategy = STRATEGY.read_text()
        for name in ("move away from broodlord", "use hourglass sand"):
            self.assertIn('"%s"' % name, allowed)
            self.assertIn('new NextAction("%s"' % name, strategy)
        self.assertIn('"boss tactics flee"', allowed)

    def test_step_outs_find_the_boss_beside_a_marked_add(self):
        # Review of ad77eb43a (medium): "attackers" holds only the marked unit under `focus rti targets`. EngagedBoss
        # reads both lists ScanBossTactics reads, through the same engagement test.
        engaged = block(STRATEGY.read_text(), "Unit* EngagedBoss(", "\n}\n")
        self.assertIn('{ "attackers", "possible targets no los" }', engaged)
        self.assertIn("FindEngagedBossIn(lists, entry,", engaged)
        self.assertIn("BossTacticsUnitEngaged(bot, unit)", engaged)
        scan = block(BOSS_TACTICS.read_text(), "BossTacticsFight ScanBossTactics(", "\n}\n")
        self.assertIn('{"attackers","possible targets no los"}', scan)
        exported = block(BOSS_TACTICS.read_text(), "bool BossTacticsUnitEngaged(", "\n}\n")
        self.assertIn("Engaged(bot,unit)", exported)
        self.assertIn("inline UnitPtr FindEngagedBossIn(", POLICY.read_text())

if __name__ == "__main__":
    unittest.main()
