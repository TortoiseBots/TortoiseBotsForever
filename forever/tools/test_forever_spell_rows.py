#!/usr/bin/env python3
"""Strategy rows for spells ForeverCore does not have stay out of the Forever kit (no Forever class can learn them
on 70959), and the Forever rows stay in it (a row compiled out of the one build is dead on Forever).

    python3 forever/tools/test_forever_spell_rows.py
"""
import os
import re
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
ROWS = {
    'ai/playerbot/strategy/warrior/ArmsWarriorStrategy.cpp': ['master strike'],
    'ai/playerbot/strategy/warrior/FuryWarriorStrategy.cpp': ['master strike'],
    'ai/playerbot/strategy/mage/ArcaneMageStrategy.cpp': ['arcane rupture'],
    'ai/playerbot/strategy/mage/FrostMageStrategy.cpp': ['icicles'],
    'ai/playerbot/strategy/rogue/AssassinationRogueStrategy.cpp': ['envenom'],
    'ai/playerbot/strategy/rogue/SubtletyRogueStrategy.cpp': ['shadow of death', 'mark for death', 'smoke bomb'],
    'ai/playerbot/strategy/druid/TankFeralDruidStrategy.cpp': ['savage bite'],
    'ai/playerbot/strategy/paladin/ProtectionPaladinStrategy.cpp': ['hand of reckoning', 'hand of reckoning on attacker',
                                                                   'bulwark of the righteous'],
    'ai/playerbot/strategy/paladin/RetributionPaladinStrategy.cpp': ['crusader strike'],
    'ai/playerbot/strategy/paladin/TankPaladinStrategy.cpp': ['hand of reckoning'],
    'ai/playerbot/strategy/shaman/ElementalShamanStrategy.cpp': ['earthquake', 'elemental mastery'],
    'ai/playerbot/strategy/shaman/EnhancementShamanStrategy.cpp': ['lightning strike'],
    'ai/playerbot/strategy/shaman/TankShamanStrategy.cpp': ['lightning strike', 'totemic slam'],
    'ai/playerbot/strategy/shaman/RestorationShamanStrategy.cpp': ['ancestral swiftness'],
}

# Forever-only rows: actions whose row must exist in the Forever kit.
FOREVER_ROWS = {
    'ai/playerbot/strategy/mage/ArcaneMageStrategy.cpp': ['arcane blast', 'arcane wrath'],
    'ai/playerbot/strategy/mage/FrostMageStrategy.cpp': ['ice lance'],
    'ai/playerbot/strategy/warlock/DestructionWarlockStrategy.cpp': ['incinerate'],
    'ai/playerbot/strategy/warlock/AfflictionWarlockStrategy.cpp': ['wrack'],
    'ai/playerbot/strategy/druid/TankFeralDruidStrategy.cpp': ['primal bite', 'lacerate'],
    'ai/playerbot/strategy/druid/RestorationDruidStrategy.cpp': ['wild growth'],
    'ai/playerbot/strategy/shaman/RestorationShamanStrategy.cpp': ['riptide on party'],
    'ai/playerbot/strategy/paladin/ProtectionPaladinStrategy.cpp': ["templar's bulwark", 'hammer of the righteous',
                                                                   'swift judgement'],
    'ai/playerbot/strategy/paladin/HolyPaladinStrategy.cpp': ["light's vigil on tank", 'oath of light on tank'],
}

# Forever actives the class line teaches (no talent needed): trigger -> action.
FOREVER_TRIGGER_ROWS = {
    'ai/playerbot/strategy/mage/ArcaneMageStrategy.cpp': [('missile barrage', 'arcane missiles')],
    'ai/playerbot/strategy/rogue/AssassinationRogueStrategy.cpp': [('mutilate', 'mutilate'), ('death mark', 'death mark')],
    'ai/playerbot/strategy/rogue/CombatRogueStrategy.cpp': [('death mark', 'death mark')],
    'ai/playerbot/strategy/rogue/SubtletyRogueStrategy.cpp': [('death mark', 'death mark')],
    'ai/playerbot/strategy/priest/DisciplinePriestStrategy.cpp': [
        ('party member low health', 'penance on party'),
        ('prayer of mending', 'prayer of mending on tank'),
        ('tank needs renew', 'renew on tank'),
    ],
    'ai/playerbot/strategy/priest/HolyPriestStrategy.cpp': [
        ('prayer of mending', 'prayer of mending on tank'),
        ('tank needs renew', 'renew on tank'),
    ],
    # The Protection strike slot: the hammer outranks the Holy Strike fallback,
    # and Templar's Bulwark replaces the Turtle Bulwark on low health. The
    # fallback row keys its own trigger, which refuses while the hammer is known.
    'ai/playerbot/strategy/paladin/ProtectionPaladinStrategy.cpp': [
        ('hammer of the righteous', 'hammer of the righteous'),
        ('holy strike fallback', 'holy strike'),
        ('swift judgement', 'swift judgement'),
        ('low health', "templar's bulwark"),
    ],
    'ai/playerbot/strategy/paladin/HolyPaladinStrategy.cpp': [
        ("light's vigil on tank", "light's vigil on tank"),
        ('oath of light on tank', 'oath of light on tank'),
    ],
}

# The action contexts that must register the Forever-only actions, so a row can fire.
FOREVER_ACTIONS = {
    'ai/playerbot/strategy/druid/DruidAiObjectContext.cpp': ['primal bite', 'lacerate', 'wild growth'],
    'ai/playerbot/strategy/shaman/ShamanAiObjectContext.cpp': ['riptide', 'riptide on party'],
    'ai/playerbot/strategy/paladin/PaladinAiObjectContext.cpp': ["templar's bulwark", 'hammer of the righteous',
                                                                 'swift judgement', "light's vigil on tank",
                                                                 'oath of light on tank'],
}


def read(rel):
    with open(os.path.join(ROOT, rel), encoding='utf-8') as f:
        return f.read()


def has_row(text, trigger, action):
    """A TriggerNode for trigger whose NextAction array contains the action."""
    pattern = r'"%s"\s*,\s*NextAction::array\([^;]*?"%s"' % (re.escape(trigger), re.escape(action))
    return re.search(pattern, text, re.S) is not None


class ForeverSpellRowsTest(unittest.TestCase):
    def test_turtle_only_rows_are_absent(self):
        for rel, actions in ROWS.items():
            text = read(rel)
            for action in actions:
                self.assertNotIn('NextAction("%s"' % action, text,
                                 '%s: Turtle-only "%s" row must not be present' % (rel, action))

    def test_forever_rows_exist(self):
        for rel, actions in FOREVER_ROWS.items():
            text = read(rel)
            for action in actions:
                self.assertIn('NextAction("%s"' % action, text, '%s: no "%s" row' % (rel, action))

    def test_forever_actives_have_rows(self):
        for rel, rows in FOREVER_TRIGGER_ROWS.items():
            text = read(rel)
            for trigger, action in rows:
                self.assertTrue(has_row(text, trigger, action), '%s: no "%s" -> "%s" row' % (rel, trigger, action))

    def test_row_matcher_requires_the_pair(self):
        text = 'new TriggerNode("tank needs renew", NextAction::array(0, new NextAction("renew on party", 1), NULL))'
        self.assertFalse(has_row(text, 'tank needs renew', 'renew on tank'))

    def test_forever_rows_have_actions(self):
        for rel, actions in FOREVER_ACTIONS.items():
            text = read(rel)
            for action in actions:
                self.assertIn('creators["%s"]' % action, text, '%s: no action creator for "%s"' % (rel, action))

    def test_fire_nova_casts_the_forever_name(self):
        text = read('ai/playerbot/strategy/shaman/ShamanActions.h')
        self.assertIn('CastSpellAction(ai, "fire nova")', text)


def function(text, signature):
    start = text.index(signature)
    return text[start:text.index("\n}\n", start)]


class ForeverTriggerGatesTest(unittest.TestCase):
    """The new active rows keep their spell's own limits: cooldown, mana, the bot's own stack and its state."""

    def test_prayer_of_mending_waits_for_a_fight_out_of_combat(self):
        fn = function(read('ai/playerbot/strategy/priest/PriestTriggers.cpp'), 'bool PrayerOfMendingTrigger::IsActive()')
        self.assertIn('IsStateActive(BotState::BOT_STATE_NON_COMBAT)', fn)
        self.assertIn('tank->IsInCombat()', fn)
        self.assertIn('HealTopUpAllowedFor(ai, bot, tank)', fn)
        self.assertIn('ai->HasAura("drink", bot)', fn)

    def test_ice_lance_asks_the_cast_check_like_every_cooldown_row(self):
        header = read('ai/playerbot/strategy/mage/MageTriggers.h')
        body = header[header.index('class IceLanceTrigger'):]
        self.assertIn('public SpellCanBeCastedTrigger', body[:body.index('};')])
        fn = function(read('ai/playerbot/strategy/mage/MageTriggers.cpp'), 'bool IceLanceTrigger::IsActive()')
        self.assertLess(fn.index('SpellCanBeCastedTrigger::IsActive()'), fn.index('IsFrozen(target)'))

    def test_lacerate_reads_its_own_aura_and_a_signed_duration(self):
        fn = function(read('ai/playerbot/strategy/druid/DruidTriggers.cpp'), 'bool LacerateTrigger::IsActive()')
        self.assertIn('ai->GetAura(spellId, target, true)', fn)
        self.assertIn('int32 const duration', fn)
        self.assertIn('duration > 0 ? uint32(duration) : 0u', fn)


class ProtStrikeSlotTest(unittest.TestCase):
    """The Protection strike slot must reach the bot: the row has to be compiled in, and its
    trigger must be able to answer "offer the hammer" for a tank that stands in melee."""

    def test_no_source_uses_the_dead_core_guard(self):
        # TORTOISEBOTS_CORE_FOREVER is defined by no build any more (ForeverCore-only module):
        # a row behind `#if defined(...FOREVER)` is compiled out of every binary, and a row behind
        # `#if !defined(...)` puts a Turtle-only spell into the Forever rotation.
        offenders = []
        for base in ('ai', 'runtime', 'forever/src'):
            for root, _dirs, files in os.walk(os.path.join(ROOT, base)):
                for name in files:
                    if not name.endswith(('.cpp', '.h')):
                        continue
                    path = os.path.join(root, name)
                    with open(path, encoding='utf-8', errors='replace') as f:
                        if 'TORTOISEBOTS_CORE_FOREVER' in f.read():
                            offenders.append(os.path.relpath(path, ROOT))
        self.assertEqual([], offenders, 'TORTOISEBOTS_CORE_FOREVER is not defined by any build')

    def test_no_source_calls_the_turtle_reach_helper(self):
        # Unit::CanReachWithMeleeAutoAttack is the Turtle core's name; ForeverCore has
        # IsWithinMeleeRange, and the call sites were renamed. A leftover call does not compile.
        offenders = []
        for root, _dirs, files in os.walk(os.path.join(ROOT, 'ai')):
            for name in files:
                if not name.endswith(('.cpp', '.h')):
                    continue
                path = os.path.join(root, name)
                with open(path, encoding='utf-8', errors='replace') as f:
                    for number, line in enumerate(f, 1):
                        if 'CanReachWithMeleeAutoAttack' in line and not line.lstrip().startswith(('//', '*')):
                            offenders.append('%s:%d' % (os.path.relpath(path, ROOT), number))
        self.assertEqual([], offenders, 'use IsWithinMeleeRange on ForeverCore')

    def test_hammer_row_takes_the_readiness_gate(self):
        header = read('ai/playerbot/strategy/paladin/PaladinTriggers.h')
        body = header[header.index('class HammerOfTheRighteousTrigger'):]
        self.assertIn('public SpellNoCooldownTrigger', body[:body.index('};')],
                      'the hammer row must be offered on readiness, not on the full cast probe')
        fn = function(read('ai/playerbot/strategy/paladin/PaladinTriggers.cpp'),
                      'bool HammerOfTheRighteousTrigger::IsActive()')
        self.assertNotIn('SpellCanBeCastedTrigger::IsActive()', fn)
        self.assertIn('IsWithinMeleeRange(target)', fn)
        self.assertIn('OffersHammer(row)', fn)

    def test_strike_slot_fallback_stands_down_once_the_hammer_is_learned(self):
        # Holy Strike and Hammer of the Righteous share the client's cooldown
        # category, so a fallback cast at a moment the hammer row is dark (mana
        # under the floor, target out of reach) starts the cooldown the hammer
        # reads. Protection therefore keys the fallback on its own trigger and
        # the trigger refuses for the whole time the hammer is known.
        strategy = read('ai/playerbot/strategy/paladin/ProtectionPaladinStrategy.cpp')
        self.assertTrue(has_row(strategy, 'holy strike fallback', 'holy strike'))
        self.assertFalse(has_row(strategy, 'holy strike', 'holy strike'),
                         'a plain "holy strike" row would fire beside the hammer')

        header = read('ai/playerbot/strategy/paladin/PaladinTriggers.h')
        body = header[header.index('class HolyStrikeFallbackTrigger'):]
        self.assertIn('public SpellNoCooldownTrigger', body[:body.index('};')])
        self.assertIn('getName() override { return "holy strike fallback"; }',
                      body[:body.index('};')])

        fn = function(read('ai/playerbot/strategy/paladin/PaladinTriggers.cpp'),
                      'bool HolyStrikeFallbackTrigger::IsActive()')
        self.assertIn('ai->HasSpell("hammer of the righteous")', fn)
        self.assertIn('SpellNoCooldownTrigger::IsActive()', fn)
        self.assertIn('OffersHolyStrikeFallback(', fn)

        self.assertIn('creators["holy strike fallback"]',
                      read('ai/playerbot/strategy/paladin/PaladinAiObjectContext.cpp'))

    def test_prot_strike_policy_covers_the_live_case(self):
        # The pure rule the trigger asks: a tank in melee with mana above the floor gets the hammer,
        # and each missing part alone keeps the row dark.
        policy = read('runtime/policy/class/ProtStrikePolicy.h')
        for part in ('bool resolvable', 'bool inMelee', 'uint8_t manaPct', 'uint32_t manaFloor'):
            self.assertIn(part, policy)
        self.assertIn('return in.resolvable && in.inMelee && in.manaPct >= in.manaFloor;', policy)

    def test_prot_strike_policy_refuses_the_fallback_while_the_hammer_is_known(self):
        policy = read('runtime/policy/class/ProtStrikePolicy.h')
        fn = function(policy, 'inline bool OffersHolyStrikeFallback(')
        self.assertIn('!knowsHammer', fn)
        self.assertIn('resolvable', fn)


if __name__ == '__main__':
    unittest.main()
