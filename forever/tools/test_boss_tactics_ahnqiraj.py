"""Guards the Ahn'Qiraj Temple boss rows of
forever/sql/world/2026_11_30_01_tortoisebots_boss_tactics_ahnqiraj.sql.

The loaders only count a refused row in the log, so this replays BossTacticTable::Add and BossStandTable::Add for every
row and checks the ids against ForeverCore's data. The per-encounter fight switch reads the tactic table: a boss with
rows is an encounter (SliceBossTactics.cpp RaidBossUnit), and the raid strategy itself is pinned on map 531 by
tools/test_raid_strategy_policy.cpp.

Id facts:
  * creature entries are ForeverCore's own world data: Fankriss 15510 and Viscidus 15299 are the encounter bosses; the
    summoned adds are 15630 (Spawn of Fankriss), 15962 (Vekniss Hatchling) and 15667 (Glob of Viscidus), all named by
    the classic_boss_fankriss.cpp / classic_boss_viscidus.cpp scripts;
  * a spell id must be a cast the boss script makes on ForeverCore. forever/data/waterys/tactic-spells.csv records the
    client-DB2 spell data; a spell marked absent there is refused (Viscidus Poison Shock 25993 is the one that would
    otherwise be listed);
  * Ossirian is Ruins of Ahn'Qiraj (map 509) and must never appear here.
"""
import csv
import io
import math
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SQL = ROOT / "forever/sql/world/2026_11_30_01_tortoisebots_boss_tactics_ahnqiraj.sql"
SPELLS = ROOT / "forever/data/waterys/tactic-spells.csv"

MAP = 531
BOSSES = {
    15510: "Fankriss the Unyielding",
    15299: "Viscidus",
}
ADD_TARGETS = {15630, 15962, 15667}
# Poison Shock is a self-cast area blast but absent from the client DB2 build 70938: a row naming it would be a spell
# ForeverCore does not carry. Toxin 25989 is a dynamic-object cloud, not a boss cast.
ABSENT_SPELLS = {25993}
ROLES = {"tank", "melee", "ranged", "healer"}
MODE_WORDS = {
    "kill_first": {""},
    "behind": {""},
    "swap_on_aura": {""},
    "tank_post": {"", "hold_spot"},
    "spread": {""},
}
TABLE_READ_KINDS = set()
GATED_KINDS = set()


def _commentless(text):
    return "\n".join(re.sub(r"--.*$", "", line) for line in text.splitlines())


def _flatten(body):
    """A VALUES body with the newlines outside quotes turned into spaces."""
    out, quote, i = [], False, 0
    while i < len(body):
        ch = body[i]
        if quote:
            out.append(ch)
            if ch == "'":
                if i + 1 < len(body) and body[i + 1] == "'":
                    out.append(body[i + 1])
                    i += 1
                else:
                    quote = False
        elif ch == "'":
            quote = True
            out.append(ch)
        elif ch in "\r\n":
            out.append(" ")
        else:
            out.append(ch)
        i += 1
    return "".join(out)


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


def insert_rows(text, table):
    rows = []
    for match in re.finditer(r"INSERT INTO `%s`\s*\(([^)]*)\)\s*VALUES" % re.escape(table), text, re.I):
        columns = [c.strip().strip("`") for c in match.group(1).split(",")]
        i, body, quote = match.end(), [], False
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
        for raw in _tuples(_flatten("".join(body))):
            fields = next(csv.reader(io.StringIO(raw), quotechar="'", skipinitialspace=True))
            fields = [f.strip() for f in fields]
            if len(fields) != len(columns):
                raise AssertionError("row has %u fields, %u columns: %s" % (len(fields), len(columns), raw))
            rows.append(dict(zip(columns, fields)))
    return rows


def deleted_maps(text, table):
    out = set()
    for match in re.finditer(r"DELETE\s+FROM\s+`%s`\s+WHERE\s+`map`\s*=\s*(\d+)" % re.escape(table), text, re.I):
        out.add(int(match.group(1)))
    return out


class AhnQirajRows(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = SQL.read_text()
        cls.sql = _commentless(cls.raw)
        cls.tactics = insert_rows(cls.sql, "ai_boss_tactic")
        cls.stands = insert_rows(cls.sql, "ai_boss_stand")
        cls.spells = {}
        for row in csv.DictReader(io.StringIO(SPELLS.read_text())):
            cls.spells[(row["raid_or_dungeon"], row["boss"], int(row["spell_id"]))] = row

    def test_idempotent_map(self):
        self.assertEqual(deleted_maps(self.sql, "ai_boss_tactic"), {MAP})
        self.assertEqual(deleted_maps(self.sql, "ai_boss_stand"), {MAP})
        self.assertTrue(self.tactics)
        self.assertTrue(self.stands)

    def test_only_this_encounter(self):
        # Ossirian's crystal run is Ruins of Ahn'Qiraj (509) and belongs to that ticket.
        entries = {int(r["boss_entry"]) for r in self.tactics}
        self.assertEqual(entries, set(BOSSES))
        for row in self.tactics:
            self.assertEqual(int(row["map"]), MAP, row)

    def test_every_listed_boss_is_covered(self):
        covered = {int(r["boss_entry"]) for r in self.tactics} | {int(r["boss_entry"]) for r in self.stands}
        for entry, name in BOSSES.items():
            self.assertIn(entry, covered, "%s %u has no row" % (name, entry))
        # The tactic rows are what the per-encounter fight switch reads for a boss without the dungeon-boss flag.
        for entry in BOSSES:
            self.assertIn(entry, {int(r["boss_entry"]) for r in self.tactics}, entry)
        for entry in BOSSES:
            self.assertEqual({r["role"] for r in self.stands if int(r["boss_entry"]) == entry}, ROLES, entry)

    def test_tactic_rows_load(self):
        keys = set()
        for row in self.tactics:
            map_id, boss, kind = int(row["map"]), int(row["boss_entry"]), row["kind"]
            target, spell, priority = int(row["target_entry"]), int(row["spell_id"]), int(row["priority"])
            param = float(row["param"])
            hp_min, hp_max = int(row["hp_min"]), int(row["hp_max"])
            mode = row["tactic_mode"]
            window, cycle_spell, cycle_s = float(row["window_s"]), int(row["cycle_spell"]), float(row["cycle_s"])
            spot = (float(row["spot_x"]), float(row["spot_y"]), float(row["spot_z"]))
            healers = int(row.get("healers", "0"))
            self.assertEqual(map_id, MAP, row)
            self.assertIn(kind, MODE_WORDS, row)
            self.assertIn(mode, MODE_WORDS[kind], row)
            self.assertLessEqual(hp_min, hp_max, row)
            self.assertLessEqual(hp_max, 100, row)
            self.assertEqual((hp_min, hp_max), (0, 100), row)  # no gate on any row here
            key = (map_id, boss, kind, target, spell, hp_min, hp_max)
            self.assertNotIn(key, keys, "duplicate tactic key %s" % (key,))
            keys.add(key)

            if kind == "kill_first":
                self.assertGreater(target, 0, row)
            elif kind in ("interrupt", "dispel_priority", "flee_on_aura", "swap_on_aura"):
                self.assertGreater(spell, 0, row)
            if kind == "swap_on_aura":
                self.assertGreaterEqual(priority, 2, row)
            elif kind == "behind":
                self.assertGreater(param, 0.0, row)
            elif kind == "spread":
                self.assertEqual(target, 0, row)
                self.assertTrue(5.0 <= param <= 30.0, row)
            elif kind == "tank_post":
                self.assertGreater(target, 0, row)
                self.assertTrue(1 <= priority <= 7, row)
                self.assertNotEqual(spot, (0.0, 0.0, 0.0), row)
                self.assertTrue(5.0 <= param <= 100.0, row)
                self.assertTrue(10.0 <= window <= 120.0, row)
                self.assertLessEqual(healers, 4, row)
            if kind not in ("seek_aura", "tank_post", "anchor"):
                self.assertEqual(spot, (0.0, 0.0, 0.0), row)
            if kind != "seek_aura":
                self.assertEqual((cycle_spell, cycle_s), (0, 0.0), row)
            if kind != "tank_post":
                self.assertEqual(healers, 0, row)

    def test_spells_are_forever_casts(self):
        for row in self.tactics:
            boss, spell = int(row["boss_entry"]), int(row["spell_id"])
            if spell == 0:
                continue
            self.assertNotIn(spell, ABSENT_SPELLS, row)
            name = BOSSES[boss]
            fact = self.spells.get(("Temple of Ahn'Qiraj", name, spell))
            self.assertIsNotNone(fact, "no Forever fact for %s %u" % (name, spell))
            self.assertEqual(fact["exists"], "yes", "spell %u is absent from the client DB2: %s" % (spell, fact))
            self.assertNotIn("no static evidence", fact["cast_on_forever"], fact)

    def test_add_targets_are_world_creatures(self):
        for row in self.tactics:
            if row["kind"] == "kill_first":
                self.assertIn(int(row["target_entry"]), ADD_TARGETS, row)

    def test_stand_rows_load(self):
        keys = set()
        anchors = {}
        for row in self.stands:
            map_id, boss = int(row["map"]), int(row["boss_entry"])
            anchor = int(row["anchor"])
            ax, ay, ar = float(row["anchor_x"]), float(row["anchor_y"]), float(row["anchor_r"])
            role, side, seq = row["role"], int(row["side"]), int(row["seq"])
            x, y, z = float(row["x"]), float(row["y"]), float(row["z"])
            slots, hold = int(row["slots"]), int(row["hold_ms"])
            self.assertEqual(map_id, MAP, row)
            self.assertIn(boss, BOSSES, row)
            self.assertIn(role, ROLES, row)
            self.assertGreater(ar, 0.0, row)
            self.assertIn(side, (0, 1), row)
            self.assertTrue(1 <= slots <= 8, row)
            self.assertTrue(1000 <= hold <= 15000, row)
            self.assertIn(row["window_signal"], ("cast", "stopped_no_target"), row)
            if row["window_signal"] == "stopped_no_target":
                self.assertGreater(int(row["window_spell"]), 0, row)
                self.assertGreater(int(row["aura"]), 0, row)
            self.assertEqual(int(row["window_spell"]), 0, row)
            self.assertEqual(int(row["aura"]), 0, row)
            self.assertEqual(int(row["release_anchor"]), 0, row)
            key = (map_id, boss, anchor, role, int(row["window_spell"]), side, seq)
            self.assertNotIn(key, keys, "duplicate stand key %s" % (key,))
            keys.add(key)
            have = anchors.setdefault((map_id, boss, anchor), (ax, ay, ar))
            self.assertEqual(have, (ax, ay, ar), "anchor %s disagrees with its first row" % (key,))
            self.assertLessEqual(math.hypot(x - ax, y - ay), 60.0, "seat %s is beyond the anchor's room" % (key,))

    def test_boss_rules(self):
        def has(boss, kind, **match):
            for row in self.tactics:
                if int(row["boss_entry"]) != boss or row["kind"] != kind:
                    continue
                if all(str(row[column]) == str(value) for column, value in match.items()):
                    return True
            return False

        # Fankriss: spawn focus, spawn pickup post, five-stack wound swap and the rear stack.
        self.assertTrue(has(15510, "kill_first", target_entry="15630", priority="1"))
        self.assertTrue(has(15510, "kill_first", target_entry="15962", priority="2"))
        self.assertTrue(has(15510, "tank_post", target_entry="15630", priority="1"))
        self.assertTrue(has(15510, "swap_on_aura", spell_id="25646", priority="5"))
        self.assertTrue(has(15510, "behind"))
        # Viscidus: glob focus and the ranged spacing.
        self.assertTrue(has(15299, "kill_first", target_entry="15667", priority="1"))
        self.assertTrue(has(15299, "spread", param="10"))

        def stand(boss, role, **match):
            for row in self.stands:
                if int(row["boss_entry"]) != boss or row["role"] != role:
                    continue
                if all(str(row[column]) == str(value) for column, value in match.items()):
                    return True
            return False

        # Fankriss keeps the tank on the boss and the rest behind it: melee seats closer than ranged than healer.
        self.assertTrue(stand(15510, "tank"))
        melee = [math.hypot(float(r["x"]) + 8074.88, float(r["y"]) - 1193.64)
                 for r in self.stands if int(r["boss_entry"]) == 15510 and r["role"] == "melee"]
        ranged = [math.hypot(float(r["x"]) + 8074.88, float(r["y"]) - 1193.64)
                  for r in self.stands if int(r["boss_entry"]) == 15510 and r["role"] == "ranged"]
        healers = [math.hypot(float(r["x"]) + 8074.88, float(r["y"]) - 1193.64)
                   for r in self.stands if int(r["boss_entry"]) == 15510 and r["role"] == "healer"]
        self.assertTrue(melee and max(melee) <= 10.0)
        self.assertTrue(ranged and min(ranged) >= 15.0)
        self.assertTrue(healers and min(healers) >= 18.0)

        # Viscidus keeps the melee ring at the boss and the ranged/healer ring outside it.
        for role, low in (("melee", 6.0), ("ranged", 16.0), ("healer", 16.0)):
            distances = [math.hypot(float(r["x"]) + 8000.18, float(r["y"]) - 928.60)
                         for r in self.stands if int(r["boss_entry"]) == 15299 and r["role"] == role]
            self.assertTrue(distances, role)
            self.assertTrue(min(distances) >= low, (role, distances))

    def test_raid_strategy_arms_on_this_map(self):
        # The rows are what the per-encounter switch reads; the map itself is the raid strategy's. tools/
        # test_raid_strategy_policy.cpp pins the decision, this pins the data and registration the ticket names.
        policy = (ROOT / "ai/playerbot/RaidStrategyPolicy.h").read_text()
        self.assertRegex(policy, r'\{\s*531\s*,\s*"ahn\'qiraj temple"\s*\}')
        strategies = (ROOT / "ai/playerbot/strategy/generic/RaidDungeonStrategies.h").read_text()
        self.assertIn("AhnqirajTempleDungeonStrategy", strategies)
        registry = (ROOT / "forever/src/slice/SliceAiObjectContext.cpp").read_text()
        self.assertIn('creators["ahn\'qiraj temple"]', registry)
        self.assertIn('creators["raid boss fight"]', registry)

    def test_absent_poison_shock_is_not_listed(self):
        # Poison Shock 25993 is cast by the script but missing from the client DB2; a row naming it would never fire.
        self.assertNotIn(25993, {int(r["spell_id"]) for r in self.tactics})


if __name__ == "__main__":
    unittest.main()
