#!/usr/bin/env python3
"""Wiring pins for TBF #821: which members a bot-led run carries in its party besides its live bots.

The rule (TbRunPartyPlayersPure.h) is behaviour-tested by forever/tools/test_run_party_players.cpp, compiled and run here, on the real policy:
the binding player in the world is carried; out of the world (between maps, logged out) he is a player off the map for the policy (a pull or
a boss held, walks go on, no count reset), never a pause; any other real player (in the world, between maps or logged out) refuses the start
and pauses the run until he leaves; a slot out of the world keeps its old `not-bot` start refusal; an all-bot run never pauses; the run ends
when the binding it started on ends with its player in the party. The host glue needs a live server, so it is pinned in the source:

  1 the rule reads only the binding (the lead bot's commander) and the party (each real member, the binding player, where he is)
  2 the start, the run's tick, the facts, the start check and `.bot run resume` all go through it
  3 a server-owned run keeps its old pause note and start refusal

Run: python3 -m unittest forever/tools/test_run_party_players_wiring.py
"""
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SRC = ROOT / "forever" / "src"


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


class TheRuleIsPure(unittest.TestCase):
    def test_the_header_includes_no_core_type(self):
        pure = text("host/run/TbRunPartyPlayersPure.h")
        includes = re.findall(r'#include\s+[<"]([^>"]+)[>"]', pure)
        self.assertEqual(sorted(includes), ["cstdint", "string", "vector"])

    def test_the_glue_reads_the_binding_and_where_each_member_is(self):
        orders = text("host/run/TbRunOrders.cpp")
        binder = function_body(orders, r"ObjectGuid BindingPlayerOf\(ObjectGuid leader\)\s*\{")
        self.assertIn("h3::CommanderGuid(leader)", binder)
        self.assertIn("BotMgr::Instance().IsBot(commander)", binder)
        lead = function_body(orders, r"partyplayers::LeadCommander ReadLeadCommander\(ObjectGuid leader\)\s*\{")
        self.assertIn("h3::CommanderGuid(leader)", lead)
        member = function_body(orders, r"partyplayers::Member ReadMember\(ObjectGuid bindingPlayer, ObjectGuid member, std::string const& name\)\s*\{")
        # the member IS the lead bot's commander, not merely "the commander is online"
        self.assertIn("member == bindingPlayer", member)
        # a loading screen keeps the character loaded (FindConnectedPlayer), FindPlayer would read it as logged out
        self.assertIn("ObjectAccessor::FindConnectedPlayer(member)", member)
        self.assertNotIn("FindPlayer(", member.replace("FindConnectedPlayer(", ""))
        self.assertIn("Presence::BetweenMaps", member)
        party = function_body(orders, r"partyplayers::PartyVerdict JudgeRunParty\(ObjectGuid leader, Group const\* group\)\s*\{")
        self.assertIn("!BotMgr::Instance().IsBot(slot.guid)", party)
        self.assertIn("ReadMember(bindingPlayer, slot.guid, slot.name)", party)


class EveryPathGoesThroughTheRule(unittest.TestCase):
    def test_the_tick_pauses_only_for_a_stranger(self):
        run = text("host/run/TbRun.cpp")
        tick = function_body(run, r"void TickRun\(RunRec& rec, uint32 nowMs\)\s*\{")
        self.assertIn("JudgeRunParty(rec.leader, group)", tick)
        self.assertIn("bool const pauseForPlayer = partyplayers::Waits(party);", tick)
        self.assertLess(tick.index("SystemRun::JoinFlagAfterScan("), tick.index("SystemRun::DecideJoinStep("))
        self.assertIn("DungeonRun::PausePlayer(run, waitNote);", tick)
        self.assertIn("PauseWith(rec, partyplayers::kJoinPauseCode);", tick)
        # a server-owned run keeps its old note
        self.assertIn("partyplayers::PlayerBound(commander) ? partyplayers::WaitNote(commander, party) : std::string(SystemRun::kPlayerJoinedNote)", tick)
        self.assertNotIn("RealPlayersMayJoin", run)

    def test_the_items_taken_for_the_binding_player_pause_the_run(self):
        run = text("host/run/TbRun.cpp")
        tick = function_body(run, r"void TickRun\(RunRec& rec, uint32 nowMs\)\s*\{")
        self.assertIn("bool const itemsTaken = TickGiven(rec, lead, realPlayer);", tick)
        self.assertIn("partyplayers::PausesForTakenItems(itemsTaken, pauseForPlayer, run.state == State::Running)", tick)
        self.assertIn("DungeonRun::Pause(run, partyplayers::TakenItemsNote(party.bindingPlayer, warn));", tick)
        give = function_body(text("host/run/TbRunGiveItems.cpp"), r"bool TickGiven\(RunRec& rec, Player\* lead, bool realPlayer\)\s*\{")
        self.assertIn("return plan.takeAll && plan.pauseForPlayer;", give)

    def test_the_run_ends_with_its_binding(self):
        run = text("host/run/TbRun.cpp")
        tick = function_body(run, r"void TickRun\(RunRec& rec, uint32 nowMs\)\s*\{")
        self.assertIn("rec.bindingPlayerInParty = group->IsMember(rec.bindingPlayer);", tick)
        self.assertIn("partyplayers::BindingEnded(true, rec.bindingPlayerInParty, BindingPlayerOf(rec.leader) == rec.bindingPlayer)", tick)
        self.assertLess(tick.index("partyplayers::BindingEnded("), tick.index("JudgeRunParty(rec.leader, group)"))
        start = function_body(run, r"StartOutcome StartRun\(Player\* leader, ai::DungeonPlan const\* plan,[^)]*\)\s*\{")
        self.assertIn("rec->bindingPlayer = BindingPlayerOf(leader->GetGUID());", start)

    def test_the_facts_read_the_away_binding_player_as_a_player_off_the_map(self):
        facts = text("host/run/TbRunFacts.cpp")
        body = function_body(facts, r"void ReadParty\(Ctx& c, Facts& f, bool& playerInGroup, fx::Config const& cfg\)\s*\{")
        away = body[body.index("order[i] == c.rec->bindingPlayer"):]
        away = away[:away.index("continue;")]
        for line in ("p.onMap = false;", "p.alive = true;", "p.online = ObjectAccessor::FindConnectedPlayer(order[i]) != nullptr;", "f.players.push_back(p);"):
            self.assertIn(line, away)
        self.assertLess(body.index("order[i] == c.rec->bindingPlayer"), body.index("++f.unreadMemberSlots;"))

    def test_the_start_judges_a_slot_before_it_asks_for_it_in_the_world(self):
        run = text("host/run/TbRun.cpp")
        start = function_body(run, r"StartOutcome StartRun\(Player\* leader, ai::DungeonPlan const\* plan,[^)]*\)\s*\{")
        judge = start.index("partyplayers::StartRefusal(ReadLeadCommander(leader->GetGUID()), real)")
        self.assertLess(judge, start.index('return refuse("not-bot", slot.name + " is not in the world'))
        for code in ("not-bot", "player-away", "player-in-group"):
            self.assertIn('return refuse("%s", judged.detail);' % code, start)
        # a carried player is never bound, cleared or bag-checked
        self.assertLess(start.index("if (realPlayer)\n            continue;"), start.index("bagParty.push_back(member);"))

    def test_the_start_check_skips_only_the_carried_player(self):
        orders = text("host/run/TbRunOrders.cpp")
        check = function_body(orders, r"bool StartCheck\(ObjectGuid leader, std::string& code, std::string& message\)\s*\{")
        self.assertIn("partyplayers::Judge(ReadLeadCommander(leader), ReadMember(BindingPlayerOf(leader), slot.guid, slot.name)) == partyplayers::Verdict::Carried", check)

    def test_a_resume_is_refused_with_the_reason(self):
        run = text("host/run/TbRun.cpp")
        resume = function_body(run, r"StateOutcome ResumeRun\(RunRec& rec, uint32 nowMs\)\s*\{")
        self.assertIn("JudgeRunParty(rec.leader, group)", resume)
        self.assertIn('return refuse("player-in-group", partyplayers::WaitNote(ReadLeadCommander(rec.leader), party));', resume)


class TheRuleBehaves(unittest.TestCase):
    def test_the_party_players_test_builds_and_passes(self):
        if shutil.which("g++") is None:
            self.skipTest("no g++")
        build = Path(tempfile.mkdtemp(prefix="run-party-players-"))
        binary = build / "test_run_party_players"
        source = ROOT / "forever" / "tools" / "test_run_party_players.cpp"
        built = subprocess.run(["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT), str(source), "-o", str(binary)],
                               capture_output=True, text=True, timeout=180)
        self.assertEqual(built.returncode, 0, "did not compile:\n%s%s" % (built.stdout, built.stderr))
        ran = subprocess.run([str(binary)], capture_output=True, text=True, timeout=120)
        self.assertEqual(ran.returncode, 0, "failed:\n%s%s" % (ran.stdout, ran.stderr))
        self.assertIn("RESULT: PASS", ran.stdout)


if __name__ == "__main__":
    unittest.main()
