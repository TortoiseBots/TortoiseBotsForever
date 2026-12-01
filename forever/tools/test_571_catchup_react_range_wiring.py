#!/usr/bin/env python3
"""Wiring pins for #571: the `out of react range` trigger the catch-up branch asks.

The attacker selection walks a following or wandering bot past a hostile six or more levels above it only while the
trigger says the bot is beyond react range from its master (ai/playerbot/strategy/values/AttackersValue.cpp). An
unregistered key answers false (values/EngineValues.cpp), so the bot kept stopping for the hard mob it passed. This
pins the four links that make it answer:

  * the slice generator lists the key, and the generated context builds OutOfReactRangeTrigger for it;
  * the full build's TriggerContext registers the same creator, so the registry check's (a) stays empty;
  * the trigger reads only `master target` and the `master target` distance, at sPlayerbotAIConfig.reactDistance;
  * the attacker selection still asks it under `follow`/`wander` in non-combat only, and the +6 gate still keeps a
    mob already fighting the bot.

Run: python3 -m unittest forever/tools/test_571_catchup_react_range_wiring.py
"""
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import slice_gen_context as gen  # noqa: E402
import slice_registry_check as chk  # noqa: E402

ROOT = chk.ROOT
KEY = "out of react range"
CREATOR = "[](PlayerbotAI* ai) { return new OutOfReactRangeTrigger(ai); }"


def read(rel):
    with open(os.path.join(ROOT, rel), "r", encoding="utf-8") as f:
        return f.read()


class Registration(unittest.TestCase):
    def test_generator_lists_the_trigger(self):
        self.assertIn(KEY, gen.KEYS["trigger"], "slice_gen_context.py does not register %r" % KEY)

    def test_generated_context_builds_the_trigger(self):
        entry = chk.slice_registry()["trigger"].get(KEY)
        self.assertIsNotNone(entry, "SliceAiObjectContext.cpp does not register %r" % KEY)
        self.assertEqual(CREATOR, entry["expr"])

    def test_full_build_registers_the_same_creator(self):
        entry = chk.full_registry()["trigger"].get(KEY)
        self.assertIsNotNone(entry, "TriggerContext.h does not register %r" % KEY)
        self.assertEqual(CREATOR, entry["expr"])

    def test_trigger_dependencies_are_registered(self):
        values = chk.slice_registry()["value"]
        for key in ("master target", "distance", "trigger active"):
            self.assertIn(key, values, "the slice does not register %r" % key)


class Trigger(unittest.TestCase):
    def test_react_range_distance_from_the_master(self):
        header = read("ai/playerbot/strategy/triggers/RangeTriggers.h")
        self.assertIn("class OutOfReactRangeTrigger : public FarFromMasterTrigger", header)
        self.assertRegex(header, r'OutOfReactRangeTrigger\(PlayerbotAI\* ai, std::string name = "%s", '
                                 r'float distance = sPlayerbotAIConfig\.reactDistance' % KEY)
        self.assertIn('AI_VALUE(Unit*, "master target")', header)
        self.assertIn('AI_VALUE2(float, "distance", "master target")', header)


class AttackerSelection(unittest.TestCase):
    def attackers_source(self):
        return read("ai/playerbot/strategy/values/AttackersValue.cpp")

    def test_follow_and_wander_ask_the_trigger(self):
        source = self.attackers_source()
        self.assertRegex(source, r'HasStrategy\("follow", BotState::BOT_STATE_NON_COMBAT\)')
        self.assertRegex(source, r'HasStrategy\("wander", BotState::BOT_STATE_NON_COMBAT\)')
        self.assertIn('AI_VALUE2(bool, "trigger active", "%s")' % KEY, source)

    def test_hard_hostile_gate_keeps_a_mob_that_fights_the_bot(self):
        source = self.attackers_source()
        self.assertIn("ai::ShouldIgnoreHardHostile(", source)
        self.assertIn("alreadyFightingBot", source)
        self.assertIn("BotState::BOT_STATE_NON_COMBAT", source)
        policy = read("ai/playerbot/SurvivePolicy.h")
        self.assertIn("return !alreadyFightingBot && targetLevel > botLevel + 5;", policy)


if __name__ == "__main__":
    unittest.main()
