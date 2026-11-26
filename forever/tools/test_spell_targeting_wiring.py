#!/usr/bin/env python3
"""Wiring pins for the cast gate's spell-targeting override (Victory Rush 402927).

The rule is proven by forever/tools/test_spell_targeting.cpp, built and run here. The pins around it cover what that
pure test cannot: both target-alignment gates in PlayerbotAISpells.cpp ask the override before they answer, and the
spell the override names is the one the Forever ledger and the warrior rows use.

Run: python3 -m unittest forever/tools/test_spell_targeting_wiring.py
"""
import pathlib
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
PURE = "forever/src/host/TbSpellTargetingPure.h"
PURE_TEST = "forever/tools/test_spell_targeting.cpp"
GATES = "ai/playerbot/PlayerbotAISpells.cpp"
LEDGER = "docs/developers/data/spell-coverage.tsv"
WARRIOR_ROWS = (
    "ai/playerbot/strategy/warrior/ArmsWarriorStrategy.cpp",
    "ai/playerbot/strategy/warrior/FuryWarriorStrategy.cpp",
    "ai/playerbot/strategy/warrior/ProtectionWarriorStrategy.cpp",
)


def read(rel):
    return (ROOT / rel).read_text()


class PureRule(unittest.TestCase):
    def test_pure_rule_builds_and_passes(self):
        gxx = shutil.which("g++")
        if not gxx:
            self.skipTest("no g++")
        exe = pathlib.Path(tempfile.mkdtemp()) / "test_spell_targeting"
        build = subprocess.run(
            [gxx, "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT), str(ROOT / PURE_TEST), "-o", str(exe)],
            capture_output=True, text=True, timeout=300)
        self.assertEqual(build.returncode, 0, "pure test does not compile:\n" + build.stderr[-3000:])
        run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=60)
        self.assertEqual(run.returncode, 0, "pure test failed:\n" + run.stdout + run.stderr)
        self.assertIn("0 failed", run.stdout)


class GateWiring(unittest.TestCase):
    def test_both_alignment_gates_ask_the_override(self):
        gates = read(GATES)
        self.assertEqual(gates.count("TortoiseBots::spelltarget::TargetsEnemy(spellInfo->Id, IsPositiveSpell(spellInfo))"), 2,
                         "both target-alignment gates must route the core's answer through the override")
        # The raw core answer may not decide a gate any more: that is the bug.
        self.assertNotRegex(gates, r"const bool positiveSpell = IsPositiveSpell\(")

    def test_header_is_core_free(self):
        pure = read(PURE)
        for forbidden in ('#include "PlayerbotAI', "WorldSession", "Player*", "sServerFacade"):
            self.assertNotIn(forbidden, pure, "the override must stay core-free so the pure test can build it")
        self.assertIn("case 402927:", pure)
        self.assertIn("return !positiveByCore;", pure)


class SpellIdentity(unittest.TestCase):
    def test_override_names_the_warrior_spell(self):
        self.assertIn("402927", read(LEDGER))
        self.assertIn("case 402927:", read(PURE))
        for row in WARRIOR_ROWS:
            self.assertIn('"victory rush"', read(row), f"{row} must keep the row the override unblocks")


if __name__ == "__main__":
    unittest.main()
