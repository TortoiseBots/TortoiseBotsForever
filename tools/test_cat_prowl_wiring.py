"""Feral cat prowl opener wiring (#561).

The first port armed `"stealth"` in the cat combat kit and relied on the class update action to derive
`"stealth dps feral pve"`. That kit's Prowl row is combat-engine only, and the combat engine is entered by the attack
itself (`AttackAction` -> `OnCombatStarted`), so the cat reached the mob with the opener rows either not armed yet (the
derivation runs off the 5 s `in pve` trigger) or already in combat. Live round 2 saw no Prowl on four pulls and one
prowl only after the target died. These pins cover the mechanism the live trace needs: the cat prowls out of combat,
before the pull, and the kit is armed at build time instead of waiting for the update action.

They fail on the code before this change: the cat non-combat kit had no `"stealth"`, the stealth strategy had no
non-combat Prowl row, `CastProwlAction` would cast outside cat form and while travelling, and the non-combat derivation
required `"dps feral"` (which a free bot's non-combat kit does not carry).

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
        self.combat = method_body(factory, "void AiFactory::AddDefaultCombatStrategies(")
        self.non_combat = method_body(factory, "void AiFactory::AddDefaultNonCombatStrategies(")
        self.cat_kit = add_strategies_call(self.combat, "dps feral")
        self.bear_kit = add_strategies_call(self.combat, "tank feral")
        match = re.search(r'nonCombatEngine->addStrategies\(tank \? "tank feral" : "dps feral"[^;]*;', self.non_combat)
        self.cat_non_combat_kit = match.group(0) if match else ""

    def test_cat_combat_kit_arms_the_opener_at_build_time(self):
        self.assertTrue(self.cat_kit, "the druid's cat combat kit is gone from SliceAiFactory.cpp")
        # "stealth" is the marker the class update action requires; the situation kit itself is armed directly so
        # the Prowl row exists on the pull's first tick, not after the update action's 5 s trigger window.
        self.assertRegex(self.cat_kit, r'"behind",\s*"stealth",\s*"stealth dps feral pve"')

    def test_bear_combat_kit_does_not_arm_stealth(self):
        self.assertTrue(self.bear_kit, "the druid's bear combat kit is gone from SliceAiFactory.cpp")
        self.assertNotIn('"stealth"', self.bear_kit)

    def test_cat_non_combat_kit_arms_the_prowl_row(self):
        self.assertTrue(self.cat_non_combat_kit, "the druid's non-combat kit is gone from SliceAiFactory.cpp")
        self.assertRegex(self.non_combat,
                         r'if \(!tank\)\s*\n\s*nonCombatEngine->addStrategies\("stealth", "stealth dps feral pve", NULL\);')

    def test_free_cat_non_combat_kit_arms_the_prowl_row(self):
        # A free bot takes the pure policy kit: its non-combat spec strategy is the class's healer placeholder, so
        # without this branch the pool's cats never prowl either.
        self.assertRegex(self.non_combat,
                         r'player->GetClass\(\) == CLASS_DRUID && KitSpecTab\(player, facade\) == 1 &&\s*\n'
                         r'\s*EffectiveRole\(player, facade\) != static_cast<uint8>\(BOT_ROLE_TANK\)\)\s*\n'
                         r'\s*nonCombatEngine->addStrategies\("stealth", "stealth dps feral pve", NULL\);')

    def test_bear_non_combat_kit_does_not_arm_stealth(self):
        self.assertTrue(self.cat_non_combat_kit, "the druid's non-combat kit is gone from SliceAiFactory.cpp")
        self.assertNotIn('"stealth"', self.cat_non_combat_kit)

    def test_stealth_kit_prowls_out_of_combat(self):
        strategy = CAT_STRATEGY.read_text()
        rows = method_body(strategy, "void DpsFeralDruidStealthStrategy::InitNonCombatTriggers(")
        self.assertRegex(rows, r'"stealth",\s*NextAction::array\(0, new NextAction\("stealth"')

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

    def test_prowl_only_in_cat_form_and_not_while_travelling(self):
        actions = DRUID_ACTIONS.read_text()
        body = actions[actions.index("class CastProwlAction"):actions.index("class DruidUnstealthAction")]
        # A cast outside cat form (or without the spell) fails, and Execute reports success either way: an ungated
        # row would end every tick.
        self.assertIn('!ai->HasAura("cat form", bot) || !ai->HasSpell("prowl")', body)
        # Prowl halves run speed, so a cat on a trip prowls at its destination, not on the way.
        self.assertIn('AI_VALUE(bool, "travel target traveling")', body)

    def test_class_update_action_keys_the_non_combat_kit_on_stealth(self):
        actions = DRUID_ACTIONS.read_text()
        self.assertIn('strategiesRequired = { "dps feral/cat", "stealth" };\n'
                      '            strategiesToUpdate.emplace_back(BotState::BOT_STATE_COMBAT, "stealth dps feral pve", strategiesRequired);',
                      actions)
        self.assertIn('strategiesRequired = { "stealth" };\n'
                      '            strategiesToUpdate.emplace_back(BotState::BOT_STATE_NON_COMBAT, "stealth dps feral pve", strategiesRequired);',
                      actions)

    def test_prowling_out_of_combat_keeps_travel_and_grind(self):
        strategy = CAT_STRATEGY.read_text()
        multipliers = method_body(strategy, "void DpsFeralDruidStealthedStrategy::InitNonCombatMultipliers(")
        self.assertNotIn("push_back", multipliers)


if __name__ == "__main__":
    unittest.main()
