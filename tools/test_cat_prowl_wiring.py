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

    def test_prowl_row_shifts_to_cat_form_first(self):
        # A free cat is in caster form out of combat. The action node must carry cat form as its prerequisite so the
        # engine shifts and then prowls; a cat-form gate inside isUseful hid that prerequisite (live round 4a: the
        # free cat fought in caster form and shifted only once in combat).
        strategy = (ROOT / "ai/playerbot/strategy/druid/DruidStrategy.cpp").read_text()
        self.assertIn('creators["stealth"] = &stealth;', strategy)
        self.assertRegex(strategy, r'ACTION_NODE_P\(stealth, "stealth", "cat form"\);')

    def test_prowl_action_casts_and_stops_the_swing(self):
        actions = DRUID_ACTIONS.read_text()
        body = actions[actions.index("class CastProwlAction"):actions.index("class DruidUnstealthAction")]
        # No cat-form or travel gate: the prerequisite shifts, and a cat closing on a target prowls even while moving.
        self.assertNotIn('HasAura("cat form"', body)
        self.assertNotIn('travel target traveling', body)
        # A failed cast must not end the tick (cat form's GCD), and a successful prowl must disarm an auto-attack the
        # order already armed, or the first swing breaks the stealth before Pounce/Ravage.
        self.assertIn("CastBuffSpellAction::Execute(event)", body)
        self.assertIn("bot->AttackStop();", body)

    def test_stealth_trigger_uses_the_policy_and_the_ordered_target(self):
        triggers = (ROOT / "ai/playerbot/strategy/druid/DruidTriggers.h").read_text()
        stealth = triggers[triggers.index("class StealthTrigger"):triggers.index("class PowershiftTrigger")]
        self.assertIn("CatProwlTarget(ai)", stealth)
        self.assertIn("ProwlTargetInRange(", stealth)
        # A commanded pull only sets "attack target" until the fight starts; without it the prowl row never fired on
        # an ordered cat (the trace showed no "prowl" candidate before contact).
        self.assertIn('"attack target"', triggers)

    def test_unstealth_keeps_the_prowl_while_closing(self):
        triggers = (ROOT / "ai/playerbot/strategy/druid/DruidTriggers.h").read_text()
        unstealth = triggers[triggers.index("class DruidUnstealthTrigger"):triggers.index("class StealthTrigger")]
        # Moving used to cancel the prowl on the first step: a masterless cat outright, a commanded one once the
        # master was 10 yd behind. It must stay while a fight target is still inside Prowl's range.
        self.assertIn("CatProwlTarget(ai)", unstealth)
        self.assertIn("ProwlTargetInRange(", unstealth)

    def test_attack_order_holds_the_swing_while_the_prowl_is_pending(self):
        attack = (ROOT / "ai/playerbot/strategy/actions/AttackAction.cpp").read_text()
        self.assertIn('playerbot/policy/class/CatStealthOpenerPolicy.h', attack)
        self.assertIn("HoldsSwingForStealth(openerFacts)", attack)
        self.assertIn("!stealthOpenerPending", attack)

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
