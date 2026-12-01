"""Feral cat prowl opener wiring.

The cat prowls out of combat, before the pull, and opens with Pounce or Ravage once the prowl behind approach reaches
the target's rear. The rows have to be armed at kit build time, not derived later by the class update action: that
action runs off the 5 s `in pve` trigger, and the combat engine is entered by the attack itself (`AttackAction` ->
`OnCombatStarted`), so a cat could reach the mob with no Prowl row at all or already in combat.

These pins cover the mechanism end to end: the cat and combat kits carry the opener, the bear kit does not, the stealth
strategy prowls out of combat, the prowl row shifts to cat form first, the attack order holds its first swing, the
approach circles behind, and the non-combat kit applies no movement whitelist.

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
        self.prowl_kit = method_body(factory, "void ApplyDruidCatProwlKit(")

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
        self.assertIn("ApplyDruidCatProwlKit(player, facade, nonCombatEngine);", self.non_combat)
        self.assertRegex(self.prowl_kit,
                         r'addStrategies\("stealth", "stealth dps feral pve", NULL\);')

    def test_free_cat_non_combat_kit_arms_the_prowl_row(self):
        # A free bot takes the pure policy kit: its non-combat spec strategy is the class's healer placeholder, so
        # the same helper arms the prowl kit for it.
        self.assertEqual(2, self.non_combat.count("ApplyDruidCatProwlKit(player, facade, nonCombatEngine);"))
        self.assertIn('player->GetClass() != CLASS_DRUID', self.prowl_kit)
        self.assertRegex(self.prowl_kit,
                         r'KitSpecTab\(player, facade\) != 1 \|\| '
                         r'EffectiveRole\(player, facade\) == static_cast<uint8>\(BOT_ROLE_TANK\)\)\s*\n'
                         r'\s*return;')

    def test_bear_non_combat_kit_does_not_arm_stealth(self):
        self.assertTrue(self.cat_non_combat_kit, "the druid's non-combat kit is gone from SliceAiFactory.cpp")
        self.assertNotIn('"stealth"', self.cat_non_combat_kit)

    def test_stealth_kit_prowls_out_of_combat(self):
        strategy = CAT_STRATEGY.read_text()
        rows = method_body(strategy, "void DpsFeralDruidStealthStrategy::InitNonCombatTriggers(")
        self.assertRegex(rows, r'"stealth",\s*NextAction::array\(0, new NextAction\("stealth"')

    def test_opener_rows_name_the_rear_and_the_front_opener(self):
        strategy = CAT_STRATEGY.read_text()
        rows = method_body(strategy, "void DpsFeralDruidStealthStrategy::InitCombatTriggers(")
        for trigger, action in (("stealth", "stealth"), ("behind target", "ravage"),
                                ("not behind target", "pounce"), ("kick", "pounce"), ("unstealth", "unstealth")):
            self.assertRegex(rows, r'"' + re.escape(trigger) + r'",\s*NextAction::array\(0, new NextAction\("'
                             + re.escape(action) + r'"')
        context = DRUID_CONTEXT.read_text()
        self.assertIn('creators["stealth"] = [](PlayerbotAI* ai) { return new CastProwlAction(ai); };', context)
        self.assertIn('creators["pounce"] = [](PlayerbotAI* ai) { return new CastPounceAction(ai); };', context)
        self.assertIn('creators["ravage"] = [](PlayerbotAI* ai) { return new CastRavageAction(ai); };', context)

    def test_front_position_opener_reaches_pounce_before_claw(self):
        # Ravage and Shred both need the target's rear, so a front-position cat only opens if the chain from the
        # chosen opener reaches Pounce first: ravage -> shred -> claw called Ravage impossible and fell through to
        # Claw, skipping the one opener a front-position cat can still land.
        strategy = CAT_STRATEGY.read_text()
        factory = strategy[strategy.index("class DpsFeralDruidStealthStrategyActionNodeFactory"):
                           strategy.index("DpsFeralDruidStealthStrategy::DpsFeralDruidStealthStrategy(")]
        chain = dict(re.findall(r'ACTION_NODE_A\(\w+,\s*"([^"]+)",\s*"([^"]+)"\)', factory))
        front = []
        node = "ravage"  # the front-of-mob row's action, and every fallback after it
        while node and node not in front:
            front.append(node)
            node = chain.get(node)
        self.assertIn("pounce", front, "a cat facing its mob never reaches Pounce: " + " -> ".join(front))
        if "claw" in front:
            self.assertLess(front.index("pounce"), front.index("claw"),
                            "Pounce must be tried before Claw: " + " -> ".join(front))
        self.assertNotIn("shred", front[:front.index("pounce")],
                         "Shred needs the rear too; it cannot sit between Ravage and Pounce: " + " -> ".join(front))

    def test_prowled_cat_walks_to_the_targets_back(self):
        # Every cat opener is behind-only on this core (SpellMgr marks Shred,
        # Ravage and Pounce with SPELL_ATTR0_CU_REQ_CASTER_BEHIND_TARGET), and a
        # mob turns with its victim. The approach itself must circle behind,
        # outranking "reach melee", or the cat reaches the mob's face and no
        # opener can cast.
        strategy = CAT_STRATEGY.read_text()
        rows = method_body(strategy, "void DpsFeralDruidStealthStrategy::InitCombatTriggers(")
        self.assertRegex(rows, r'"not behind target",\s*NextAction::array\(0, new NextAction\("prowl behind",'
                               r'\s*ACTION_MOVE \+ 1\)')
        whitelist = method_body(strategy, "class DpsFeralDruidStealthedStrategyMultiplier")
        self.assertIn('actionName == "prowl behind"', whitelist)
        self.assertIn('creators["prowl behind"] = [](PlayerbotAI* ai) { return new ProwlBehindAction(ai); };',
                      DRUID_CONTEXT.read_text())
        # The action itself must steer by the policy (orbit, then walk in), not
        # straight at the mob.
        actions = DRUID_ACTIONS.read_text()
        prowl = actions[actions.index("class ProwlBehindAction"):actions.index("class CheckStealthAction")]
        self.assertIn("ProwlApproachStep(", prowl)
        self.assertIn("ProwlTargetInRange(", prowl)
        self.assertIn("HasInArc(", actions[actions.index("MakeProwlApproachFacts"):actions.index("class ProwlBehindAction")])

    def test_prowl_row_shifts_to_cat_form_first(self):
        # A free cat is in caster form out of combat. The action node must carry cat form as its prerequisite so the
        # engine shifts and then prowls; a cat-form gate inside isUseful hides that prerequisite, and a free cat out
        # of combat (caster form) never prowls at all.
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
        self.assertIn("ShouldProwl(", stealth)
        # A commanded pull only sets "attack target" until the fight starts; without it the prowl row never fired on
        # an ordered cat (the trace showed no "prowl" candidate before contact).
        self.assertIn('"attack target"', triggers)

    def test_unstealth_keeps_the_prowl_while_closing(self):
        triggers = (ROOT / "ai/playerbot/strategy/druid/DruidTriggers.h").read_text()
        unstealth = triggers[triggers.index("class DruidUnstealthTrigger"):triggers.index("class StealthTrigger")]
        # The prowl has to survive the walk to the mob: cancelling it on the first step drops the approach for a
        # masterless cat outright, and for a commanded one once the master falls 10 yd behind.
        self.assertIn("CatProwlTarget(ai)", unstealth)
        self.assertIn("ProwlTargetInRange(", unstealth)

    def test_attack_order_holds_the_swing_while_the_prowl_is_pending(self):
        attack = (ROOT / "ai/playerbot/strategy/actions/AttackAction.cpp").read_text()
        self.assertIn('playerbot/policy/combat/StealthOpenerPolicy.h', attack)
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
