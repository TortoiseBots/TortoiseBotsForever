#!/usr/bin/env python3
"""Static data regression tests only: no compiler, DB, server, or navigation claim."""
import copy
import math
import re
import sqlite3
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import high_plan_events as H
import plan_rows_forever as P
import regenerate_high_plans as R
import test_plan_rows_forever as T


class Events(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.files = T.shipped()
        cls.tables = {n: T.read_plan(cls.files[n][0]) for n in H.PLANS}

    def steps(self, name):
        return self.tables[name]['ai_dungeon_step'][1]

    def test_new_migrations_only(self):
        for name in H.PLANS:
            self.assertIn('2026_12_03_', self.files[name][0])

    def test_all_five_rows_spawns_references_widths(self):
        for name in H.PLANS:
            with self.subTest(plan=name):
                _, _, errors = T.check(*self.files[name])
                self.assertEqual(errors, [])

    def test_regeneration_bytes(self):
        with tempfile.TemporaryDirectory() as tmp:
            R.generate(tmp)
            for f in Path(tmp).glob('*.sql'):
                self.assertEqual(f.read_bytes(), (R.ROOT/'forever/sql/world'/f.name).read_bytes())

    def test_additive_requirement_cleanup_is_scoped_and_repeatable(self):
        sql = (R.ROOT / 'forever/sql/world/2026_12_05_90_tortoisebots_high_plan_needs.sql').read_text()
        with sqlite3.connect(':memory:') as db:
            db.execute('CREATE TABLE ai_dungeon_leg_need (plan TEXT, leg INTEGER, item INTEGER)')
            for name, table in self.tables.items():
                self.assertFalse(table.get('ai_dungeon_leg_need', (None, []))[1], name)
                db.execute('INSERT INTO ai_dungeon_leg_need VALUES (?, 0, 123)', (name,))
                db.execute('INSERT INTO ai_dungeon_leg_need VALUES (?, 1, 456)', (name,))
            db.execute("INSERT INTO ai_dungeon_leg_need VALUES ('uldaman', 0, 999)")
            db.commit()
            for _ in range(2):
                db.executescript(sql.replace('START TRANSACTION;', 'BEGIN;'))
                self.assertEqual(db.execute('SELECT * FROM ai_dungeon_leg_need').fetchall(),
                                 [('uldaman', 0, 999)])

    def test_correction_is_idempotent(self):
        for table in self.tables.values():
            other=copy.deepcopy(table)
            H.apply(other['ai_dungeon_plan'][1][0],other,other['ai_dungeon_step'][1],
                    other['ai_dungeon_step_unit'][1],P.read_spawns,P.read_objects)
            self.assertEqual(table,other)

    def test_summons_preserved_without_fake_spawn_units(self):
        for name, entry in [('scholomance',1853),('stratholme_live',10808),('stratholme_undead',10439)]:
            self.assertIn(entry,P.EVENT_BOSSES)
            bosses=[s for s in self.steps(name) if s['kind']=='boss' and s['entry']==entry]
            self.assertEqual(len(bosses),1)
            self.assertTrue(bosses[0]['flags'] & H.NO_SKIP)
            self.assertFalse(any(u['entry']==entry for u in self.tables[name]['ai_dungeon_step_unit'][1]))

    def test_gandling_requires_six_bosses_before_finale(self):
        steps=self.steps('scholomance');self.assertEqual(steps[-1]['entry'],1853)
        for e in (10504,11261,10507,10901,10505,10502):
            self.assertTrue(next(s for s in steps if s['kind']=='boss' and s['entry']==e)['flags'] & H.NO_SKIP)

    def test_timmy_follows_exact_guardsman(self):
        table=self.tables['stratholme_live'];steps=self.steps('stratholme_live')
        u=next(u for u in table['ai_dungeon_step_unit'][1] if u['entry']==10418 and
               math.dist((u['x'],u['y'],u['z']),(3664.290,-3157.060,128.357))<.01)
        index=next(i for i,s in enumerate(steps) if (s['leg'],s['seq'])==(u['leg'],u['seq']))
        self.assertEqual(steps[index+1]['entry'],10808)
        self.assertEqual(sum(s['kind']=='boss' and s['entry']==10813 for s in steps),1)

    def test_ziggurats_boss_then_door_then_acolytes(self):
        for leg,e,door in [(1,10437,175379),(2,10438,175381),(3,10436,175380)]:
            steps=[s for s in self.steps('stratholme_undead') if s['leg']==leg]
            b=next(i for i,s in enumerate(steps) if s['kind']=='boss' and s['entry']==e)
            self.assertEqual(steps[b+1]['kind'],'wait_object');self.assertEqual(steps[b+1]['entry'],door)
            self.assertEqual(steps[b+2]['entries'],'10399')
            self.assertFalse(any(s['entries']=='10399' for s in steps[:b]))

    def test_delayed_wave_cannot_complete_on_early_empty_scan(self):
        steps=self.steps('stratholme_undead')
        i=next(i for i,s in enumerate(steps) if s['kind']=='boss' and s['entry']==10439)
        release,pull,clear=steps[i+1:i+4]
        self.assertEqual((release['kind'],release['entry'],release['flags'],release['param']),('hold',175796,16,1))
        self.assertEqual((pull['kind'],pull['entries']),('pull','11030,10394'))
        self.assertEqual((clear['kind'],clear['entries'],clear['flags']),('wait_clear','',0))
        self.assertGreater(release['timeout_s'],60)
        first=next(s for s in steps if s['leg']==4)
        self.assertEqual((first['kind'],first['entry'],first['flags'],first['param']),('hold',6,8,3))

    def test_ironbark_transformed_entry_and_option(self):
        steps=self.steps('dire_maul_east');g=next(i for i,s in enumerate(steps) if s['kind']=='gossip')
        self.assertEqual((steps[g]['entry'],steps[g]['param'],steps[g]['door']),(14241,1,176907))
        self.assertEqual((steps[g+1]['kind'],steps[g+1]['entry'],steps[g+1]['param']),('wait_object',176907,1))
        self.assertLess(g,next(i for i,s in enumerate(steps) if s['kind']=='boss' and s['entry']==11492))

    def test_west_all_pylons_both_species_and_in_range(self):
        objects=P.read_objects(429);spawns=P.read_spawns(429)[0]
        holds=[s for s in self.steps('dire_maul_west') if s['kind']=='hold']
        self.assertEqual({s['entry'] for s in holds},{177259,177257,177258,179505,179504})
        units=self.tables['dire_maul_west']['ai_dungeon_step_unit'][1]
        for h in holds:
            pos=objects[h['entry']][0]
            self.assertLess(math.dist((h['x'],h['y'],h['z']),pos),h['radius'])
            self.assertEqual(h['entries'],'')
            for mob in spawns:
                if mob['entry'] in (11480,11483) and math.dist((mob['x'],mob['y'],mob['z']),pos)<20:
                    rows=[u for u in units if u['entry']==mob['entry'] and (u['x'],u['y'],u['z'])==(mob['x'],mob['y'],mob['z'])]
                    self.assertEqual(len(rows),1)
                    self.assertLess((rows[0]['leg'],rows[0]['seq']),(h['leg'],h['seq']))


    def contract_errors(self, tables):
        policy=(R.ROOT/'ai/playerbot/DungeonPlanPolicy.h').read_text()
        tasks=(R.ROOT/'forever/src/host/run/TbRunTasksPure.h').read_text()
        maximum=float(re.search(r'kPlanMaxRadius = ([0-9.]+)f',policy)[1])
        search=float(re.search(r'kEntrySearchYd = ([0-9.]+)f',tasks)[1])
        errors=[]
        for table in tables.values():
            objects=P.read_objects(table['ai_dungeon_plan'][1][0]['map'])
            for s in table['ai_dungeon_step'][1]:
                if not 0 <= s['radius'] <= maximum:
                    errors.append('radius')
                if s['kind']=='wait_object' or (s['kind']=='hold' and s['flags'] & 16):
                    distance=min((math.dist((s['x'],s['y'],s['z']),p)
                                  for p in objects.get(s['entry'],[])),default=float('inf'))
                    if distance > search:
                        errors.append('object identity')
        return errors

    def test_loader_radius_and_host_object_identity_contract(self):
        self.assertEqual(self.contract_errors(self.tables),[])

    def test_contract_rejects_reviewed_bad_radius_and_all_six_remote_proofs(self):
        bad=copy.deepcopy(self.tables)
        west=bad['dire_maul_west']['ai_dungeon_step'][1]
        # A large hold radius must not rescue an object beyond the fixed lookup band.
        for h in (s for s in west if s['kind']=='hold'):
            h['x']+=12
        ud=bad['stratholme_undead']['ai_dungeon_step'][1]
        proof=next(s for s in ud if s['kind']=='hold' and s['entry']==175796)
        proof.update(x=4033.34,y=-3419.75,z=116.35,radius=100)
        clear=next(s for s in ud if s['kind']=='wait_clear')
        clear['radius']=120
        errors=self.contract_errors(bad)
        self.assertEqual(errors.count('object identity'),6)
        self.assertEqual(errors.count('radius'),1)

    def test_wave_clear_contract_on_fresh_and_resumed_event(self):
        steps=self.steps('stratholme_undead')
        i=next(i for i,s in enumerate(steps) if s['kind']=='hold' and s['entry']==175796)
        proof,pull,clear=steps[i:i+3]
        self.assertEqual((proof['flags'],proof['param']),(16,1))
        self.assertEqual((pull['kind'],clear['kind']),('pull','wait_clear'))
        # Source-bound DSL contract, not an executed C++ state-machine test:
        # WaitClear reads current hostiles and needs no hold-start/death history.
        policy=(R.ROOT/'runtime/DungeonRunPolicy.h').read_text()
        case=policy[policy.rindex('case PlanStepKind::WaitClear:'):]
        case=case[:case.index('case PlanStepKind::Rest:')]
        self.assertIn('if (nearCount == 0)',case)
        self.assertNotIn('eventStarted',case)
        def completion(door_open, living_hostiles):
            return door_open and living_hostiles == 0
        for label,door,alive,expected in [
                ('not spawned',False,0,False),
                ('released survivors',True,5,False),
                ('resume with only old corpses',True,0,True),
                ('resume after corpse despawn',True,0,True)]:
            with self.subTest(case=label):
                self.assertEqual(completion(door,alive),expected)

    def test_wave_coverage_uses_legal_radius_and_excludes_baron(self):
        clear=next(s for s in self.steps('stratholme_undead') if s['kind']=='wait_clear')
        xy=(clear['x'],clear['y'])
        # Pinned summon corners, initial move and home destinations.
        for point in [(3929.6,-3384.3),(3932.6,-3381.3),(3941.29,-3394.84),
                      (4002,-3418.92),(4022,-3418.92),(4012,-3408.92),(4012,-3428.92),
                      (4032.84,-3380.567),(4034.84,-3378.567),(4033.34,-3419.75)]:
            self.assertLess(math.dist(xy,point),clear['radius'])
        self.assertGreater(math.dist(xy,(4035.830,-3336.310)),clear['radius'])

    def test_north_unaffected(self):
        self.assertNotIn('dire_maul_north',H.PLANS)
        self.assertIn('2026_11_23_14_',self.files['dire_maul_north'][0])


if __name__ == '__main__':
    unittest.main()
