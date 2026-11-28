"""The lock-opening target flag must be the core's TARGET_FLAG_GAMEOBJECT_ITEM (0x4000), not the donor's 0x100.

With the compat layer inlined the donor spelling TARGET_FLAG_LOCKED is gone everywhere; the
production code names the core flag directly and asserts its value in UseItemAction.cpp.
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
USE_ITEM = (ROOT / "ai/playerbot/strategy/actions/UseItemAction.cpp").read_text()


class TargetFlagLockedTest(unittest.TestCase):
    def test_the_lock_path_names_the_core_lock_flag(self):
        match = re.search(r"static_assert\((TARGET_FLAG_\w+)\s*==\s*0x4000", USE_ITEM)
        self.assertIsNotNone(match)
        self.assertEqual(match.group(1), "TARGET_FLAG_GAMEOBJECT_ITEM")

    def test_use_item_action_asserts_the_value(self):
        self.assertIn("static_assert(TARGET_FLAG_GAMEOBJECT_ITEM == 0x4000", USE_ITEM)


if __name__ == "__main__":
    unittest.main()
