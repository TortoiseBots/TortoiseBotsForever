#!/usr/bin/env python3
"""Wiring pins for the masterless group quest gate.

A free bot with no real master takes a group or dungeon quest only when
"can fight boss" answers true: four or more members, every member able to
fight an equal-level mob and following, and nobody leaving for a vendor. The
value class shipped compiled, but the slice never registered the key, so the
accept path read the inert stand-in (false) and every group quest was turned
down. The pins:

  * the key stays in slice_gen_context.py's quest values, and the generated
    SliceAiObjectContext.cpp registers it with the full build's creator;
  * both fight readings share the pure GroupCanFight rule (`can fight elite`
    needs a group, `can fight boss` four members), and
    tools/test_group_quest_policy.cpp is compiled and run as its truth table;
  * the accept gate still passes the answer to QuestAcceptSoloCapable, and the
    travel snapshot still carries the name in its bool table;
  * no slice source's missing-value report (b) names it any more.

Run: python3 -m unittest forever/tools/test_group_quest_wiring.py
"""
import os
import re
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import slice_registry_check as chk  # noqa: E402
import slice_gen_context as gen  # noqa: E402

ROOT = chk.ROOT
CONTEXT = "forever/src/slice/SliceAiObjectContext.cpp"
VALUES_H = "ai/playerbot/strategy/values/MaintenanceValues.h"
POLICY = "ai/playerbot/policy/group/GroupFightReadinessPolicy.h"
ACCEPT = "ai/playerbot/strategy/actions/AcceptQuestAction.cpp"
TRAVEL_H = "ai/playerbot/TravelMgr.h"
POLICY_TEST = os.path.join(ROOT, "tools", "test_group_quest_policy.cpp")


def read(rel):
    with open(os.path.join(ROOT, rel), encoding="utf-8") as f:
        return f.read()


def class_block(text, name):
    start = text.index("class %s" % name)
    return text[start:text.index("};", start)]


class Registered(unittest.TestCase):
    def test_the_quest_values_carry_the_key(self):
        self.assertIn("can fight boss", gen.KEYS["value"])

    def test_the_generated_context_registers_the_full_builds_creator(self):
        registered = chk.slice_registry()["value"]
        full = chk.full_registry()["value"]
        self.assertIn("can fight boss", registered)
        self.assertEqual(registered["can fight boss"]["expr"], full["can fight boss"]["expr"])
        self.assertIn('creators["can fight boss"] = [](PlayerbotAI* ai) { return new CanFightBossValue(ai); };',
                      read(CONTEXT))

    def test_no_slice_read_of_it_falls_to_the_stand_in(self):
        # AcceptQuestAction and TravelMgr still reference the name; the registry answers it, so the missing-value
        # report no longer lists it and no read reaches the inert stand-in.
        self.assertIn(("value", "can fight boss"), chk.referenced())
        self.assertIn("can fight boss", chk.slice_registry()["value"])
        self.assertNotIn("can fight boss", chk.warrior_keys()["value"])


class PartyRule(unittest.TestCase):
    def test_both_fight_values_share_the_group_rule(self):
        self.assertIn("bool GroupCanFight(", read(POLICY))
        values = read(VALUES_H)
        for cls, min_members in (("CanFightEliteValue", "1"), ("CanFightBossValue", "4")):
            with self.subTest(value=cls):
                self.assertIn("GroupCanFight(group->GetMembersCount(), %s," % min_members, class_block(values, cls))

    def test_the_accept_gate_still_asks_the_question(self):
        accept = read(ACCEPT)
        self.assertIn('AI_VALUE(bool, "can fight boss")', accept)
        self.assertIn("QuestAcceptSoloCapable", accept)

    def test_the_truth_table_builds_and_passes(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = os.path.join(tmp, "test_group_quest_policy")
            built = subprocess.run(["g++", "-std=c++17", "-O1", "-Wall", "-Wextra",
                                    POLICY_TEST, "-o", exe], capture_output=True, text=True)
            self.assertEqual(built.returncode, 0, built.stderr)
            ran = subprocess.run([exe], capture_output=True, text=True)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
            self.assertIn("All masterless group quest acceptance tests passed.", ran.stdout)


class TravelSnapshot(unittest.TestCase):
    def test_the_bool_table_still_carries_the_name(self):
        # PlayerTravelInfo copies every name in this table from the bot's context, so the key has to be there or the
        # travel quest rows read the same inert false.
        table = re.search(r"boolValues =\s*\{(.*?)\};", read(TRAVEL_H), re.S)
        self.assertIsNotNone(table, "no boolValues table in TravelMgr.h")
        self.assertIn('{"can fight boss", false}', table.group(1))


if __name__ == "__main__":
    unittest.main()
