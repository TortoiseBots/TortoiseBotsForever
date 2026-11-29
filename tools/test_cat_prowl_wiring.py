"""Feral cat prowl opener wiring (#561).

The default cat combat kit armed "dps feral" ... "behind" but never "stealth", so the class update action had no
"dps feral/cat" + "stealth" pair to derive "stealth dps feral pve" from and the prowl/Pounce/Ravage rows never ran
(TortoiseBots arms "stealth" on the cat kit only, AiFactory.cpp:838 at 906b7193). These pins fail on the code before
#561 and cover the three done-when points: the cat opens from stealth, the bear never prowls, and a druid that leaves
combat while prowling keeps its travel and grind rows.

Run: python3 -m unittest tools/test_cat_prowl_wiring.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
FACTORY = ROOT / "forever/src/slice/SliceAiFactory.cpp"
DRUID_ACTIONS = ROOT / "ai/playerbot/strategy/druid/DruidActions.h"
DRUID_CONTEXT = ROOT / "ai/playerbot/strategy/druid/DruidAiObjectContext.cpp"
CAT_STRATEGY = ROOT / "ai/playerbot/strategy/druid/DpsFeralDruidStrategy.cpp"


def method_body(text, signature):
    """The body of `signature` up to the next top-level definition."""
    start = text.index(signature)
    end = text.index("\n}\n", start) + 3
    return text[start:end]


def add_strategies_call(body, first):
    """The whole addStrategies(...) call whose first argument is `first`."""
    match = re.search(r'addStrategies\(\s*"' + re.escape(first) + r'"[^;]*;', body)
    return match.group(0) if match else ""


class CatProwlWiringTest(unittest.TestCase):
    def setUp(self):
        factory = FACTORY.read_text()
        combat = method_body(factory, "void AiFactory::AddDefaultCombatStrategies(")
        non_combat = method_body(factory, "void AiFactory::AddDefaultNonCombatStrategies(")
        self.cat_kit = add_strategies_call(combat, "dps feral")
        self.bear_kit = add_strategies_call(combat, "tank feral")
        self.cat_non_combat_kit = add_strategies_call(non_combat, 'tank ? "tank feral" : "dps feral"')
        # add_strategies_call escapes the quotes in `first`, so match the ternary on its own.
        if not self.cat_non_combat_kit:
            match = re.search(r'nonCombatEngine->addStrategies\(tank \? "tank feral" : "dps feral"[^;]*;', non_combat)
            self.cat_non_combat_kit = match.group(0) if match else ""

    def test_cat_combat_kit_arms_stealth_after_behind(self):
        self.assertTrue(self.cat_kit, "the druid's cat combat kit is gone from SliceAiFactory.cpp")
        self.assertRegex(self.cat_kit, r'"behind",\s*"stealth"')

    def test_bear_combat_kit_does_not_arm_stealth(self):
        self.assertTrue(self.bear_kit, "the druid's bear combat kit is gone from SliceAiFactory.cpp")
        self.assertNotIn('"stealth"', self.bear_kit)

    def test_non_combat_kit_does_not_arm_stealth(self):
        self.assertTrue(self.cat_non_combat_kit, "the druid's non-combat kit is gone from SliceAiFactory.cpp")
        self.assertNotIn('"stealth"', self.cat_non_combat_kit)

    def test_class_update_action_derives_the_stealth_kit(self):
        actions = DRUID_ACTIONS.read_text()
        self.assertIn('strategiesRequired = { "dps feral/cat", "stealth" };', actions)
        self.assertIn('"stealth dps feral pve", strategiesRequired', actions)

    def test_opener_rows_cast_prowl_then_pounce_or_ravage(self):
        strategy = CAT_STRATEGY.read_text()
        rows = method_body(strategy, "void DpsFeralDruidStealthStrategy::InitCombatTriggers(")
        for trigger, action in (("stealth", "stealth"), ("behind target", "pounce"),
                                ("not behind target", "ravage"), ("kick", "pounce"), ("unstealth", "unstealth")):
            self.assertRegex(rows, r'"' + re.escape(trigger) + r'",\s*NextAction::array\(0, new NextAction\("'
                             + re.escape(action) + r'"')
        context = DRUID_CONTEXT.read_text()
        self.assertIn('creators["stealth"] = [](PlayerbotAI* ai) { return new CastProwlAction(ai); };', context)
        self.assertIn('creators["pounce"] = [](PlayerbotAI* ai) { return new CastPounceAction(ai); };', context)
        self.assertIn('creators["ravage"] = [](PlayerbotAI* ai) { return new CastRavageAction(ai); };', context)

    def test_prowling_out_of_combat_keeps_travel_and_grind(self):
        strategy = CAT_STRATEGY.read_text()
        multipliers = method_body(strategy, "void DpsFeralDruidStealthedStrategy::InitNonCombatMultipliers(")
        self.assertNotIn("push_back", multipliers)


if __name__ == "__main__":
    unittest.main()
