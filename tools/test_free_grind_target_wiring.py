"""The free-bot target rule is ForeverCore's, and only a free bot without a real master asks it.

W1's `policy/world/FreeGrindPolicy.h` (a free bot only STARTS a fight with an
ordinary hostile or neutral NPC) answers for a bot whose `RandomBotFacade::IsFreeBot`
is true and that follows no real player. Both new-pull paths of `GrindTargetValue`
test that condition first and only then ask the rule, so a commanded bot reads no
fact and keeps its player's own rules.

The rule itself is `forever/tools/test_free_grind_policy.cpp`; its wiring on
the Forever side is `forever/tools/test_w1_wiring.py`.
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
GRIND = (ROOT / "ai/playerbot/strategy/values/GrindTargetValue.cpp").read_text()
FREE_GATE = "sRandomBotFacade.IsFreeBot(bot) && !ai->HasRealPlayerMaster()"


def body(text, start, end):
    i = text.index(start)
    return text[i:text.index(end, i + len(start))]


class FreeGrindTargetWiringTest(unittest.TestCase):
    def test_the_gate_is_the_free_bot_without_a_real_master(self):
        self.assertIn("if (" + FREE_GATE + ")", GRIND)

    def test_both_pull_paths_test_the_gate_before_the_rule(self):
        for fn in (body(GRIND, "Unit* GrindTargetValue::FindTargetForGrinding(", "\n}\n"),
                   body(GRIND, "Unit* GrindTargetValue::FindIdleFallbackTarget(", "\n}\n")):
            self.assertIn(FREE_GATE, fn)
            self.assertLess(fn.index(FREE_GATE), fn.index("FreeBotMayStartFight("))


if __name__ == "__main__":
    unittest.main()
