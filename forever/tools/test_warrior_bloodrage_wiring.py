#!/usr/bin/env python3
"""Bloodrage wiring pins for TBF #916: the warrior Bloodrage trigger arms on the fight's real state, not only on the pull.

The gate lives in ai/playerbot/WarriorRageGatePolicy.h and is behaviour-tested
by tools/test_warrior_rage_gate_policy.cpp, compiled and run here too. These
pins prove the trigger feeds it the fight's real state and that the row stays
in the protection kit's combat triggers (the opening cast).

  1 the trigger arms on the spell's cooldown, the bot's combat flag, its
    health percent and its rage; it no longer reads MediumHealth
  2 the gate wants the spell ready, in combat, health above 50% and rage
    under 30
  3 the row is a combat trigger of the protection kit at HIGH+2 (below every
    threat builder) and is not queued out of combat
"""
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WARRIOR = ROOT / "ai" / "playerbot" / "strategy" / "warrior"
POLICY = ROOT / "ai" / "playerbot" / "WarriorRageGatePolicy.h"
POLICY_TEST = ROOT / "tools" / "test_warrior_rage_gate_policy.cpp"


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


class TheTriggerReadsTheFightsState(unittest.TestCase):
    def test_the_gate_gets_cooldown_combat_health_and_rage(self):
        body = function_body((WARRIOR / "WarriorTriggers.cpp").read_text(),
                             r"bool BloodrageBuffTrigger::IsActive\(\)\s*\{")
        self.assertIn("sServerFacade.IsSpellReady(bot, spellId)", body)
        self.assertIn("sServerFacade.IsInCombat(bot)", body)
        self.assertIn('AI_VALUE2(uint8, "health", "self target")', body)
        self.assertIn('AI_VALUE2(uint8, "rage", "self target")', body)
        # The 70% medium-health gate is what parked the tank at a thin bar.
        self.assertNotIn("mediumHealth", body)


class TheGateIsReadyInCombatAboveHalfHealthUnderThirtyRage(unittest.TestCase):
    def test_the_policy_holds_the_issued_thresholds(self):
        policy = POLICY.read_text()
        self.assertIn("WARRIOR_BLOODRAGE_RAGE_FLOOR = 30;", policy)
        self.assertIn("WARRIOR_BLOODRAGE_HEALTH_FLOOR = 50;", policy)
        body = function_body(policy, r"inline bool ShouldBloodrage\([^)]*\)\s*\{")
        self.assertIn("spellReady", body)
        self.assertIn("inCombat", body)
        self.assertIn("healthPercent > WARRIOR_BLOODRAGE_HEALTH_FLOOR", body)
        self.assertIn("rage < WARRIOR_BLOODRAGE_RAGE_FLOOR", body)


class TheRowStaysInTheProtectionCombatKit(unittest.TestCase):
    def test_the_row_is_queued_at_high_two_in_combat(self):
        text = (WARRIOR / "ProtectionWarriorStrategy.cpp").read_text()
        combat = function_body(text, r"void ProtectionWarriorStrategy::InitCombatTriggers\(std::list<TriggerNode\*>& triggers\)\s*\{")
        row = re.search(r'"bloodrage",\s*NextAction::array\(0, new NextAction\("bloodrage", (ACTION_HIGH \+ \d+)\)', combat)
        self.assertIsNotNone(row, "protection no longer queues Bloodrage in combat")
        self.assertEqual(row.group(1), "ACTION_HIGH + 2", "the opening cast keeps its slot below every threat builder")

        non_combat = function_body(text, r"void ProtectionWarriorStrategy::InitNonCombatTriggers\(std::list<TriggerNode\*>& triggers\)\s*\{")
        self.assertNotIn('"bloodrage"', non_combat)


class ThePureGateRuns(unittest.TestCase):
    def test_the_rage_gate_policy_test_builds_and_passes(self):
        if shutil.which("g++") is None:
            self.skipTest("no g++")
        build = Path(tempfile.mkdtemp(prefix="warrior-bloodrage-"))
        binary = build / "test_warrior_rage_gate_policy"
        built = subprocess.run(["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", str(POLICY_TEST), "-o", str(binary)],
                               capture_output=True, text=True, timeout=180)
        self.assertEqual(built.returncode, 0, "did not compile:\n%s%s" % (built.stdout, built.stderr))
        ran = subprocess.run([str(binary)], capture_output=True, text=True, timeout=120)
        self.assertEqual(ran.returncode, 0, "failed:\n%s%s" % (ran.stdout, ran.stderr))
        self.assertIn("All TortoiseBots warrior rage gate policy tests passed.", ran.stdout)


if __name__ == "__main__":
    unittest.main()
