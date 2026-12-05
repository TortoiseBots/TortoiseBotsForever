"""Guards the plan flag table: every kPlanFlag* constant is one distinct bit of ai_dungeon_step.flags.

A clash is silent in the game: two flags with the same value read as each other. That happened between two
branches (a swim flag and the rest-to-full flag both 524288), and only a live run showed it: a rest row was
read as a row that may end in deep water. The constants live in one header, so this reads that header and
checks the whole table, including any constant added later.

Run: python3 -m unittest tools/test_plan_flag_bits.py
"""
import os
import re
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HEADER = os.path.join(ROOT, "ai", "playerbot", "DungeonPlanPolicy.h")
FLAG = re.compile(r"constexpr\s+std::uint32_t\s+(kPlanFlag\w+)\s*=\s*(\d+)\s*;")


class PlanFlagBits(unittest.TestCase):
    def test_every_flag_is_one_distinct_bit(self):
        with open(HEADER, encoding="utf-8") as f:
            flags = [(name, int(value)) for name, value in FLAG.findall(f.read())]
        # The table is the loader's whole vocabulary: an empty read means the pattern or the path moved, not a
        # header without flags.
        self.assertGreaterEqual(len(flags), 18, flags)
        bad = [(name, value) for name, value in flags if value <= 0 or value & (value - 1)]
        self.assertEqual([], bad, "a plan flag must be one bit: " + repr(bad))
        seen = {}
        for name, value in flags:
            self.assertNotIn(value, seen, "flags %s and %s share %d" % (seen.get(value), name, value))
            seen[value] = name


if __name__ == "__main__":
    unittest.main()
