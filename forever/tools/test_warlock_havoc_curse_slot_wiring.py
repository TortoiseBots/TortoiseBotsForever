#!/usr/bin/env python3
"""The Agony spread leaves this warlock's Bane of Havoc in place (one curse slot per target).

Bane of Havoc is a curse, and a second curse replaces it, so on Forever the spread's "already cursed"
tests must count the bot's own Bane as a curse: the trigger that starts the spread, and the target pick
the Agony cast uses. The Turtle build does not carry aura 1225228, so both checks sit behind the
Forever guard. The id is the one the committed client-name proof carries for the action.

    python3 forever/tools/test_warlock_havoc_curse_slot_wiring.py
"""
import csv
import io
import os
import re
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
TRIGGERS = 'ai/playerbot/strategy/warlock/WarlockTriggers.cpp'
VALUES = 'ai/playerbot/strategy/values/AttackerWithoutAuraTargetValue.cpp'
POLICY = 'ai/playerbot/policy/class/WarlockHavocPolicy.h'
PROOF = 'forever/data/waterys/forever-rotation-spells.csv'


def read(rel):
    with open(os.path.join(ROOT, rel), encoding='utf-8') as f:
        return f.read()


def function(text, signature):
    start = text.index(signature)
    return text[start:text.index("\n}\n", start)]


class HavocCurseSlotWiring(unittest.TestCase):
    def test_the_spread_counts_our_havoc_as_a_curse(self):
        fn = function(read(TRIGGERS), 'bool SpreadCurseOnAttacker(PlayerbotAI* ai, Unit* attacker)')
        # Own aura: another warlock's Bane does not occupy this bot's slot.
        self.assertIn('HasAura(HAVOC_AURA_ID, attacker, true)', fn)
        # The trigger that starts the Agony spread asks that helper.
        body = function(read(TRIGGERS), 'bool NoCurseOnAttackerTrigger::IsActive()')
        self.assertIn('SpreadCurseOnAttacker(ai, attacker)', body)
        self.assertNotIn('HAVOC_AURA_ID', body,
                         'the id check belongs in the shared helper, not inline')

    def test_the_agony_spread_pick_leaves_a_havoc_mob_alone(self):
        fn = function(read(VALUES), 'Unit* AttackerWithoutAuraTargetValue::Calculate()')
        self.assertIn('HAVOC_AURA_ID', fn)
        self.assertIn('"curse of agony"', fn,
                      'only the Agony spread shares the Bane of Havoc slot')

    def test_the_aura_id_is_the_proven_one(self):
        match = re.search(r'HAVOC_AURA_ID\s*=\s*(\d+)', read(POLICY))
        self.assertIsNotNone(match, 'the policy header no longer names the aura id')
        rows = {row['action']: row for row in csv.DictReader(io.StringIO(read(PROOF)))}
        self.assertIn('bane of havoc', rows)
        self.assertEqual(match.group(1), rows['bane of havoc']['spell_id'],
                         'the aura id must be the one the client-name proof carries')


if __name__ == '__main__':
    unittest.main()
