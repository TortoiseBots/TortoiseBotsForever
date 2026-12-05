"""Execute the base and corrective migrations, including a second application."""
import itertools
import pathlib
import re
import sqlite3
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
BASE = ROOT / 'forever/sql/world/2026_11_30_00_tortoisebots_boss_tactics_naxxramas.sql'
FIX = ROOT / 'forever/sql/world/2026_12_04_00_tortoisebots_naxxramas_review.sql'

RESTORE = ROOT / 'forever/sql/world/2026_12_05_01_tortoisebots_kelthuzad_add_keys.sql'

class CorrectedNaxxRows(unittest.TestCase):
    def setUp(self):
        self.db = sqlite3.connect(':memory:')
        text = BASE.read_text()
        for table in ('ai_boss_tactic', 'ai_boss_stand'):
            columns = re.search(r'INSERT INTO `'+table+r'`\s*\((.*?)\)\s*VALUES', text, re.S)[1]
            self.db.execute('CREATE TABLE '+table+' ('+columns+')')
        self.db.executescript(text)
        self.db.executescript(FIX.read_text())
        self.db.executescript(RESTORE.read_text())

    def tearDown(self):
        self.db.close()

    def test_priority_list_is_keyed_to_each_add(self):
        rows = self.db.execute("SELECT boss_entry,target_entry,priority FROM ai_boss_tactic WHERE map=533 AND kind='kill_first' AND target_entry IN (16427,16429,16428,16441) ORDER BY priority").fetchall()
        self.assertEqual(rows, [(16427,16427,1),(16429,16429,2),(16428,16428,3),(16441,16441,4)])

    def test_phase_one_and_add_types_dying(self):
        # Model the row lookup for engaged, attackable units: KT is absent in phase one.
        order = [16427,16429,16428,16441]
        for size in range(5):
            for alive in itertools.combinations(order,size):
                for kt_attackable in (False,True):
                    with self.subTest(alive=alive,kt_attackable=kt_attackable):
                        scanned = list(alive) + ([15990] if kt_attackable else [])
                        rows = []
                        for entry in scanned:
                            rows.extend(self.db.execute("SELECT priority,target_entry FROM ai_boss_tactic WHERE map=533 AND boss_entry=? AND kind='kill_first'",(entry,)))
                        self.assertEqual([r[1] for r in sorted(rows)],list(alive))

    def test_restoration_preserves_unrelated_rows(self):
        self.db.execute("INSERT INTO ai_boss_tactic(map,boss_entry,kind,target_entry,spell_id) VALUES(531,15990,'kill_first',16427,0),(533,15990,'interrupt',16427,0),(533,123,'kill_first',16427,0),(533,15990,'kill_first',999,0)")
        before = list(self.db.execute("SELECT * FROM ai_boss_tactic WHERE map=531 OR kind='interrupt' OR boss_entry=123 OR target_entry=999"))
        self.db.executescript(RESTORE.read_text())
        self.assertEqual(before,list(self.db.execute("SELECT * FROM ai_boss_tactic WHERE map=531 OR kind='interrupt' OR boss_entry=123 OR target_entry=999")))

    def test_restoration_alone_is_idempotent(self):
        before = list(self.db.execute('SELECT * FROM ai_boss_tactic ORDER BY boss_entry,kind,target_entry'))
        self.db.executescript(RESTORE.read_text())
        self.db.executescript(RESTORE.read_text())
        self.assertEqual(before,list(self.db.execute('SELECT * FROM ai_boss_tactic ORDER BY boss_entry,kind,target_entry')))

    def test_curse_is_not_an_interrupt_rule(self):
        self.assertEqual(self.db.execute("SELECT count(*) FROM ai_boss_tactic WHERE boss_entry=15989 AND kind='interrupt' AND spell_id=28542").fetchone()[0], 0)
        self.assertEqual(self.db.execute('SELECT count(*) FROM ai_boss_tactic').fetchone()[0], 24)
        self.assertEqual(self.db.execute('SELECT count(*) FROM ai_boss_stand').fetchone()[0], 27)

    def test_reapplication_is_idempotent(self):
        before = list(self.db.execute('SELECT * FROM ai_boss_tactic ORDER BY boss_entry,kind,target_entry'))
        self.db.executescript(FIX.read_text())
        self.db.executescript(RESTORE.read_text())
        self.assertEqual(before, list(self.db.execute('SELECT * FROM ai_boss_tactic ORDER BY boss_entry,kind,target_entry')))
        self.db.executescript(BASE.read_text())
        self.db.executescript(FIX.read_text())
        self.db.executescript(RESTORE.read_text())
        self.assertEqual(before, list(self.db.execute('SELECT * FROM ai_boss_tactic ORDER BY boss_entry,kind,target_entry')))

if __name__ == '__main__':
    unittest.main()
