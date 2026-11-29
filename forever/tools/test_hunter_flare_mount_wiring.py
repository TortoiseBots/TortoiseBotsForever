#!/usr/bin/env python3
"""Wiring pins for the hunter's Flare row and the combat mount-state trigger (TBF #564).

Two object kinds the slice never registered, each one a row that could not fire:

  * `nearest stealthed unit` (NearestStealthedSingleUnitValue, values/NearestUnitsValue.h) is what the compiled
    hunter trigger `stealthed nearby` and its `flare` action read. Only the list form `nearest stealthed units`
    was registered, so the single-unit read resolved to the missing-value stand-in and the trigger always saw
    no target. Both hunter rows (combat ACTION_HIGH + 1, non-combat ACTION_NORMAL + 3) were already in
    HunterStrategy.cpp, and `flare` + `stealthed nearby` are registered by the compiled hunter context.
  * `mounted` exists twice: the value (IsMountedValue) has been registered since slice 1, the trigger
    (IsMountedTrigger, triggers/GenericTriggers.h) had not. The class and combat strategies schedule
    `check mount state` on the `mounted` trigger, so a mounted bot never ran the dismount check in combat.

The pins: both keys are in slice_gen_context.py, the generated SliceAiObjectContext.cpp registers each with the
full build's own creator, the generator is up to date, the compiled sources that name them are on the slice list,
and the rows that use them are where the registration expects them.

Run: python3 -m unittest forever/tools/test_hunter_flare_mount_wiring.py
"""
import os
import subprocess
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import slice_registry_check as chk  # noqa: E402
import slice_gen_context as gen  # noqa: E402

ROOT = chk.ROOT

KEYS = [
    ("value", "nearest stealthed unit"),
    ("value", "nearest stealthed units"),
    ("trigger", "mounted"),
    ("value", "mounted"),
    ("trigger", "check mount state"),
    ("action", "check mount state"),
]

# Registered by the hunter class context, compiled as it is (HunterAiObjectContext.cpp): the row and the trigger
# the new value serves. They need no generator line.
HUNTER_CONTEXT = "ai/playerbot/strategy/hunter/HunterAiObjectContext.cpp"
HUNTER_KEYS = [("trigger", "stealthed nearby"), ("action", "flare")]

# The compiled sources that reference each new key by string, per the registry check's own scan.
REFERRED_BY = {
    ("value", "nearest stealthed unit"): {"ai/playerbot/strategy/hunter/HunterTriggers.h"},
    ("trigger", "mounted"): {"ai/playerbot/strategy/generic/ClassStrategy.cpp",
                            "ai/playerbot/strategy/generic/CombatStrategy.cpp"},
}


def read(relative):
    with open(os.path.join(ROOT, relative), encoding="utf-8") as f:
        return f.read()


class Registered(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.full = chk.full_registry()
        cls.registered = chk.slice_registry()
        cls.sources = set(chk.slice_sources())

    def test_generator_lists_every_key(self):
        for kind, key in KEYS:
            self.assertIn(key, gen.KEYS[kind], "%s '%s' is not in slice_gen_context.py" % (kind, key))

    def test_generated_context_registers_every_key_with_the_full_builds_creator(self):
        for kind, key in KEYS:
            self.assertIn(key, self.registered[kind], "%s '%s' is not in SliceAiObjectContext.cpp" % (kind, key))
            self.assertEqual(self.registered[kind][key]["expr"], self.full[kind][key]["expr"], key)

    def test_generated_context_is_up_to_date(self):
        proc = subprocess.run([sys.executable, os.path.join(HERE, "slice_gen_context.py"), "--check"],
                              capture_output=True, text=True, timeout=120)
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)

    def test_generated_context_includes_the_header_that_defines_each_new_class(self):
        text = read("forever/src/slice/SliceAiObjectContext.cpp")
        self.assertIn('#include "playerbot/strategy/values/NearestUnitsValue.h"', text)
        self.assertIn('#include "playerbot/strategy/triggers/GenericTriggers.h"', text)

    def test_the_hunter_context_registers_the_row_and_its_trigger(self):
        registered = {(e["kind"], e["key"]) for e in chk.parse_creators(os.path.join(ROOT, HUNTER_CONTEXT))}
        for pair in HUNTER_KEYS:
            self.assertIn(pair, registered, "%s '%s' is not in %s" % (pair[0], pair[1], HUNTER_CONTEXT))

    def test_the_sources_that_name_the_new_keys_are_compiled(self):
        refs = chk.referenced()
        for pair, files in REFERRED_BY.items():
            self.assertIn(pair, refs, "%s '%s' is not referenced by any slice source" % pair)
            self.assertTrue(files <= refs[pair]["files"], (pair, refs[pair]["files"]))
        for rel in REFERRED_BY[("trigger", "mounted")]:
            self.assertIn(rel, self.sources)


class Rows(unittest.TestCase):
    def test_the_hunter_rows_still_fire_flare_on_the_stealth_trigger(self):
        text = read("ai/playerbot/strategy/hunter/HunterStrategy.cpp")
        for start in (text.index("void HunterStrategy::InitCombatTriggers"),
                      text.index("void HunterStrategy::InitNonCombatTriggers")):
            block = text[start:text.index("\n}\n", start)]
            self.assertIn('"stealthed nearby"', block)
            self.assertIn('"flare"', block)
            # The row must come after the trigger in the same TriggerNode: the trigger names the row below it.
            self.assertLess(block.index('"stealthed nearby"'), block.index('"flare"'), start)

    def test_the_class_and_combat_strategies_schedule_the_mount_check_on_the_mounted_trigger(self):
        for rel in ("ai/playerbot/strategy/generic/ClassStrategy.cpp",
                    "ai/playerbot/strategy/generic/CombatStrategy.cpp"):
            text = read(rel)
            start = text.index("InitCombatTriggers")
            block = text[start:text.index("\n}\n", start)]
            self.assertIn('"mounted"', block, rel)
            self.assertIn('"check mount state"', block, rel)
            self.assertLess(block.index('"mounted"'), block.index('"check mount state"'), rel)


if __name__ == "__main__":
    unittest.main()
