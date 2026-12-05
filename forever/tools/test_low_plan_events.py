#!/usr/bin/env python3
"""Offline plan regression checks: Python only, no compiler/server/DB.

Checks data and dependency ordering, not simulated host execution or navmesh.
Run: python3 forever/tools/test_low_plan_events.py
"""
from collections import Counter
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import low_plan_events as low
import test_plan_rows_forever as generic


def steps(table):
    return table['ai_dungeon_step'][1]


def units(table):
    return Counter((u['entry'], u['x'], u['y'], u['z'], u['role'])
                   for u in table['ai_dungeon_step_unit'][1])


def index(ss, kind, entry):
    return next(i for i, s in enumerate(ss) if s['kind'] == kind and s['entry'] == entry)


class LowEvents(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.plans = {n: low.rows.parse_sql((low.SQL / f).read_text()) for n, f in low.OUTPUTS.items()}

    def test_reproducible(self):
        with tempfile.TemporaryDirectory() as directory:
            for name, filename in low.OUTPUTS.items():
                output = Path(directory) / filename
                low.generate(name, output)
                self.assertEqual(output.read_bytes(), (low.SQL / filename).read_bytes(), name)

    def test_all_shipped_python_row_checks(self):
        # Only call pure functions: generic.main also compiles two C++ probes.
        generic.test_reanchor_rules()
        for name, (filename, map_id) in generic.shipped().items():
            with self.subTest(plan=name):
                self.assertEqual(generic.check(filename, map_id)[2], [])
        self.assertEqual(generic.test_zulfarrak_trigger_is_armed_by_the_shipped_migrations(), '')

    def test_untouched_from_steps_exports_still_reproduce(self):
        selected = generic.shipped()
        # The legacy exporter still reproduces its immutable ST input; the
        # replacement is covered by the new generator's byte comparison.
        selected['sunken_temple'] = (str(low.SQL / (low.SOURCES['sunken_temple'] +
                                    '_tortoisebots_plan_sunken_temple.sql')), 109)
        with tempfile.TemporaryDirectory() as directory:
            self.assertEqual(generic.test_from_steps_reproduces(selected, directory), [])
            self.assertEqual(generic.test_from_steps_reproduces(generic.shipped(), directory), [])

    def test_original_combat_and_spawn_ownership_retained(self):
        for name, table in self.plans.items():
            with self.subTest(plan=name):
                original = low.source(name)
                self.assertFalse(units(original) - units(table), 'lost original companion spawn')
                # Different static GUIDs may share coordinates (existing LBRS
                # rows do); reject added multiplicity, not co-located spawns.
                self.assertTrue(all(n == 1 for n in (units(table) - units(original)).values()),
                                'duplicate newly assigned spawn')
                for s in steps(original):
                    if s['kind'] == 'boss':
                        self.assertEqual(sum(t['kind'] == 'boss' and t['entry'] == s['entry']
                                             for t in steps(table)), 1)

    def test_new_rows_match_loader_constraints(self):
        # Explicitly check the relevant NormalizePlanStep constraints without
        # pretending this substitutes for its compiled C++ test.
        for table in self.plans.values():
            for s in steps(table):
                self.assertLessEqual(s['radius'], 100)
                self.assertLessEqual(s['timeout_s'], 1800 if s['kind'] == 'hold' else 600)
                if s['flags'] & low.NO_SKIP:
                    self.assertEqual(s['kind'], 'boss')
                    self.assertFalse(s['flags'] & 4096)
                if s['flags'] & 1024:
                    self.assertEqual(s['kind'], 'pull')
                if s['kind'] == 'gossip':
                    self.assertGreaterEqual(s['param'], 1)
                if s['kind'] == 'wait_object':
                    self.assertIn(s['param'], (0, 1, 2))
                if s.get('door'):
                    self.assertEqual(s['kind'], 'gossip')
                self.assertNotIn(s['kind'], ('use_on', 'use_item'), 'unsupported host order in new plans')

    def test_st_protectors_then_barrier_then_jammalan_then_dragons(self):
        ss = steps(self.plans['sunken_temple'])
        j = index(ss, 'boss', 5710)
        barrier = index(ss, 'wait_object', 149431)
        for entry in range(5712, 5718):
            hits = [i for i, s in enumerate(ss) if s['kind'] == 'pull' and str(entry) in s['entries'].split(',')]
            self.assertEqual(len(hits), 1)
            self.assertLess(hits[0], barrier)
            self.assertTrue(ss[hits[0]]['flags'] & 1024)
        self.assertLess(barrier, j)
        for entry in (5720, 5721, 5719, 5709):
            self.assertLess(j, index(ss, 'boss', entry))
        # Demonstrate the original regression, not merely new-file formatting.
        old = steps(low.source('sunken_temple'))
        self.assertLess(index(old, 'boss', 5710), next(i for i, s in enumerate(old) if '5716' in s['entries']))

    def test_st_growth_is_only_cleared_route_walks_and_barrier(self):
        original = low.source('sunken_temple')
        current = self.plans['sunken_temple']
        old, new = steps(original), steps(current)
        self.assertEqual((len(old), len(new)), (2348, 4328))
        retraces = [s for s in new if s['comment'] == 'retrace cleared route']
        self.assertEqual(len(retraces), 1979)
        self.assertTrue(all(s['kind'] == 'move' for s in retraces))
        original_moves = {low.xyz(s) for s in old if s['kind'] == 'move'}
        self.assertTrue(all(low.xyz(s) in original_moves for s in retraces))
        self.assertEqual(units(original), units(current))
        old_kinds, new_kinds = Counter(s['kind'] for s in old), Counter(s['kind'] for s in new)
        expected = old_kinds.copy()
        expected.update(move=1979, wait_object=1, boss=1, hold=-1)
        self.assertEqual(new_kinds, +expected)
        by_leg = {leg['name']: leg['leg'] for leg in current['ai_dungeon_leg'][1]}
        self.assertEqual(Counter(s['leg'] for s in retraces),
                         Counter({by_leg['jammalan']: 990, by_leg['weaver']: 495,
                                  by_leg['dreamscythe']: 494}))

    def test_no_baseline_only_units_hold_for_resumed_boss(self):
        # Source regression: the inherited Atal'alarion hold used preexisting
        # corpses as its baseline and could not complete on an already-dead boss.
        old = steps(low.source('sunken_temple'))
        self.assertTrue(any(s['kind'] == 'hold' and s['flags'] == 0 and
                            s['entries'] == '8580' for s in old))
        ss = steps(self.plans['sunken_temple'])
        atal = ss[index(ss, 'boss', 8580)]
        self.assertTrue(atal['flags'] & low.NO_SKIP)
        self.assertEqual(atal['entries'], '')
        self.assertTrue(any(b['entry'] == 8580 for b in self.plans['sunken_temple']['ai_dungeon_boss'][1]))
        for table in self.plans.values():
            for s in steps(table):
                if s['kind'] == 'hold':
                    self.assertTrue(s['flags'] & (8 | 16), 'unqualified units hold')

    def test_object_proofs_use_host_identity_radius(self):
        import math
        import re
        repo = low.ROOT.parent
        host = (repo / 'forever/src/host/run/TbRunTasksPure.h').read_text()
        radius = float(re.search(r'kEntrySearchYd = ([0-9.]+)f', host)[1])
        for name, table in self.plans.items():
            objects = low.rows.read_objects(table['ai_dungeon_plan'][1][0]['map'])
            for s in steps(table):
                if s['kind'] in ('wait_object', 'open') or (s['kind'] == 'hold' and s['flags'] & 16):
                    distance = min((math.dist(low.xyz(s), p) for p in objects.get(s['entry'], [])),
                                   default=float('inf'))
                    self.assertLessEqual(distance, radius, (name, s['leg'], s['seq']))

    def test_brd_all_three_gates_precede_crossings(self):
        ss = steps(self.plans['blackrock_depths'])
        self.assertLess(index(ss, 'boss', 9499), index(ss, 'wait_object', 170571))
        self.assertLess(index(ss, 'wait_object', 170571), index(ss, 'boss', 9502))
        self.assertLess(index(ss, 'wait_object', 170571), next(i for i, s in enumerate(ss)
                        if low.xyz(s) == (871.467, -228.267, -43.722)))
        gossip = index(ss, 'gossip', 9039)
        self.assertEqual(ss[gossip]['param'], 1)  # UI ordinal, not menu id or DB option index.
        self.assertEqual((ss[gossip+1]['kind'], ss[gossip+1]['entry'], ss[gossip+1]['param'],
                          ss[gossip+1]['flags']), ('hold', 3, 3, 40))
        self.assertLess(index(ss, 'wait_object', 170577), next(i for i, s in enumerate(ss)
                        if low.xyz(s) == (1264, -291.733, -78.198)))
        torch_loots = [i for i, s in enumerate(ss) if s['kind'] == 'loot' and s['item'] == 11885]
        self.assertEqual(len(torch_loots), 2)
        braziers = [index(ss, 'open', n) for n in (174744, 174745)]
        self.assertLess(torch_loots[0], braziers[0])
        self.assertLess(braziers[0], torch_loots[1])
        self.assertLess(torch_loots[1], braziers[1])
        for entry in (170573, 170574):
            door = index(ss, 'wait_object', entry)
            self.assertLess(braziers[1], door)
            self.assertLess(door, next(i for i, s in enumerate(ss) if low.xyz(s) == (1396.533, -558.133, -91.798)))
        self.assertLess(index(ss, 'boss', 9938), index(ss, 'wait_object', 170575))
        self.assertLess(index(ss, 'wait_object', 170575), next(i for i, s in enumerate(ss)
                        if low.xyz(s) == (1403.32, -727.54, -91.9)))
        self.assertLess(index(ss, 'wait_object', 170575), index(ss, 'boss', 9019))

    def test_lbrs_summon_is_mandatory_without_static_spawn(self):
        table = self.plans['lower_blackrock_spire']
        ss = steps(table)
        h = index(ss, 'boss', 10220)
        g = index(ss, 'boss', 10268)
        self.assertEqual(g, h + 1)
        self.assertLess(g, index(ss, 'boss', 9568))
        self.assertTrue(ss[g]['flags'] & low.NO_SKIP)
        self.assertFalse(any(u['entry'] == 10268 for u in table['ai_dungeon_step_unit'][1]))
        self.assertTrue(any(b['entry'] == 10268 for b in table['ai_dungeon_boss'][1]))

    def test_orange_celebras_before_inner_bosses_without_vyletongue(self):
        ss = steps(self.plans['maraudon_orange'])
        self.assertLess(index(ss, 'boss', 12258), index(ss, 'boss', 12225))
        self.assertLess(index(ss, 'boss', 12225), index(ss, 'boss', 12203))
        self.assertFalse(any(s['kind'] == 'boss' and s['entry'] == 12236 for s in ss))
        self.assertEqual(units(self.plans['maraudon_orange']) - units(low.source('maraudon_orange')),
                         Counter({(12225, 726.106, 77.976, -86.591, 'boss'): 1}))


if __name__ == '__main__':
    unittest.main(verbosity=2)
