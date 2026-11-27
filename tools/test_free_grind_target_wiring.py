"""The free-bot target rule is ForeverCore's, and only a free bot without a real master asks it.

W1's `policy/world/FreeGrindPolicy.h` (a free bot only STARTS a fight with an
ordinary hostile or neutral NPC) answers for a bot whose `RandomBotFacade::IsFreeBot`
is true and that follows no real player. Both new-pull paths of `GrindTargetValue`
test that condition first and only then ask the rule, so a commanded bot reads no
fact and keeps its player's own rules.

The rule itself is `forever/tools/test_free_grind_policy.cpp`; its wiring on
the Forever side is `forever/tools/test_w1_wiring.py`.

The pin is on the branch that calls the rule, not on the file: the idle fallback
also carries the free-bot expression in its wider-scan eligibility test, so a
plain search would still find the gate with the rule's own guard removed.
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
GRIND = (ROOT / "ai/playerbot/strategy/values/GrindTargetValue.cpp").read_text()
FREE_GATE = "sRandomBotFacade.IsFreeBot(bot) && !ai->HasRealPlayerMaster()"
RULE = "TortoiseBots::world::FreeBotMayStartFight("
# The gate opening an `if`: as its whole condition, or as the condition's first conjunct.
GATE_IF = re.compile(r"if \(" + re.escape(FREE_GATE) + r"(?: &&|\))")


def body(text, start, end):
    i = text.index(start)
    return text[i:text.index(end, i + len(start))]


class FreeGrindTargetWiringTest(unittest.TestCase):
    def test_the_gate_is_the_free_bot_without_a_real_master(self):
        self.assertTrue(GATE_IF.search(GRIND))

    def test_both_pull_paths_gate_the_rule_on_that_condition(self):
        for fn in (body(GRIND, "Unit* GrindTargetValue::FindTargetForGrinding(", "\n}\n"),
                   body(GRIND, "Unit* GrindTargetValue::FindIdleFallbackTarget(", "\n}\n")):
            rules = [match.start() for match in re.finditer(re.escape(RULE), fn)]
            self.assertEqual(len(rules), 1)
            for at in rules:
                gates = [match.end() for match in GATE_IF.finditer(fn[:at])]
                self.assertTrue(gates, "the rule runs without the free-bot gate")
                # The rule is still inside the gate's own branch (the block has not closed)...
                self.assertNotIn("}", fn[gates[-1]:at], "the gate's block closed before the rule")
                # ...and is still the condition that gates the pick (a free bot refuses the target).
                self.assertEqual(fn[at - 1], "!", "the rule's refusal is not gated")


if __name__ == "__main__":
    unittest.main()
