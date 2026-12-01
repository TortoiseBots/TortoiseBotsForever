"""Guards the Zul'Gurub and Ruins of Ahn'Qiraj rows of
forever/sql/world/2026_11_30_00_tortoisebots_boss_tactics_zg_aq20.sql.

The loaders only count a refused row in the log, so a typo would silently turn the Ossirian crystal
off. This checks the row against the core crystal script's own numbers, against ForeverCore's boss
and game-object entries (forever/data/waterys/bosses.csv) and against the spell evidence recorded
in forever/data/waterys/tactic-spells.csv, and it replays the migration's DELETE/INSERT pair to
show a re-apply leaves one row.
"""
import csv
import io
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SQL = ROOT / "forever/sql/world/2026_11_30_00_tortoisebots_boss_tactics_zg_aq20.sql"
BOSSES = ROOT / "forever/data/waterys/bosses.csv"
SPELLS = ROOT / "forever/data/waterys/tactic-spells.csv"

ZONE = "Ruins of Ahn'Qiraj"
OSSIRIAN = 15339
CRYSTAL = 180619
STRENGTH = 25176
KEY = (509, OSSIRIAN, "use_object", CRYSTAL, STRENGTH)


def _tuples(body):
    """The ( ... ) tuples of a VALUES body, split on top-level commas (comments carry parentheses)."""
    out, cur, i, depth, quote = [], [], 0, 0, False
    while i < len(body):
        ch = body[i]
        if quote:
            cur.append(ch)
            if ch == "'":
                if i + 1 < len(body) and body[i + 1] == "'":
                    cur.append(body[i + 1])
                    i += 1
                else:
                    quote = False
        elif ch == "'":
            quote = True
            cur.append(ch)
        elif ch == "(":
            if depth == 0:
                cur = []
            else:
                cur.append(ch)
            depth += 1
        elif ch == ")":
            depth -= 1
            if depth == 0:
                out.append("".join(cur))
                cur = []
            else:
                cur.append(ch)
        elif depth > 0:
            cur.append(ch)
        i += 1
    return out


def tactic_rows(text):
    """(columns, rows) of every INSERT into ai_boss_tactic, rows as {column: text}."""
    out = []
    at = text.find("INSERT INTO `ai_boss_tactic`")
    if at < 0:
        return out
    columns_at = text.find("(", at)
    columns_end = text.find(")", columns_at)
    columns = [c.strip().strip("`") for c in text[columns_at + 1:columns_end].split(",")]
    values_at = text.find("VALUES", columns_end)
    end = text.find(";", values_at)
    for raw in _tuples(text[values_at:end]):
        fields = next(csv.reader(io.StringIO(raw), quotechar="'", skipinitialspace=True))
        out.append(dict(zip(columns, (f.strip() for f in fields))))
    return out


def deleted_keys(text):
    """The full keys of the migration's DELETE on ai_boss_tactic."""
    out = []
    for match in re.finditer(r"DELETE FROM `ai_boss_tactic`.*?;", text, re.S):
        statement = " ".join(match.group(0).split())
        map_id = int(re_find(r"`map` = (\d+)", statement))
        boss = int(re_find(r"`boss_entry` = (\d+)", statement))
        kind = re_find(r"`kind` = '(\w+)'", statement)
        target = int(re_find(r"`target_entry` = (\d+)", statement))
        spell = int(re_find(r"`spell_id` = (\d+)", statement))
        out.append((map_id, boss, kind, target, spell))
    return out


def re_find(pattern, text):
    match = re.search(pattern, text)
    if not match:
        raise AssertionError("missing %r in %r" % (pattern, text))
    return match.group(1)


class RaidRows(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.sql = SQL.read_text()
        cls.rows = tactic_rows(cls.sql)
        cls.bosses = {int(r["forever_entry"]): r
                      for r in csv.DictReader(io.StringIO(BOSSES.read_text()))
                      if r["raid"] == "aq20"}
        cls.spells = {(r["raid_or_dungeon"], r["boss"], int(r["spell_id"])): r
                      for r in csv.DictReader(io.StringIO(SPELLS.read_text()))}

    def test_zul_gurub_stays_the_skeleton(self):
        # The ZG strategy arms with map 309 and its per-boss rows come with the fight tickets; this file adds none.
        self.assertTrue(self.rows, "the migration inserts no row at all")
        self.assertEqual({int(r["map"]) for r in self.rows}, {509})
        self.assertFalse(any(key[0] == 309 for key in deleted_keys(self.sql)))

    def test_ossirian_crystal_row(self):
        self.assertEqual(1, len(self.rows), self.rows)
        row = self.rows[0]
        self.assertEqual((509, OSSIRIAN, "use_object", CRYSTAL, STRENGTH),
                         (int(row["map"]), int(row["boss_entry"]), row["kind"],
                          int(row["target_entry"]), int(row["spell_id"])))
        # The click range is the core crystal script's own 25 yd, the window TB's row, and only a DPS runs it.
        self.assertEqual((0, 25.0), (int(row["priority"]), float(row["param"])))
        self.assertEqual(("tank_anchor", 38.0), (row["tactic_mode"], float(row["window_s"])))
        # What the loader refuses: no object, a short window, no aura and no timer, or no clicker role.
        self.assertGreater(int(row["target_entry"]), 0)
        self.assertTrue(0.0 < float(row["param"]) <= 60.0, row)
        window = float(row["window_s"])
        self.assertTrue(window == 0.0 or window >= 10.0, row)
        self.assertIn(int(row["priority"]), (0, 1, 2), row)

    def test_ossirian_ids_are_forever_data(self):
        boss = self.bosses.get(OSSIRIAN)
        self.assertIsNotNone(boss, "Ossirian 15339 is not a Forever AQ20 boss")
        self.assertEqual("boss", boss["kind"])
        crystal = self.bosses.get(CRYSTAL)
        self.assertIsNotNone(crystal, "the Ossirian Crystal 180619 is not Forever data")
        self.assertIn("gameobject_template", crystal["source"])
        spell = self.spells.get((ZONE, "Ossirian the Unscarred", STRENGTH))
        self.assertIsNotNone(spell, "no Forever spell evidence for Strength of Ossirian 25176")
        self.assertEqual("yes", spell["exists"], spell)
        self.assertIn("classic_boss_ossirian", spell["cast_on_forever"], spell)

    def test_reapplying_leaves_one_row(self):
        keys = deleted_keys(self.sql)
        self.assertEqual([KEY], keys, "the DELETE is not scoped to this row")
        live = {}
        for _ in range(2):
            for key in keys:
                live.pop(key, None)
            for row in self.rows:
                live[(int(row["map"]), int(row["boss_entry"]), row["kind"],
                      int(row["target_entry"]), int(row["spell_id"]))] = row
        self.assertEqual([KEY], list(live))


if __name__ == "__main__":
    unittest.main()
