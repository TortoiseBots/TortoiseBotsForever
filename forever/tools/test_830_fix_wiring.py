#!/usr/bin/env python3
"""Wiring pins for the #830 fixes on the run leader's fight read. The host tick needs a live server, so the seam is pinned in the source; the rules
themselves are behaviour-tested in forever/tools/test_run_combat_policy.cpp and tools/test_dungeon_run_policy.cpp.

  1 the tick carries out the policy's combat drops (CombatDropTick) and only for bots: a real player's flag is never cleared, and a bot that fights
    again since the read keeps its fight
  2 a skip is refused while the run still counts a fight (a boss or event phase holds the flag with no victim), not only while a member has a
    victim or an attacker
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


class CombatDropsAreApplied(unittest.TestCase):
    def test_the_tick_applies_the_policy_drops_for_bots_only(self):
        run = text("run/TbRun.cpp")
        body = function_body(run, r"void ApplyCombatDrops\(RunRec& rec, DungeonRun::Facts const& facts, uint32 nowMs\)\s*\{")
        self.assertIn("DungeonRun::DropCombatNames(run, facts)", body)
        self.assertIn("BotMgr::Instance().IsBot(bot->GetGUID())", body)
        # the phantom kind's own re-read: a bot that engaged since the policy's read keeps its fight, and only the
        # flag is cleared there (an in-flight cast stands)
        self.assertIn("DungeonRun::DropKindOf(run, name) != DungeonRun::Run::CombatDropKind::Unengaged", body)
        self.assertIn("combat::InFight(FightReadOf(bot))", body)
        self.assertIn("bot->CombatStopWithPets(false)", body)
        tick = function_body(run, r"void TickRun\(RunRec& rec, uint32 nowMs\)\s*\{")
        # the policy runs first, the drops it named are carried out in the same tick for both drivers (bot-led and
        # player-led: a player-led run's real player is never touched)
        self.assertGreaterEqual(tick.count("ApplyCombatDrops(rec, facts, nowMs)"), 1)
        self.assertLess(tick.index("DungeonRun::Tick(run, facts, dt)"), tick.index("ApplyCombatDrops(rec, facts, nowMs)"))
        self.assertLess(tick.index("AfterTick(captureKey, run, order)"), tick.index("ApplyCombatDrops(rec, facts, nowMs)"))

    def test_the_skip_reads_the_runs_fight_not_only_the_links(self):
        run = text("run/TbRun.cpp")
        body = function_body(run, r"bool PartyFighting\(RunRec const& rec\)\s*\{")
        # the policy's own fight (rec.run.fighting) keeps the skip: a boss or event phase holds the flag with no victim
        self.assertIn("rec.run.fighting", body)
        self.assertLess(body.index("combat::PartyFighting"), body.index("rec.run.fighting"))


if __name__ == "__main__":
    unittest.main()
