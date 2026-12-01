#!/usr/bin/env python3
"""Wiring pins for the queue formation and the group-leader dungeon travel gate.

`line target` is what QueueFormation::GetTargetName returns and FollowTargetValue reads: the party member each
queue follower in `.bot formation queue` walks behind. `near leader` is what the dungeon travel step ANDs into the
party's group check: true for the group master and for a member within react distance of it. Unregistered, the
slice's missing-key stand-in answers both: a null unit ends every follower's column, and a false value refuses
the leader's step into a dungeon in sight.

The pins prove the two stay registered through the generator, with the full build's own creator and kind, that the
missing-key guard no longer answers them, that the row sources still name them, and that the line-target
implementation is in the list the slice build reads (an unlisted .cpp leaves the registered class without its
Calculate and the build stops at link).

Run: python3 -m unittest forever/tools/test_queue_formation_wiring.py
"""
import os
import re
import subprocess
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import slice_registry_check as chk  # noqa: E402
import slice_gen_context as gen  # noqa: E402

ROOT = chk.ROOT
LIST = "forever/SLICE-W4.txt"

# (row, key): the compiled row that names the value, and the key it reads.
KEYS = [
    ("queue formation", "line target"),
    ("dungeon travel step", "near leader"),
]


def read(rel):
    with open(os.path.join(ROOT, rel), encoding="utf-8") as f:
        return f.read()


class Registered(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.full = chk.full_registry()

    def test_generator_lists_every_key(self):
        for row, key in KEYS:
            self.assertIn(key, gen.KEYS["value"], "%s: value '%s' is not in slice_gen_context.py" % (row, key))

    def test_generated_context_registers_every_key_with_the_full_builds_creator(self):
        slice_reg = chk.slice_registry()
        for row, key in KEYS:
            self.assertIn(key, slice_reg["value"], "%s: value '%s' is not in SliceAiObjectContext.cpp" % (row, key))
            self.assertEqual(slice_reg["value"][key]["expr"], self.full["value"][key]["expr"], key)

    def test_creators_are_the_compiled_classes(self):
        slice_reg = chk.slice_registry()
        self.assertIn("new LineTargetValue(ai)", slice_reg["value"]["line target"]["expr"])
        self.assertIn("new IsNearLeaderValue(ai)", slice_reg["value"]["near leader"]["expr"])

    def test_generated_context_is_up_to_date(self):
        proc = subprocess.run([sys.executable, os.path.join(HERE, "slice_gen_context.py"), "--check"],
                              capture_output=True, text=True, timeout=120)
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)

    def test_registry_check_no_longer_lists_them(self):
        proc = subprocess.run([sys.executable, os.path.join(HERE, "slice_registry_check.py"), "--list"],
                              capture_output=True, text=True, timeout=300)
        self.assertEqual(proc.returncode, 0, proc.stdout[-2000:] + proc.stderr)
        self.assertIn("(a) slice keys that are not in the full build, or map elsewhere: 0", proc.stdout)
        for row, key in KEYS:
            self.assertIsNone(re.search(r"(?m)^    %s  " % re.escape(key), proc.stdout),
                              "%s: value '%s' is still on the missing list" % (row, key))

    def test_rows_still_name_the_values(self):
        formations = read("ai/playerbot/strategy/values/Formations.cpp")
        queue = re.search(r"class QueueFormation\b.*?\n    };", formations, re.S)
        self.assertIsNotNone(queue, "QueueFormation is gone from Formations.cpp")
        self.assertIn('GetTargetName() override { return "line target"; }', queue.group(0))

        travel = read("ai/playerbot/strategy/actions/MoveToTravelTargetAction.cpp")
        self.assertRegex(travel, r'AI_VALUE2\(bool, "group and", "near leader"\)')

    def test_line_target_source_is_in_the_slice_list(self):
        with open(os.path.join(ROOT, LIST), encoding="utf-8") as f:
            paths = {line.strip() for line in f if line.strip() and not line.startswith("#")}
        self.assertIn("ai/playerbot/strategy/values/LineTargetValue.cpp", paths,
                      "LineTargetValue.cpp is not in %s" % LIST)


if __name__ == "__main__":
    unittest.main()
