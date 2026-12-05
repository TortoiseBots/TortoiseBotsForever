"""Guards the corrective Sapphiron hide-seat migration.

The old seats were windowed on Life Drain 28542. Seed those three rows into the reviewed schema,
apply the corrective migration twice, and prove the exact keys are gone while the rest stays put.
Run: python3 -m unittest forever.tools.test_naxxramas_sapphiron_hide_fix
"""
import pathlib
import re
import sqlite3
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
BASE = ROOT / "forever/sql/world/2026_11_30_00_tortoisebots_boss_tactics_naxxramas.sql"
FIX = ROOT / "forever/sql/world/2026_12_05_00_tortoisebots_naxxramas_sapphiron_hide_fix.sql"


class SapphironHideSeatFix(unittest.TestCase):
    def setUp(self):
        self.db = sqlite3.connect(":memory:")
        text = BASE.read_text()
        for table in ("ai_boss_tactic", "ai_boss_stand"):
            columns = re.search(r"INSERT INTO `"+table+r"`\s*\((.*?)\)\s*VALUES", text, re.S)[1]
            self.db.execute("CREATE TABLE "+table+" ("+columns+")")
        self.db.executescript(text)
        # The pre-review rows this corrective migration exists for.
        self.db.executescript("""
INSERT INTO ai_boss_stand
(map,boss_entry,anchor,anchor_x,anchor_y,anchor_r,role,window_spell,aura,side,seq,x,y,z,slots,hold_ms,window_signal,comment) VALUES
(533,15989,1,3522.56,-5236.76,25,'ranged',28542,0,0,0,3517.63,-5255.50,137.626,6,10000,'cast','old hide'),
(533,15989,1,3522.56,-5236.76,25,'healer',28542,0,1,0,3517.63,-5255.50,137.626,5,10000,'cast','old hide'),
(533,15989,1,3522.56,-5236.76,25,'melee',28542,0,0,0,3522.56,-5246.76,137.626,6,10000,'cast','old hide');
""")

    def tearDown(self):
        self.db.close()

    def test_exact_old_seats_removed(self):
        before = self.db.execute("SELECT count(*) FROM ai_boss_stand").fetchone()[0]
        self.db.executescript(FIX.read_text())
        self.assertEqual(self.db.execute(
            "SELECT count(*) FROM ai_boss_stand WHERE boss_entry=15989 AND window_spell=28542").fetchone()[0], 0)
        self.assertEqual(self.db.execute("SELECT count(*) FROM ai_boss_stand").fetchone()[0], before - 3)

    def test_neighbour_keys_survive(self):
        columns = [r[1] for r in self.db.execute('PRAGMA table_info(ai_boss_stand)')]
        seed = list(self.db.execute("SELECT * FROM ai_boss_stand WHERE boss_entry=15989 AND role='ranged' AND window_spell=28542").fetchone())
        neighbours = []
        for column, value in [('map',531),('boss_entry',15990),('anchor',2),('role','tank'),('window_spell',28524),('side',2),('seq',1)]:
            row = seed.copy()
            row[columns.index(column)] = value
            neighbours.append(tuple(row))
            self.db.execute('INSERT INTO ai_boss_stand VALUES('+','.join('?' for _ in row)+')',row)
        self.db.executescript(FIX.read_text())
        remaining = list(self.db.execute('SELECT * FROM ai_boss_stand'))
        for row in neighbours:
            self.assertIn(row,remaining)

    def test_reapplication_is_idempotent(self):
        self.db.executescript(FIX.read_text())
        once = list(self.db.execute("SELECT * FROM ai_boss_stand ORDER BY map,boss_entry,anchor,role,side,seq"))
        self.db.executescript(FIX.read_text())
        self.assertEqual(once, list(self.db.execute("SELECT * FROM ai_boss_stand ORDER BY map,boss_entry,anchor,role,side,seq")))

    def test_migration_has_only_exact_deletes(self):
        sql = FIX.read_text()
        deletes = re.findall(r"DELETE FROM `ai_boss_stand` WHERE ([^;]+);", sql)
        self.assertEqual(len(deletes), 3, deletes)
        for where in deletes:
            self.assertIn("`map` = 533", where)
            self.assertIn("`boss_entry` = 15989", where)
            self.assertIn("`window_spell` = 28542", where)
            self.assertIn("`role` =", where)
            self.assertIn("`side` =", where)
            self.assertIn("`seq` =", where)
        self.assertNotRegex(sql, r"DELETE FROM `ai_boss_stand` WHERE `map` = 533;")
        self.assertNotIn("INSERT INTO", sql)


if __name__ == "__main__":
    unittest.main()
