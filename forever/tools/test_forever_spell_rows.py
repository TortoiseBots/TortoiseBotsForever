#!/usr/bin/env python3
"""Strategy rows for Turtle-only spells stay out of the Forever build (no Forever class can learn them on 70959),
the Forever rows stay in it (a row hidden behind the Turtle-only guard is dead on Forever), and every Forever row's
action has a line in the committed client-name proof (forever-rotation-spells.csv).

    python3 forever/tools/test_forever_spell_rows.py
"""
import csv
import io
import os
import re
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
GUARD = '#if !defined(TORTOISEBOTS_CORE_FOREVER) || !TORTOISEBOTS_CORE_FOREVER'
FOREVER_GUARD = '#if defined(TORTOISEBOTS_CORE_FOREVER) && TORTOISEBOTS_CORE_FOREVER'
ROWS = {
    'ai/playerbot/strategy/warrior/ArmsWarriorStrategy.cpp': ['master strike'],
    'ai/playerbot/strategy/warrior/FuryWarriorStrategy.cpp': ['master strike'],
    'ai/playerbot/strategy/mage/ArcaneMageStrategy.cpp': ['arcane rupture'],
    'ai/playerbot/strategy/mage/FireMageStrategy.cpp': ['hot streak'],
    'ai/playerbot/strategy/mage/FrostMageStrategy.cpp': ['icicles'],
    'ai/playerbot/strategy/rogue/AssassinationRogueStrategy.cpp': ['envenom'],
    'ai/playerbot/strategy/rogue/SubtletyRogueStrategy.cpp': ['shadow of death', 'mark for death', 'smoke bomb'],
    'ai/playerbot/strategy/druid/TankFeralDruidStrategy.cpp': ['savage bite'],
    'ai/playerbot/strategy/paladin/ProtectionPaladinStrategy.cpp': ['hand of reckoning', 'hand of reckoning on attacker'],
    'ai/playerbot/strategy/paladin/TankPaladinStrategy.cpp': ['hand of reckoning'],
    'ai/playerbot/strategy/warlock/AfflictionWarlockStrategy.cpp': ['dark pact', 'dark harvest'],
    'ai/playerbot/strategy/warlock/DemonologyWarlockStrategy.cpp': ['power overwhelming'],
    'ai/playerbot/strategy/druid/RestorationDruidStrategy.cpp': ['tree form'],
    'ai/playerbot/strategy/hunter/HunterStrategy.cpp': ['aspect of the viper'],
}

# Forever-only rows (a Turtle bot simply does not know the spell): actions whose rows must exist and stay unguarded.
FOREVER_ROWS = {
    'ai/playerbot/strategy/mage/ArcaneMageStrategy.cpp': ['arcane blast', 'arcane wrath', 'arcane barrage'],
    'ai/playerbot/strategy/mage/FrostMageStrategy.cpp': ['ice lance'],
    'ai/playerbot/strategy/warlock/DestructionWarlockStrategy.cpp': ['incinerate', 'bane of havoc'],
    'ai/playerbot/strategy/warlock/AfflictionWarlockStrategy.cpp': ['wrack'],
    'ai/playerbot/strategy/druid/TankFeralDruidStrategy.cpp': ['primal bite', 'lacerate'],
    'ai/playerbot/strategy/druid/RestorationDruidStrategy.cpp': ['wild growth'],
    'ai/playerbot/strategy/druid/DpsFeralDruidStrategy.cpp': ['shifting power'],
    'ai/playerbot/strategy/shaman/RestorationShamanStrategy.cpp': ['riptide on party'],
    'ai/playerbot/strategy/warrior/ArmsWarriorStrategy.cpp': ['victory rush'],
    'ai/playerbot/strategy/warrior/FuryWarriorStrategy.cpp': ['victory rush'],
    'ai/playerbot/strategy/warrior/ProtectionWarriorStrategy.cpp': ['victory rush'],
    'ai/playerbot/strategy/hunter/BeastMasteryHunterStrategy.cpp': ['summon hawk'],
    'ai/playerbot/strategy/hunter/MarksmanshipHunterStrategy.cpp': ['sniper shot'],
    'ai/playerbot/strategy/hunter/SurvivalHunterStrategy.cpp': ['strider kick'],
}

# Forever actives the class line teaches (no talent needed): trigger -> action.
FOREVER_TRIGGER_ROWS = {
    'ai/playerbot/strategy/mage/ArcaneMageStrategy.cpp': [('missile barrage', 'arcane missiles'), ('heating up', 'pyroblast')],
    'ai/playerbot/strategy/mage/FireMageStrategy.cpp': [('heating up', 'pyroblast')],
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
}

# The action contexts that must register the Forever-only actions, so a row can fire.
FOREVER_ACTIONS = {
    'ai/playerbot/strategy/druid/DruidAiObjectContext.cpp': ['primal bite', 'lacerate', 'wild growth', 'shifting power'],
    'ai/playerbot/strategy/shaman/ShamanAiObjectContext.cpp': ['riptide', 'riptide on party'],
    'ai/playerbot/strategy/mage/MageAiObjectContext.cpp': ['arcane barrage'],
    'ai/playerbot/strategy/warlock/WarlockAiObjectContext.cpp': ['bane of havoc'],
    'ai/playerbot/strategy/warrior/WarriorAiObjectContext.cpp': ['victory rush'],
    'ai/playerbot/strategy/hunter/HunterAiObjectContext.cpp': ['summon hawk', 'sniper shot', 'strider kick'],
}

# Rows this issue adds: they must sit inside the Forever-only guard, so the Turtle build's rotation is unchanged.
FOREVER_ONLY_TRIGGERS = {
    'ai/playerbot/strategy/mage/FireMageStrategy.cpp': ['heating up'],
    'ai/playerbot/strategy/mage/ArcaneMageStrategy.cpp': ['arcane barrage', 'heating up'],
    'ai/playerbot/strategy/warlock/DestructionWarlockStrategy.cpp': ['bane of havoc'],
    'ai/playerbot/strategy/warrior/ArmsWarriorStrategy.cpp': ['victory rush'],
    'ai/playerbot/strategy/warrior/FuryWarriorStrategy.cpp': ['victory rush'],
    'ai/playerbot/strategy/warrior/ProtectionWarriorStrategy.cpp': ['victory rush'],
    'ai/playerbot/strategy/hunter/BeastMasteryHunterStrategy.cpp': ['summon hawk'],
    'ai/playerbot/strategy/hunter/MarksmanshipHunterStrategy.cpp': ['sniper shot'],
    'ai/playerbot/strategy/hunter/SurvivalHunterStrategy.cpp': ['strider kick'],
    'ai/playerbot/strategy/druid/DpsFeralDruidStrategy.cpp': ['shifting power'],
}


def read(rel):
    with open(os.path.join(ROOT, rel), encoding='utf-8') as f:
        return f.read()


def guard_parts(text, guard=GUARD):
    """(text inside every guard block, text outside all of them)."""
    inside = []
    outside = []
    depth = False
    for line in text.splitlines():
        s = line.strip()
        if s == guard:
            depth = True
            continue
        if s == '#endif' and depth:
            depth = False
            continue
        (inside if depth else outside).append(line)
    return '\n'.join(inside), '\n'.join(outside)


def row_pattern(name):
    # A row is keyed by its action (NextAction) or, when the action is shared, by its trigger
    # (new TriggerNode); the name may sit on the line after the call.
    return r'(?:NextAction\("%s"|new TriggerNode\(\s*"%s")' % (re.escape(name), re.escape(name))


def guarded(text, action):
    """True when the row for the action/trigger name sits between the Forever guard and its #endif."""
    inside, outside = guard_parts(text)
    return re.search(row_pattern(action), inside) is not None and re.search(row_pattern(action), outside) is None


def has_row(text, trigger, action):
    """A TriggerNode for trigger whose NextAction array contains the action."""
    pattern = r'"%s"\s*,\s*NextAction::array\([^;]*?"%s"' % (re.escape(trigger), re.escape(action))
    return re.search(pattern, text, re.S) is not None


def forever_guarded(text, action):
    """True when the row for the action/trigger name sits between the Forever-only guard and its #endif."""
    inside, outside = guard_parts(text, FOREVER_GUARD)
    return re.search(row_pattern(action), inside) is not None and re.search(row_pattern(action), outside) is None


def strip_target(action):
    """The spell name behind an action name: the row suffixes name another unit, not another spell."""
    for suffix in (' on party tank', ' on party', ' on tank', ' on attacker', ' in reach'):
        if action.endswith(suffix):
            return action[:-len(suffix)]
    return action


def rotation_rows(text):
    """The committed name proof's rows, one per action."""
    return list(csv.DictReader(io.StringIO(text)))


def rotation_spell_rows(text):
    """The committed name proof, keyed by action name (a line per action a Forever row casts)."""
    rows = {}
    for row in rotation_rows(text):
        rows[strip_target(row['action'])] = row
    return rows


class ForeverSpellRowsTest(unittest.TestCase):
    def test_turtle_only_rows_are_guarded(self):
        for rel, actions in ROWS.items():
            text = read(rel)
            for action in actions:
                self.assertTrue(guarded(text, action), '%s: "%s" row is not behind the Forever guard' % (rel, action))

    def test_guard_detects_an_unguarded_row(self):
        text = 'triggers.push_back(new TriggerNode("x", NextAction::array(0, new NextAction("envenom", 1), NULL)));'
        self.assertFalse(guarded(text, 'envenom'))

    def test_forever_rows_are_not_guarded(self):
        for rel, actions in FOREVER_ROWS.items():
            text = read(rel)
            for action in actions:
                self.assertFalse(guarded(text, action), '%s: "%s" row is hidden from the Forever build' % (rel, action))
        for rel, rows in FOREVER_TRIGGER_ROWS.items():
            text = read(rel)
            for _, action in rows:
                self.assertFalse(guarded(text, action), '%s: "%s" row is hidden from the Forever build' % (rel, action))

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

    def test_forever_guard_helper(self):
        text = FOREVER_GUARD + '\ntriggers.push_back(new TriggerNode("x", NextAction::array(0, new NextAction("arcane barrage", 1), NULL)));\n#endif'
        self.assertTrue(forever_guarded(text, 'arcane barrage'))
        self.assertFalse(forever_guarded('triggers.push_back(new NextAction("arcane barrage", 1));', 'arcane barrage'))

    def test_new_forever_rows_use_the_forever_guard(self):
        for rel, triggers in FOREVER_ONLY_TRIGGERS.items():
            text = read(rel)
            for trigger in triggers:
                self.assertTrue(forever_guarded(text, trigger),
                                '%s: the "%s" row is not behind the Forever-only guard' % (rel, trigger))

    def test_dark_harvest_channel_row_is_guarded(self):
        # The cancel-channel row is keyed by its trigger, not by an action name the ROWS dict can hold.
        text = read('ai/playerbot/strategy/warlock/AfflictionWarlockStrategy.cpp')
        self.assertTrue(guarded(text, 'dark harvest channel check'), 'the channel-check row is not Turtle-guarded')
        self.assertTrue(guarded(text, 'cancel channel'), 'the cancel-channel row is not Turtle-guarded')

    def test_forever_rows_have_client_names(self):
        rows = rotation_spell_rows(read('forever/data/waterys/forever-rotation-spells.csv'))
        actions = []
        for rel, names in FOREVER_ROWS.items():
            actions += names
        for rel, pairs in FOREVER_TRIGGER_ROWS.items():
            actions += [action for _, action in pairs]
        for action in actions:
            name = strip_target(action)
            self.assertIn(name, rows, 'no %s line in forever-rotation-spells.csv' % name)
            row = rows[name]
            # The proof line must name the spell the action casts: a hand-edited
            # name (or the id of another spell) must not satisfy the row.
            self.assertEqual(row['spell_name'].strip().lower(), name,
                             'the line for "%s" names "%s"' % (action, row['spell_name']))
            self.assertTrue(row['spell_id'].strip().isdigit(),
                            'no numeric spell id for %s ("%s")' % (action, rows[name]['spell_id']))

    def test_input_list_matches_the_committed_proof(self):
        # The generator is the only writer of the proof, so the input list and
        # the committed rows must agree name for name; a stale line in either
        # file is what a regeneration would change.
        inputs = rotation_rows(read('forever/data/waterys/forever-rotation-spells.in.csv'))
        proof = {row['action'].strip(): row for row in rotation_rows(
            read('forever/data/waterys/forever-rotation-spells.csv'))}
        self.assertTrue(inputs)
        for row in inputs:
            action = row['action'].strip()
            self.assertIn(action, proof, 'the input list has no proof line for "%s"' % action)
            proved = proof[action]
            self.assertEqual(row['class'].strip(), proved['class'].strip(), action)
            self.assertEqual(row['spell_name'].strip(), proved['spell_name'].strip(), action)
            self.assertEqual(proved['spell_name'].strip().lower(), strip_target(action),
                             'the proof line for "%s" must name the spell behind the action' % action)

    def test_proof_ids_agree_with_the_committed_spell_id_table(self):
        # The proof is generated from the client tables, which are never
        # committed, so an offline test cannot re-derive an id. The older
        # per-class id table is the independent id list the repo does carry:
        # a proof line for a spell that table already verifies must use one of
        # its rank ids, so a hand-edited numeric id is caught with the name
        # still matching.
        table = {row['tb_spell_name'].strip(): row for row in rotation_rows(
            read('forever/data/waterys/forever-spell-ids.csv'))}
        checked = 0
        for row in rotation_rows(read('forever/data/waterys/forever-rotation-spells.csv')):
            other = table.get(strip_target(row['action']))
            if not other or other['status'].strip() != 'OK' or not other['verified_in'].strip():
                continue
            ids = {part.strip() for part in other['forever_all_rank_ids'].split(';') if part.strip()}
            ids.add(other['forever_rank1_id'].strip())
            self.assertIn(row['spell_id'].strip(), ids,
                          'the proof id for "%s" is not one the id table names' % row['action'])
            checked += 1
        self.assertTrue(checked, 'no rotation line is covered by the id table: did its columns change?')

    def test_live_id_must_match_the_client_name(self):
        sys.path.insert(0, os.path.join(ROOT, 'forever', 'tools'))
        import gen_forever_rotation_spells as gen
        names = {'mutilate': [1329], 'frostbolt': [1328]}
        self.assertTrue(gen.live_id_proven('mutilate', 1329, names))
        self.assertFalse(gen.live_id_proven('mutilate', 1328, names, {1328}),
                         'a live line must not carry an id whose client name is another spell')
        self.assertTrue(gen.live_id_proven('lava burst', 21158, {}, {21158}),
                        'a name the client name table does not carry is the hotfix-only case')

    def test_live_id_must_be_carried_by_another_client_table(self):
        # The client names "Sniper Shot" 1985 but the Forever id (1310687) has no SpellName row at all; its
        # Spell.db2 row is the proof. An id no client table carries is a typo, not a hotfix.
        sys.path.insert(0, os.path.join(ROOT, 'forever', 'tools'))
        import gen_forever_rotation_spells as gen
        names = {'sniper shot': [1985], 'mutilate': [1329]}
        self.assertTrue(gen.live_id_proven('sniper shot', 1310687, names, {1310687}))
        self.assertFalse(gen.live_id_proven('sniper shot', 1310687, names),
                         'an unnamed id must be carried by another client table')
        self.assertFalse(gen.live_id_proven('sniper shot', 9999999, names, {1310687}),
                         'a made-up id no client table carries must fail')
        self.assertFalse(gen.live_id_proven('sniper shot', 1329, names, {1310687}),
                         'a live line must not borrow a named spell id for another name')

    def test_generator_rejects_a_made_up_live_id(self):
        # The end-to-end rule, not just the helper: a live line whose id no client table carries stops the run.
        dbc = os.path.expanduser('~/forever-client/out-70959/dbc/enUS')
        if not os.path.isdir(dbc):
            self.skipTest('the client tables are not on this machine')
        path = os.path.join(ROOT, 'forever', 'tools', 'gen_forever_rotation_spells.py')
        with tempfile.TemporaryDirectory() as tmp:
            in_list = os.path.join(tmp, 'in.csv')
            out_csv = os.path.join(tmp, 'out.csv')
            with open(in_list, 'w', encoding='utf-8', newline='') as handle:
                handle.write('class,action,spell_name,name_source,spell_id\n'
                             'hunter,sniper shot,Sniper Shot,live,9999999\n')
            result = subprocess.run([sys.executable, path, dbc, in_list, out_csv],
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
            self.assertIn('live id 9999999', result.stderr)
            self.assertFalse(os.path.exists(out_csv), 'a failed run must not write the proof')

    def test_every_forever_guarded_row_has_a_proof_line(self):
        # The dicts above are the declared inventory; this is the other
        # direction, so a row added inside the Forever-only guard of a listed
        # rotation file without a name-proof line fails here.
        rows = rotation_spell_rows(read('forever/data/waterys/forever-rotation-spells.csv'))
        guarded_actions = []
        for rel in sorted(set(FOREVER_ROWS) | set(FOREVER_TRIGGER_ROWS)):
            inside, _ = guard_parts(read(rel), FOREVER_GUARD)
            guarded_actions += re.findall(r'NextAction\("([^"]+)"', inside)
        self.assertTrue(guarded_actions, 'no Forever-guarded row found: the guard string changed?')
        for action in guarded_actions:
            self.assertIn(strip_target(action), rows, 'no name proof for the Forever-guarded row "%s"' % action)

    def test_generator_help(self):
        path = os.path.join(ROOT, 'forever', 'tools', 'gen_forever_rotation_spells.py')
        result = subprocess.run([sys.executable, path, '--help'], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('gen_forever_rotation_spells.py <dbc dir> <in list> <out csv>', result.stdout)

    def test_name_check_rejects_unknown(self):
        sys.path.insert(0, os.path.join(ROOT, 'forever', 'tools'))
        import gen_forever_rotation_spells as gen
        names = {'fireball': [133], 'lava burst': [21158]}
        abilities = [(8, 133, 0)]
        self.assertEqual(gen.resolve_spell('fireball', (8,), names, abilities), (133, 8, 0))
        self.assertIsNone(gen.resolve_spell('lava burst', (8,), names, abilities),
                          'a name with no class skill-line row must not resolve')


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

    def test_heating_up_reads_the_proc_and_spends_it_before_expiry(self):
        fn = function(read('ai/playerbot/strategy/mage/MageTriggers.cpp'), 'bool HeatingUpTrigger::IsActive()')
        # The proc id and the spend rule live in the policy header (tools/test_heating_up_policy.cpp proves the
        # cap and expiry branches); the trigger feeds it the bot's own stack and the aura's remaining time.
        self.assertIn('HEATING_UP_PROC', fn)
        self.assertIn('GetStackAmount', fn)
        self.assertIn('GetAuraDuration', fn)
        self.assertIn('HasSpell("pyroblast")', fn)
        self.assertIn('StackAmount', fn)
        self.assertIn('ShouldCastHeatingUpPyroblast', fn)
        policy = read('ai/playerbot/policy/class/HeatingUpPolicy.h')
        self.assertIn('HEATING_UP_PROC = 400625', policy)
        self.assertIn('remainingMs <= HEATING_UP_SPEND_WITHIN_MS', policy)
        # The alive check is about the target the Pyroblast lands on, not the
        # mage: Trigger::GetTarget() is the self target.
        self.assertIn('AI_VALUE(Unit*, "current target")', fn)
        self.assertNotIn('GetTarget()', fn)

    def test_bane_of_havoc_asks_the_cast_check_like_every_cooldown_row(self):
        fn = function(read('ai/playerbot/strategy/warlock/WarlockTriggers.cpp'), 'bool BaneOfHavocTrigger::IsActive()')
        self.assertLess(fn.index('SpellCanBeCastedTrigger::IsActive()'), fn.index('ShouldCastBaneOfHavoc'))

    def test_lacerate_reads_its_own_aura_and_a_signed_duration(self):
        fn = function(read('ai/playerbot/strategy/druid/DruidTriggers.cpp'), 'bool LacerateTrigger::IsActive()')
        self.assertIn('ai->GetAura(spellId, target, true)', fn)
        self.assertIn('int32 const duration', fn)
        self.assertIn('duration > 0 ? uint32(duration) : 0u', fn)

    def test_victory_rush_reads_the_window_aura(self):
        fn = function(read('ai/playerbot/strategy/warrior/WarriorTriggers.cpp'), 'bool VictoryRushTrigger::IsActive()')
        self.assertIn('402975', fn)
        self.assertIn('SpellCanBeCastedTrigger::IsActive()', fn)
        self.assertIn('CanReachWithMeleeAutoAttack', fn)

    def test_shifting_power_checks_energy_and_cat_form(self):
        fn = function(read('ai/playerbot/strategy/druid/DruidTriggers.cpp'), 'bool ShiftingPowerTrigger::IsActive()')
        self.assertIn('SpellCanBeCastedTrigger::IsActive()', fn)
        self.assertIn('cat form', fn)
        self.assertIn('energy', fn)
        self.assertIn('lowMana', fn)

    def test_summon_hawk_never_breaks_crowd_control(self):
        fn = function(read('ai/playerbot/strategy/hunter/HunterTriggers.cpp'), 'bool SummonHawkTrigger::IsActive()')
        self.assertIn('SpellCanBeCastedTrigger::IsActive()', fn)
        self.assertIn('HoldsBreakableCc', fn)

    def test_sniper_shot_keeps_the_mana_floor(self):
        fn = function(read('ai/playerbot/strategy/hunter/HunterTriggers.cpp'), 'bool SniperShotTrigger::IsActive()')
        self.assertIn('SpellCanBeCastedTrigger::IsActive()', fn)
        self.assertIn('lowMana', fn)

    def test_strider_kick_only_in_melee(self):
        fn = function(read('ai/playerbot/strategy/hunter/HunterTriggers.cpp'), 'bool StriderKickTrigger::IsActive()')
        self.assertIn('SpellCanBeCastedTrigger::IsActive()', fn)
        self.assertIn('CanReachWithMeleeAutoAttack', fn)


if __name__ == '__main__':
    unittest.main()
