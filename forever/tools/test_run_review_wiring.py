#!/usr/bin/env python3
"""Wiring pins for the S6 review fixes (R6). The core calls cannot run without a server, so these pin the order of the calls and the rules in the source;
each assertion fails on the code before the fix (the commit this file arrived with).

  1 a run's queued orders and pulls are cancelled by stop, by pause and while a stop waits, BEFORE the final stay
  2/3/7 one liquid rule (bits + level + sampled legs) for the facts, the stand search, the direct move and the come
  4 the run remembers its instance and ends when the lead stands in another one
  5 the run's leader never follows its commander (relax takes the follow off, the engine hook holds it)
  6 a stop in combat ends the run at once; only the party release waits for the fight (kReleasePendingMaxMs)
  8 focus answers ok only for a live unit that merely is not seen yet
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SRC = ROOT / "forever" / "src" / "host"


def text(rel):
    return (SRC / rel).read_text()


def function_body(source, signature_regex):
    m = re.search(signature_regex, source)
    assert m, f"function not found: {signature_regex}"
    start = source.index("{", m.end() - 1 if source[m.end() - 1] == "{" else m.end())
    depth = 0
    for i in range(start, len(source)):
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
            if depth == 0:
                return source[start:i + 1]
    raise AssertionError("unbalanced braces")


class Review(unittest.TestCase):
    def setUp(self):
        self.run = text("run/TbRun.cpp")
        self.orders = text("TbOrders.cpp")
        self.facts = text("run/TbRunFacts.cpp")
        self.stands = text("run/TbRunStands.cpp")
        self.runorders = text("run/TbRunOrders.cpp")
        self.liquid = text("run/TbRunLiquid.cpp")

    # 1
    def test_finish_cancels_before_the_stay(self):
        body = function_body(self.run, r"uint32 ReleaseParty\(RunRec& rec, uint32 nowMs, bool skipStay\)\s*\{")
        self.assertIn("CancelRunWork(rec, true)", body)
        self.assertLess(body.index("CancelRunWork(rec, true)"), body.index("StayParty(rec)"))
        finish = function_body(self.run, r"uint32 Finish\(RunRec& rec, uint32 nowMs, bool stopped, std::string const& why, bool deferRelease = false\)\s*\{")
        self.assertIn("ReleaseParty(rec, nowMs)", finish)

    def test_pause_and_pending_stop_cancel(self):
        pause = function_body(self.run, r"StateOutcome PauseRun\(RunRec& rec, uint32 nowMs\)\s*\{")
        self.assertIn("CancelRunWork(rec, true)", pause)
        observe = function_body(self.run, r"void Observe\(RunRec& rec, uint32 nowMs, DungeonRun::Facts const\* f\)\s*\{")
        self.assertRegex(observe, r"State::Paused\)\s*\{[^}]*CancelRunWork\(rec, true\)")
        finish = function_body(self.run, r"uint32 Finish\(RunRec& rec, uint32 nowMs, bool stopped, std::string const& why, bool deferRelease = false\)\s*\{")
        # A deferred stop ends the run's own pull as well (no pull window or pullback return outlives the run); only the party release waits.
        self.assertIn("CancelRunWork(rec, true)", finish)

    def test_cancel_in_the_order_layer(self):
        self.assertIn("CancelFromRun(rec->second.queue", self.orders)
        self.assertIn("fail:cancelled", self.orders)
        end_pull = function_body(self.orders, r"void EndRunPull\(Player\* bot\)\s*\{")
        self.assertIn('"end pull"', end_pull)
        self.assertIn("EndPullWindow", end_pull)
        helper = function_body(self.run, r"void CancelRunWork\(RunRec const& rec, bool endPulls\)\s*\{")
        self.assertIn("h3::CancelRunOrders(guid)", helper)
        self.assertIn("h3::EndRunPull(bot)", helper)

    # 2, 3, 7
    def test_one_liquid_rule(self):
        self.assertNotIn("== LIQUID_MAP_IN_WATER", self.facts)
        self.assertIn("liquid::PointRefusedOnMap", self.facts)
        self.assertNotIn("LIQUID_MAP_IN_WATER", self.stands)
        self.assertIn("liquid::PathPrefixRefused", self.stands)       # review fix 1: the move rule (a wet prefix from the lead's own spot)
        self.assertNotRegex(self.liquid, r"LiquidStatusCompat\([^)]*z \+ 0\.5f")
        self.assertIn("PointRefused(static_cast<std::uint32_t>(status), data.level, z)", self.liquid)

    def test_straight_moves_read_the_line(self):
        self.assertIn("liquid::SegmentPrefixRefusedOnMap(lead->GetMap()", self.runorders)
        check = function_body(self.runorders, r"MoveCheck CheckLeadMove\(Player\* mover, MovePoint point, bool fromRun, bool gather, bool wade, bool swim,\s*bool keepWay = false\)\s*\{")
        self.assertIn("liquid::PathPrefixRefused", check)
        self.assertIn("liquidOnWay", check)
        # round 2: no blanket exemption for a wet origin, validation and execution use the same prefix rule
        self.assertNotIn("liquidOnWay = false", check)
        self.assertIn("run::liquid::SegmentPrefixRefusedOnMap", self.orders)
        self.assertNotIn("!run::liquid::PointRefusedOnMap(map, bot->GetPositionX()", self.orders)

    # 4
    def test_instance_is_remembered(self):
        # #225 (GM observer exemption and the run's self-recover) added `size_t fromStep` to StartRun.
        start = function_body(self.run, r"StartOutcome StartRun\(Player\* leader, ai::DungeonPlan const\* plan, uint32 nowMs, size_t fromStep, size_t untilStep,\s*std::string const& untilText\)\s*\{")
        self.assertIn("rec->instanceId = leader->GetInstanceId()", start)
        tick = function_body(self.run, r"void TickRun\(RunRec& rec, uint32 nowMs\)\s*\{")
        self.assertIn("lead->GetInstanceId() != rec.instanceId", tick)

    # 5
    def test_leader_does_not_follow_its_commander(self):
        relax = function_body(self.orders, r"void RelaxTankForPull\(Player\* tank, PlayerbotAI\* ai, bool fromRun\)\s*\{")
        self.assertIn('"-follow"', relax)
        hook = function_body(self.orders, r"void BeforeEngineTick\(Player\* bot, PlayerbotAI\* ai\)\s*\{")
        self.assertIn("ShouldHoldLead(", hook)
        self.assertIn("HoldRunLead(leader->GetGUID(), true)", self.run)
        self.assertIn("HoldRunLead(rec.leader, false)", self.run)

    # 6 (#805, owner decision b: a stop is acknowledged and the RUN ends at once, also with the lead dead and the party fighting; only the party release
    # waits for the fight, at most kReleasePendingMaxMs, and the fight is never interrupted. The policy itself is tested in test_run_stop_policy.cpp)
    def test_stop_in_combat_ends_the_run_and_defers_only_the_release(self):
        header = text("run/TbRun.h")
        self.assertIn("kReleasePendingMaxMs = stoppolicy::kReleaseMaxMs", header)
        self.assertNotIn("kStopPendingMaxMs", header)
        self.assertNotIn("stopPending", header)
        pure = text("run/TbRunStopPure.h")
        self.assertRegex(pure, r"constexpr uint32_t kReleaseMaxMs = 90000;")
        stop = function_body(self.run, r"StopOutcome StopRun\(RunRec& rec, uint32 nowMs, std::string const& reason\)\s*\{")
        self.assertIn("stoppolicy::PlanStop(PartyInCombat(rec))", stop)
        self.assertIn("Finish(rec, nowMs, true, note, plan.releaseDeferred)", stop)
        finish = function_body(self.run, r"uint32 Finish\(RunRec& rec, uint32 nowMs, bool stopped, std::string const& why, bool deferRelease = false\)\s*\{")
        # the end of the run (endedMs) is written in the same call as the deferral, so no tick or caller sees a live run
        self.assertLess(finish.index("rec.releasePending = true"), finish.index("rec.endedMs"))
        tick = function_body(self.run, r"void TickRun\(RunRec& rec, uint32 nowMs\)\s*\{")
        self.assertNotIn("stopPending", tick)
        update = function_body(self.run, r"void Update\(uint32 diffMs\)\s*\{")
        self.assertIn("ReleaseParty(*rec, nowMs, action ==", update)
        # a record that leaves the table, and a new run over the same bots, never skip the release
        remove = function_body(self.run, r"bool Remove\(ObjectGuid leader\)\s*\{")
        self.assertIn("ReleaseParty(", remove)
        # a start releases a conflicting pending record BEFORE it changes a role or a binding; a second stop forces the release; the lease holds the bots
        for start, roles in (("StartOutcome StartRun(", "CommitStartRoles(leader, others)"), ("StartOutcome StartPlayerLedRun(", "CommitStartRoles(tank, bots)")):
            body = function_body(self.run, r"%s[^{]*\{" % re.escape(start))
            self.assertIn("ReleasePendingOver(party, nowMs)", body)
            self.assertLess(body.index("ReleasePendingOver(party, nowMs)"), body.index(roles))
        stop2 = function_body(self.run, r"StopOutcome StopRun\(RunRec& rec, uint32 nowMs, std::string const& reason\)\s*\{")
        self.assertIn("stoppolicy::StopForcesRelease(Ended(rec), rec.releasePending)", stop2)
        lease = function_body(self.run, r"bool LiveRunMember\(ObjectGuid bot\)\s*\{")
        self.assertIn("stoppolicy::KeepsDungeonLease(Ended(*rec), rec->releasePending)", lease)
        # a hand order after the stop is the newer decision: baseline at the deferral, release without stay when it shows
        finish2 = function_body(self.run, r"uint32 Finish\(RunRec& rec, uint32 nowMs, bool stopped, std::string const& why, bool deferRelease = false\)\s*\{")
        self.assertIn("BaselineOrders(rec)", finish2)
        self.assertIn("stoppolicy::DecideRelease(inCombat, rec->releasePendingSinceMs, nowMs, handOrder)", update)
        self.assertIn("skipStay ? 0 : StayParty(rec)", self.run)
        # the mid-run joiner check reads the same predicate, and a leader's logout keeps a record whose release waits (Update removes it after the release)
        held = function_body(self.run, r"bool HeldByOtherRun\(RunRec const& rec, ObjectGuid bot\)\s*\{")
        self.assertIn("stoppolicy::RecordHoldsBots(Ended(*other), other->releasePending)", held)
        logout = function_body(self.run, r"void OnBotLogout\(ObjectGuid leader\)\s*\{")
        self.assertIn("stoppolicy::RemoveOnLeaderLogout(Ended(*rec), rec->releasePending)", logout)
        self.assertIn("Remove(rec->leader)", update)

    # 6b (#805, the frozen Cathedral run): a lead bot that cannot be read does not leave the tick waiting for ever with no event
    def test_unreadable_lead_is_bounded_and_a_dead_lead_is_said(self):
        tick = function_body(self.run, r"void TickRun\(RunRec& rec, uint32 nowMs\)\s*\{")
        self.assertIn("stoppolicy::LeadUnreadableTick(rec.leadWatch, dt)", tick)
        self.assertIn('PauseWith(rec, "lead-unreadable")', tick)
        self.assertIn("stoppolicy::LeadReadTick(rec.leadWatch, !facts.leadAlive, dt)", tick)
        self.assertIn('"lead-dead"', tick)

    # 8
    def test_focus_is_ok_only_for_a_live_unseen_unit(self):
        self.assertIn("FocusMarkWaits(", self.orders)
        self.assertNotRegex(self.orders, r"seen && !seen->Get\(\)\)\s*\n\s*return \"ok\"")


if __name__ == "__main__":
    unittest.main()
