#!/usr/bin/env python3
"""The round-2 melee rows gate on the state they need before probing a cast.

Victory Rush's window aura (402975) is set by a killing blow, not by the bot's
spells: a warrior without it can never cast the spell, so the trigger reads the
aura first instead of asking the server for a cast result every tick. Sniper
Shot is a 4.5 s cast on its own 15 s cooldown and Aimed Shot has no cooldown on
this data, so the two rows must not share a priority: the earlier half of the
tie would always keep the tick. And Sniper Shot must leave range to the action's
"reach spell" prerequisite, as the base spell gate does for every other row.

    python3 forever/tools/test_forever_row_gates.py
"""
import os
import re
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
WARRIOR_TRIGGERS = 'ai/playerbot/strategy/warrior/WarriorTriggers.cpp'
HUNTER_TRIGGERS = 'ai/playerbot/strategy/hunter/HunterTriggers.cpp'
HUNTER_STRATEGY = 'ai/playerbot/strategy/hunter/HunterStrategy.cpp'
MARKSMANSHIP = 'ai/playerbot/strategy/hunter/MarksmanshipHunterStrategy.cpp'


def read(rel):
    with open(os.path.join(ROOT, rel), encoding='utf-8') as f:
        return f.read()


def function(text, signature):
    start = text.index(signature)
    return text[start:text.index("\n}\n", start)]


def relevance(text, action):
    match = re.search(r'new NextAction\("%s", ACTION_NORMAL \+ ([\d.]+)\)' % re.escape(action), text)
    if not match:
        raise AssertionError('no ACTION_NORMAL row for %r' % action)
    return float(match.group(1))


class ForeverRowGates(unittest.TestCase):
    def test_victory_rush_reads_the_window_before_the_cast_probe(self):
        body = function(read(WARRIOR_TRIGGERS), 'bool VictoryRushTrigger::IsActive()')
        self.assertIn('HasAura(VICTORY_RUSH_WINDOW, bot)', body)
        self.assertIn('SpellCanBeCastedTrigger::IsActive()', body)
        self.assertLess(body.index('HasAura(VICTORY_RUSH_WINDOW, bot)'),
                        body.index('SpellCanBeCastedTrigger::IsActive()'),
                        'the window aura is a cheap state read; the cast probe must come after it')

    def test_sniper_shot_outranks_aimed_shot(self):
        sniper = relevance(read(MARKSMANSHIP), 'sniper shot')
        aimed = relevance(read(HUNTER_STRATEGY), 'aimed shot')
        self.assertGreater(sniper, aimed,
                           'Aimed Shot has no cooldown on this data, so a shared priority loses the tie')

    def test_unknown_spells_are_inert(self):
        # The base gate asks the bot's own spellbook first, so a bot that never
        # learned the spell (these three are not all trainer-taught) reads as
        # inactive instead of queueing a doomed cast every tick.
        for rel, signature in ((WARRIOR_TRIGGERS, 'bool VictoryRushTrigger::IsActive()'),
                               (HUNTER_TRIGGERS, 'bool SniperShotTrigger::IsActive()'),
                               (HUNTER_TRIGGERS, 'bool StriderKickTrigger::IsActive()')):
            body = function(read(rel), signature)
            self.assertIn('SpellCanBeCastedTrigger::IsActive()', body, signature)

    def test_sniper_shot_leaves_range_to_the_reach_step(self):
        body = function(read(HUNTER_TRIGGERS), 'bool SniperShotTrigger::IsActive()')
        self.assertNotIn('CanCastSpell("sniper shot"', body,
                         'the base gate ignores range so "reach spell" can walk the bot in')


if __name__ == '__main__':
    unittest.main()
