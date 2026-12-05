"""Guards the original five-man boss rows and the additive Stratholme event stands.

Three things a typo would silently break, because the loaders only count a refused row in the log:
  * an interrupt/avoid_cast/behind row naming a spell ForeverCore does not carry, or a boss that does not cast it
    (checked against forever/data/waterys/tactic-spells.csv, which records existence in the client DB2 build 70938
    and the cast on the Forever world data);
  * a shipped five-man plan whose boss step has no row at all, so the party sees generic AI at that boss;
  * a stand row the table refuses (bad role, slots, side, anchor radius or a duplicate key).
"""
import csv
import io
import math
import pathlib
import re
import sqlite3
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SQL_DIR = ROOT / "forever/sql/world"
NEW_SQL = SQL_DIR / "2026_11_29_00_tortoisebots_boss_tactics_five_mans.sql"
EVENT_STANDS = SQL_DIR / "2026_12_05_91_tortoisebots_stratholme_event_stands.sql"
SPELLS = ROOT / "forever/data/waterys/tactic-spells.csv"

MAPS = {36, 70, 209, 289, 329}
ZONE = {36: "The Deadmines", 70: "Uldaman", 209: "Zul'Farrak", 289: "Scholomance",
        329: "Stratholme (Live and Undead)"}
ROLES = {"tank", "ranged", "healer", "melee"}
# A spell listed in the creature's template spell list but with no timer in the world data: the row is kept for the
# cleave cone, and must be the only one without cast evidence.
TEMPLATE_LIST_ONLY = {("Zul'Farrak", "Chief Ukorz Sandscalp", 15496)}
# Boss steps of the newer run plans that deliberately ship without a boss-tactics row: a route loads and walks before
# its per-boss rows exist, and the row work is tracked on its own. Every other plan boss must be covered.
ROUTE_ONLY = {(209, 7271), (209, 7274)}
KNOWN_GAPS = {
    (289, 1853): "room teleport not handled: a ported member fights its way out alone",
}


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


def values_bodies(text, table):
    """The VALUES bodies of every INSERT into `table`, ending at a `;` outside quotes (comments carry `;`)."""
    out = []
    for match in re.finditer(r"INSERT\s+(?:IGNORE\s+)?INTO\s+`%s`" % re.escape(table), text, re.I):
        at = text.find("VALUES", match.end())
        if at < 0:
            continue
        body, quote, i = [], False, at + len("VALUES")
        while i < len(text):
            ch = text[i]
            if quote:
                body.append(ch)
                if ch == "'":
                    if i + 1 < len(text) and text[i + 1] == "'":
                        body.append(text[i + 1])
                        i += 1
                    else:
                        quote = False
            elif ch == "'":
                quote = True
                body.append(ch)
            elif ch == ";":
                break
            else:
                body.append(ch)
            i += 1
        out.append("".join(body))
    return out


def insert_rows(text, table):
    rows = []
    for body in values_bodies(text, table):
        for raw in _tuples(body):
            fields = next(csv.reader(io.StringIO(raw), quotechar="'", skipinitialspace=True))
            rows.append([f.strip() for f in fields])
    return rows


def deleted_maps(text, table):
    out = set()
    for match in re.finditer(r"DELETE\s+FROM\s+`%s`\s+WHERE\s+`map`\s+IN\s*\(([^)]*)\)" % re.escape(table),
                             text, re.I):
        out |= {int(v) for v in re.findall(r"\d+", match.group(1))}
    return out


def plan_bosses():
    """(map, plan, boss entry) for every `boss` step of a shipped plan."""
    out = []
    for path in sorted(SQL_DIR.glob("*.sql")):
        text = path.read_text()
        plans = {}
        for body in values_bodies(text, "ai_dungeon_plan"):
            for raw in _tuples(body):
                fields = next(csv.reader(io.StringIO(raw), quotechar="'", skipinitialspace=True))
                plans[fields[0].strip()] = int(fields[1])
        for body in values_bodies(text, "ai_dungeon_step"):
            for raw in _tuples(body):
                fields = next(csv.reader(io.StringIO(raw), quotechar="'", skipinitialspace=True))
                plan, _, _, kind, entry = (f.strip() for f in fields[:5])
                if kind == "boss" and plan in plans:
                    out.append((plans[plan], plan, int(entry)))
    return out


class FiveManRows(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.sql = NEW_SQL.read_text() + "\n" + EVENT_STANDS.read_text()
        cls.tactics = insert_rows(cls.sql, "ai_boss_tactic")
        cls.stands = insert_rows(cls.sql, "ai_boss_stand")
        cls.spells = {}
        for row in csv.DictReader(io.StringIO(SPELLS.read_text())):
            cls.spells[(row["raid_or_dungeon"], row["boss"], int(row["spell_id"]))] = row

    def test_every_map_has_tactic_and_stand_rows(self):
        self.assertEqual(deleted_maps(self.sql, "ai_boss_tactic"), MAPS)
        self.assertEqual(deleted_maps(self.sql, "ai_boss_stand"), MAPS)
        self.assertEqual({int(r[0]) for r in self.tactics}, MAPS)
        self.assertEqual({int(r[0]) for r in self.stands}, MAPS)

    def test_every_shipped_plan_boss_has_a_row(self):
        covered = {(int(r[0]), int(r[1])) for r in self.tactics} | {(int(r[0]), int(r[1])) for r in self.stands}
        bosses = [(m, p, e) for m, p, e in plan_bosses() if m in MAPS]
        self.assertTrue(bosses, "no shipped plan on the five maps found")
        for map_id, plan, entry in bosses:
            if (map_id, entry) in ROUTE_ONLY or (map_id, entry) in KNOWN_GAPS:
                continue
            self.assertIn((map_id, entry), covered, "plan %s boss %u has no row" % (plan, entry))

    def test_summoned_boss_stands_have_all_roles_and_source_coordinates(self):
        rows = insert_rows(EVENT_STANDS.read_text(), "ai_boss_stand")
        self.assertEqual(len(rows), 8)
        arrivals = {10808: (3614.7, -3187.64, 131.406),
                    10439: (4033.009, -3404.3293, 115.3554)}
        spawn_ids = {10808: 20053242, 10439: 20054050}
        spawns = {}
        for line in (ROOT / "forever/data/plans/spawns-map329.tsv").read_text().splitlines():
            if line.startswith("#") or not line.strip():
                continue
            parts = line.split()
            if parts[6] == "creature":
                spawns[int(parts[0])] = tuple(float(v) for v in parts[2:5])
        for boss, arrival in arrivals.items():
            selected = [r for r in rows if int(r[1]) == boss]
            self.assertEqual({r[6] for r in selected}, ROLES)
            for row in selected:
                self.assertEqual(int(row[0]), 329)
                self.assertEqual(tuple(float(v) for v in row[3:5]), arrival[:2])
                self.assertEqual(float(row[5]), 3)
                self.assertEqual(int(row[12]), 1)
                point = tuple(float(v) for v in row[9:12])
                if row[6] in ("tank", "melee"):
                    self.assertEqual(point, arrival)
                else:
                    self.assertEqual(point, spawns[spawn_ids[boss]])
                    self.assertLess(math.dist(point, arrival) + float(row[5]), 30)
        self.assertFalse(insert_rows(EVENT_STANDS.read_text(), "ai_boss_tactic"))

    def test_event_stands_replace_only_the_two_bosses_idempotently(self):
        columns = "map boss_entry anchor anchor_x anchor_y anchor_r role side seq x y z slots comment".split()
        with sqlite3.connect(":memory:") as db:
            db.execute("CREATE TABLE ai_boss_stand (" + ",".join(columns) + ")")
            untouched = [(329, 10440, 1), (289, 1853, 1), (1, 10808, 1)]
            db.executemany("INSERT INTO ai_boss_stand (map,boss_entry,anchor) VALUES (?,?,?)",
                           untouched + [(329, 10808, 99), (329, 10439, 99)])
            db.commit()
            sql = EVENT_STANDS.read_text().replace("START TRANSACTION;", "BEGIN;")
            for _ in range(2):
                db.executescript(sql)
                self.assertEqual(db.execute("SELECT count(*) FROM ai_boss_stand").fetchone()[0], 11)
                self.assertEqual(db.execute("SELECT count(*) FROM ai_boss_stand WHERE anchor=99").fetchone()[0], 0)
                for item in untouched:
                    self.assertEqual(db.execute("SELECT count(*) FROM ai_boss_stand WHERE map=? AND boss_entry=? AND anchor=?",
                                                item).fetchone()[0], 1)

    def test_event_rows_load_and_release_in_production_stand_policy(self):
        rows = insert_rows(EVENT_STANDS.read_text(), "ai_boss_stand")
        with tempfile.TemporaryDirectory() as temp:
            binary = str(pathlib.Path(temp) / "event_stands")
            subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                            str(ROOT / "forever/tools/event_boss_stand_probe.cpp"), "-o", binary], check=True)
            result = subprocess.run([binary], input="\n".join(" ".join(r[:13]) for r in rows) + "\n",
                                    text=True, capture_output=True, check=True)
            self.assertIn("8 event stand rows: PASS", result.stdout)

    def test_gandling_gap_is_explicit_without_waiving_stratholme(self):
        self.assertEqual(KNOWN_GAPS, {
            (289, 1853): "room teleport not handled: a ported member fights its way out alone"})
        self.assertNotIn((329, 10808), ROUTE_ONLY | KNOWN_GAPS.keys())
        self.assertNotIn((329, 10439), ROUTE_ONLY | KNOWN_GAPS.keys())
        self.assertIn((289, "scholomance", 1853), plan_bosses())

    def test_row_spells_are_forever_casts(self):
        for row in self.tactics:
            map_id, boss, kind, target, spell = (int(row[0]), int(row[1]), row[2], int(row[3]), int(row[4]))
            comment_boss = row[7].split(":", 1)[0]
            if kind in ("interrupt", "avoid_cast", "behind"):
                self.assertGreater(spell, 0, row)
                fact = self.spells.get((ZONE[map_id], comment_boss, spell))
                self.assertIsNotNone(fact, "no Forever fact for %s %s %u" % (ZONE[map_id], comment_boss, spell))
                self.assertEqual(fact["exists"], "yes", fact)
                if (ZONE[map_id], comment_boss, spell) not in TEMPLATE_LIST_ONLY:
                    self.assertNotIn("no static evidence", fact["cast_on_forever"], fact)
                if kind in ("avoid_cast", "behind"):
                    self.assertGreater(float(row[6]), 0.0, row)
            else:
                self.assertEqual(kind, "kill_first", row)
                self.assertGreater(target, 0, row)

    def test_stand_rows_are_loadable(self):
        keys = set()
        anchors = {}
        self.assertEqual({int(r[0]) for r in self.stands}, MAPS)
        for row in self.stands:
            map_id, boss, anchor = int(row[0]), int(row[1]), int(row[2])
            ax, ay, ar = float(row[3]), float(row[4]), float(row[5])
            role, side, seq = row[6], int(row[7]), int(row[8])
            x, y, slots = float(row[9]), float(row[10]), int(row[12])
            self.assertIn(role, ROLES, row)
            self.assertGreater(ar, 0.0, row)
            self.assertIn(side, (0, 1), row)
            self.assertTrue(1 <= slots <= 8, row)
            self.assertLessEqual(math.hypot(x - ax, y - ay), 24.0 + 0.01, row)
            key = (map_id, boss, anchor, role, side, seq)
            self.assertNotIn(key, keys, "duplicate stand key %s" % (key,))
            keys.add(key)
            have = anchors.setdefault((map_id, boss, anchor), (ax, ay, ar))
            self.assertEqual(have, (ax, ay, ar), "anchor %s disagrees with its first row" % (key,))


if __name__ == "__main__":
    unittest.main()
