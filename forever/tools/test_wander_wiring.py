#!/usr/bin/env python3
"""Wiring pins for the `wander` strategy and its two radius keys (TBF #570).

The wander strategy is only as good as its registry: a key dropped from the generated slice context is refused by
`.bot strategy +wander`, and a trigger that stops reading `wandermin`/`wandermax` makes both config keys tune nothing.
The pins:

  * the strategy and its far/medium/near triggers stay in slice_gen_context.py and the generated
    SliceAiObjectContext.cpp registers them with the full build's own creator;
  * the movement context stays a sibling group holding both `follow` and `wander`, so adding one drops the other;
  * WanderStrategy.cpp keeps the three rows on the existing actions;
  * the triggers read `can free move` at both radii through the pure band policy;
  * the radii map to AiPlayerbot.WanderMinDistance/WanderMaxDistance with TB's defaults and ship in the config;
  * a battleground strips wander from a bot without a real player master.

Run: python3 -m unittest forever/tools/test_wander_wiring.py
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
CTX = "forever/src/slice/SliceAiObjectContext.cpp"
STRATEGY = "ai/playerbot/strategy/generic/WanderStrategy.cpp"
TRIGGERS = "ai/playerbot/strategy/triggers/RangeTriggers.h"
BAND = "ai/playerbot/WanderBandPolicy.h"
AI = "ai/playerbot/PlayerbotAI.cpp"
CONFIG = "ai/playerbot/PlayerbotAIConfig.cpp"
FACTORY = "forever/src/slice/SliceAiFactory.cpp"
CONF = "forever/conf/aiplayerbot.conf.dist"
CONFIG_DOC = "docs/server/config-keys.md"
POPULATION_DOC = "docs/server/settings/world-population.md"

KEYS = [
    ("strategy", "wander"),
    ("trigger", "wander far"),
    ("trigger", "wander medium"),
    ("trigger", "wander near"),
]


def read(relative):
    with open(os.path.join(ROOT, relative), encoding="utf-8") as f:
        return f.read()


class Generator(unittest.TestCase):
    def test_the_wander_keys_are_in_the_generator(self):
        for kind, key in KEYS:
            self.assertIn(key, gen.KEYS[kind], "%s '%s' is not in slice_gen_context.py" % (kind, key))


class Registered(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.full = chk.full_registry()
        cls.registered = chk.slice_registry()

    def test_the_generated_context_registers_them_with_the_full_build_creator(self):
        for kind, key in KEYS:
            self.assertIn(key, self.registered[kind], "%s '%s' is not in SliceAiObjectContext.cpp" % (kind, key))
            self.assertEqual(self.registered[kind][key]["expr"], self.full[kind][key]["expr"], key)

    def test_the_movement_context_is_a_sibling_group_of_follow_and_wander(self):
        block = re.search(r"class SliceMovementStrategyContext[\s\S]*?\n    \};", read(CTX))
        self.assertIsNotNone(block, "the movement strategy context is gone")
        self.assertIn("NamedObjectContext<Strategy>(false, true)", block.group(0),
                      "the movement context no longer makes its strategies siblings")
        for key in ('creators["follow"]', 'creators["wander"]'):
            self.assertIn(key, block.group(0))

    def test_the_generated_context_is_up_to_date(self):
        proc = subprocess.run([sys.executable, os.path.join(HERE, "slice_gen_context.py"), "--check"],
                              capture_output=True, text=True, timeout=120)
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)


class Rows(unittest.TestCase):
    def test_the_three_rows_use_the_existing_actions(self):
        rows = read(STRATEGY)
        self.assertRegex(rows, r'"wander far",\s*\n\s*NextAction::array\(0, new NextAction\("check mount state", ACTION_HIGH\), '
                               r'new NextAction\("follow", ACTION_HIGH\)')
        self.assertRegex(rows, r'"wander medium",\s*\n\s*NextAction::array\(0, new NextAction\("check mount state", 0\.1f\), '
                               r'new NextAction\("follow", 0\.1f\)')
        self.assertRegex(rows, r'"wander near",\s*\n\s*NextAction::array\(0, new NextAction\("stop follow", ACTION_IDLE\)')


class Triggers(unittest.TestCase):
    def test_every_band_trigger_reads_both_radii_through_the_policy(self):
        triggers = read(TRIGGERS)
        triggers = triggers[triggers.index("class WanderBandTrigger"):]
        self.assertIn("WanderBandFromFreeMove(AI_VALUE2(bool, \"can free move\", \"wandermin\")", triggers)
        self.assertIn("AI_VALUE2(bool, \"can free move\", \"wandermax\")", triggers)
        for band in ("WanderBand::Far", "WanderBand::Medium", "WanderBand::Near"):
            self.assertIn(band, triggers)
        self.assertIn("class WanderNearTrigger : public StopFollowTrigger", triggers)

    def test_the_policy_bands_are_ordered_far_medium_near(self):
        policy = read(BAND)
        self.assertRegex(policy, r"enum class WanderBand\s*\{\s*Near,\s*Medium,\s*Far\s*\}")
        self.assertIn("if (!canReachFar)", policy)


class Radii(unittest.TestCase):
    def test_the_two_radii_map_to_the_config_keys(self):
        ai = read(AI)
        self.assertRegex(ai, r'type == "wandermin"\) return sPlayerbotAIConfig\.wanderMinDistance;')
        self.assertRegex(ai, r'type == "wandermax"\) return sPlayerbotAIConfig\.wanderMaxDistance;')

    def test_the_code_defaults_are_tbs_five_and_fifty(self):
        config = read(CONFIG)
        self.assertIn('GetFloatDefault("AiPlayerbot.WanderMinDistance", 5.0f)', config)
        self.assertIn('GetFloatDefault("AiPlayerbot.WanderMaxDistance", 50.0f)', config)

    def test_the_shipped_config_carries_the_same_values(self):
        conf = read(CONF)
        for key, value in (("AiPlayerbot.WanderMinDistance", "5.0"), ("AiPlayerbot.WanderMaxDistance", "50.0")):
            self.assertRegex(conf, r"(?m)^%s = %s$" % (re.escape(key), re.escape(value)))

    def test_the_config_reference_marks_the_radii_wired(self):
        doc = read(CONFIG_DOC)
        for key, value in (("WanderMinDistance", "5.0"), ("WanderMaxDistance", "50.0")):
            row = re.search(r"(?m)^\| `AiPlayerbot\.%s` \| `%s` \| float \| (\w+) \|" % (key, re.escape(value)), doc)
            self.assertIsNotNone(row, "no config-reference row for AiPlayerbot.%s" % key)
            self.assertEqual(row.group(1), "yes", "AiPlayerbot.%s is still marked not wired" % key)

    def test_the_player_override_is_documented(self):
        doc = read(POPULATION_DOC)
        self.assertIn("`.bot strategy +wander`", doc)
        self.assertIn("`.bot strategy +follow`", doc)


class Factory(unittest.TestCase):
    def test_the_kit_picks_wander_through_the_follow_policy(self):
        factory = read(FACTORY)
        self.assertIn("ai::DefaultFollowIsWander(", factory)

    def test_a_battleground_strips_wander_from_a_bot_without_a_real_player_master(self):
        factory = read(FACTORY)
        kit = re.search(r"void ApplyBattlegroundNonCombatKit[\s\S]*?\n\}", factory)
        self.assertIsNotNone(kit)
        self.assertIn('removeStrategy("wander")', kit.group(0))


if __name__ == "__main__":
    unittest.main()
