"""Guards the Blackwing Lair boss rows of
forever/sql/world/2026_11_30_01_tortoisebots_boss_tactics_blackwing_lair.sql and the
code answers the row engine cannot express.

The loader counts a refused row only in the log, so the test repeats BossTacticTable::Add
through the same shapes:
  * every row is on map 469 and uses a kind the raid gate runs, with no gate columns;
  * every boss entry is a ForeverCore creature (forever/data/waterys/bosses.csv);
  * every spell id and class-call add is a core-script fact of this boss
    (forever/data/boss/boss_abilities.csv), so the row cannot name a spell the raid does not cast;
  * the ticket's five row rules are present with the radii and priorities expected;
  * the suppression room, hourglass sand and Wild Magic answers live in the BWL strategy, and
    the page lists the raid.

Run: python3 -m unittest forever/tools/test_boss_tactics_blackwing_lair.py
"""
import csv
import io
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SQL = ROOT / "forever/sql/world/2026_11_30_01_tortoisebots_boss_tactics_blackwing_lair.sql"
BOSSES = ROOT / "forever/data/waterys/bosses.csv"
ABILITIES = ROOT / "data/boss/boss_abilities.csv"
STRATEGY = ROOT / "forever/src/slice/SliceBlackwingLair.cpp"
POLICY = ROOT / "ai/playerbot/policy/raid/BlackwingLairPolicy.h"
DOC = ROOT / "docs/play/boss-tactics.md"

MAP = 469
FIGHT_BOSSES = {12435, 13020, 12017, 14020, 11583}   # Razorgore, Vael, Broodlord, Chromaggus, Nefarian
RAID_KINDS = {
    "interrupt", "kill_first", "behind", "avoid_cast", "tank_hold", "hold_kill", "one_at_a_time", "linked_death",
    "dps_hold_after", "dispel_priority", "flee_on_aura", "freeze_on_aura", "taunt_after_cast", "swap_on_aura",
    "use_object", "seek_aura", "spread", "needs_aura", "burn_mana", "ranged_only", "threat_successor", "anchor",
    "tank_ignore", "gate_hold", "tank_post", "heal_reserve",
}

TACTIC_DEFAULTS = {
    "map": 0, "boss_entry": 0, "kind": "", "target_entry": 0, "spell_id": 0, "priority": 0, "param": 0.0,
    "burn_order": "", "hp_min": 0, "hp_max": 100, "bot_aura": 0, "tactic_mode": "", "window_s": 7.0,
    "cycle_spell": 0, "cycle_s": 0.0, "spot_x": 0.0, "spot_y": 0.0, "spot_z": 0.0, "healers": 0, "comment": "",
}


def tuples(body):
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


def values_body(text, start):
    """From just after VALUES to the closing `;` outside quotes (comments carry `;`)."""
    body, i, quote = [], start, False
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
    return "".join(body)


def insert_rows(text, table, defaults):
    match = re.search(r"INSERT\s+INTO\s+`%s`\s*\(([^)]*)\)\s*VALUES" % re.escape(table), text, re.I)
    if not match:
        return []
    columns = [c.strip().strip("`") for c in match.group(1).split(",")]
    for column in columns:
        assert column in defaults, "unknown column %s" % column
    rows = []
    for raw in tuples(values_body(text, match.end())):
        fields = next(csv.reader(io.StringIO(raw), quotechar="'", skipinitialspace=True))
        row = dict(defaults)
        for column, value in zip(columns, fields):
            row[column] = value.strip()
        for key, value in row.items():
            if isinstance(value, str) and key not in ("kind", "comment", "tactic_mode", "role", "window_signal",
                                                      "burn_order"):
                row[key] = int(value) if key in ("map", "boss_entry", "target_entry", "spell_id", "priority",
                                                 "hp_min", "hp_max", "bot_aura", "cycle_spell", "healers") \
                    else float(value)
        rows.append(row)
    return rows


class BlackwingLairRows(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.sql = SQL.read_text()
        cls.rows = insert_rows(cls.sql, "ai_boss_tactic", TACTIC_DEFAULTS)
        cls.bosses = list(csv.DictReader(io.StringIO(BOSSES.read_text())))
        cls.abilities = list(csv.DictReader(io.StringIO(ABILITIES.read_text())))

    def test_map_rows_replace_cleanly(self):
        # #666 review: the file deletes exactly the primary keys it inserts, nothing else of these bosses.
        deletes = re.findall(
            r"DELETE FROM `ai_boss_tactic` WHERE `map` = (\d+) AND `boss_entry` = (\d+) AND `kind` = '(\w+)' AND "
            r"`target_entry` = (\d+) AND `spell_id` = (\d+) AND `hp_min` = (\d+) AND `hp_max` = (\d+);", self.sql)
        keys = {(row["map"], row["boss_entry"], row["kind"], row["target_entry"], row["spell_id"],
                 row["hp_min"], row["hp_max"]) for row in self.rows}
        deleted = {(int(m), int(b), k, int(t), int(sp), int(lo), int(hi)) for m, b, k, t, sp, lo, hi in deletes}
        self.assertEqual(deleted, keys, "delete exactly the inserted keys")
        self.assertEqual(self.sql.count("DELETE FROM `ai_boss_tactic`"), len(keys))
        self.assertNotIn("`boss_entry` IN", self.sql)
        self.assertLess(self.sql.rindex("DELETE FROM `ai_boss_tactic`"), self.sql.index("INSERT INTO `ai_boss_tactic`"))
        self.assertTrue(self.rows)
        self.assertEqual({row["map"] for row in self.rows}, {MAP})
        self.assertNotIn("ai_boss_stand", self.sql)   # no unverified seat points for this raid

    def test_applying_twice_keeps_operator_rows(self):
        # #666 review: replaying the migration must not erase rows it does not own (a custom Vael row, a Chromaggus
        # row), and must not duplicate its own.
        import sqlite3
        db = sqlite3.connect(":memory:")
        db.execute("""CREATE TABLE `ai_boss_tactic` (`map` INT NOT NULL, `boss_entry` INT NOT NULL, `kind` TEXT NOT NULL,
            `target_entry` INT NOT NULL DEFAULT 0, `spell_id` INT NOT NULL DEFAULT 0, `priority` INT NOT NULL DEFAULT 0,
            `param` REAL NOT NULL DEFAULT 0, `hp_min` INT NOT NULL DEFAULT 0, `hp_max` INT NOT NULL DEFAULT 100,
            `tactic_mode` TEXT NOT NULL DEFAULT '', `comment` TEXT NOT NULL DEFAULT '',
            PRIMARY KEY (`map`, `boss_entry`, `kind`, `target_entry`, `spell_id`, `hp_min`, `hp_max`))""")
        custom = [(469, 13020, "spread", 0, 18435, 0, 100, "operator: Vael Flame Breath spread"),
                  (469, 14020, "behind", 0, 0, 0, 100, "operator: Chromaggus behind"),
                  (469, 11583, "kill_first", 14663, 0, 20, 100, "operator: same target, other health band")]
        db.executemany("INSERT INTO `ai_boss_tactic` (`map`, `boss_entry`, `kind`, `target_entry`, `spell_id`, "
                       "`hp_min`, `hp_max`, `comment`) VALUES (?, ?, ?, ?, ?, ?, ?, ?)", custom)
        body = "\n".join(line for line in self.sql.splitlines() if not line.startswith("--"))
        db.executescript(body)
        db.executescript(body)
        comments = {row[0] for row in db.execute("SELECT `comment` FROM `ai_boss_tactic`")}
        for row in custom:
            self.assertIn(row[-1], comments)
        count = db.execute("SELECT COUNT(*) FROM `ai_boss_tactic`").fetchone()[0]
        self.assertEqual(count, len(self.rows) + len(custom))

    def test_every_boss_is_a_forever_creature(self):
        forever = {int(row["forever_entry"]) for row in self.bosses
                   if row["raid"] == "bwl" and row["forever_entry"].isdigit()}
        self.assertEqual(FIGHT_BOSSES - forever, set(), "a boss entry ForeverCore's creature data does not carry")

    def test_kinds_are_raid_kinds_with_no_gate(self):
        for row in self.rows:
            self.assertIn(row["kind"], RAID_KINDS, row)
            self.assertEqual(row["hp_min"], 0, "the shipped rows carry no gate: %s" % row)
            self.assertEqual(row["hp_max"], 100, row)
            self.assertEqual(row["bot_aura"], 0, row)

    def test_row_spells_and_adds_are_core_script_facts(self):
        abilities = {(row["map"], int(row["boss"]), row["row"], int(row["key"]))
                     for row in self.abilities if row["row"] == "ability"}
        adds = {(row["map"], int(row["boss"]), row["row"], int(row["key"]))
                for row in self.abilities if row["row"] == "add"}
        for row in self.rows:
            facts = ("bwl", row["boss_entry"])
            if row["kind"] == "kill_first":
                self.assertIn(facts + ("add", row["target_entry"]), adds, row)
            if row["spell_id"]:
                self.assertIn(facts + ("ability", row["spell_id"]), abilities, row)

    def test_row_shapes(self):
        for row in self.rows:
            kind = row["kind"]
            if kind == "behind":
                self.assertEqual(row["spell_id"], 0, row)
                self.assertGreaterEqual(row["param"], 5.0, row)
                self.assertLessEqual(row["param"], 45.0, row)
            elif kind == "spread":
                self.assertEqual(row["target_entry"], 0, row)
                self.assertGreaterEqual(row["param"], 5.0, row)
                self.assertLessEqual(row["param"], 30.0, row)
            elif kind == "flee_on_aura":
                self.assertGreater(row["spell_id"], 0, row)
                self.assertGreater(row["param"], 0.0, row)
                self.assertEqual(row["tactic_mode"], "away", row)
            elif kind == "kill_first":
                self.assertGreater(row["target_entry"], 0, row)
                self.assertGreaterEqual(row["priority"], 1, row)
            else:
                self.fail("unexpected kind %s" % kind)

    def test_the_ticket_rules_are_present(self):
        def has(boss, kind, **fields):
            return any(row["boss_entry"] == boss and row["kind"] == kind and
                       all(row[key] == value for key, value in fields.items()) for row in self.rows)

        self.assertTrue(has(12435, "behind", param=15.0), "Razorgore cone")
        self.assertTrue(has(12435, "spread", spell_id=24375, param=15.0), "Razorgore War Stomp spacing")
        self.assertTrue(has(13020, "flee_on_aura", spell_id=23620, param=30.0), "Vael Burning Adrenaline flee")
        self.assertTrue(has(12017, "behind", param=18.0), "Broodlord front")
        for totem in (14663, 14664, 14666):
            self.assertTrue(has(11583, "kill_first", target_entry=totem, priority=1), "Nefarian totem %u" % totem)
        self.assertTrue(has(11583, "kill_first", target_entry=14668, priority=2), "Nefarian infernals last")
        self.assertFalse(any(row["target_entry"] == 14662 for row in self.rows),
                         "the fire nova totem despawns on its first update")

    def test_code_answers_cover_what_rows_cannot(self):
        strategy = STRATEGY.read_text()
        policy = POLICY.read_text()
        for token in ("kSuppressionDeviceEntry", "kDisarmTrapSpellId", "kBronzeAfflictionSpellId",
                      "kHourglassSandItemId", "kWildMagicSpellId", "kRazorgoreRangedDistanceYd",
                      "kBroodlordRangedDistanceYd"):
            self.assertIn(token, policy)
        for action in ("move to suppression device", "disarm suppression device", "use hourglass sand",
                       "back off razorgore", "move away from broodlord"):
            self.assertIn('"%s"' % action, strategy)
        for trigger in ("suppression device need stealth", "suppression device in sight", "suppression device close",
                        "chromaggus bronze affliction", "nefarian wild magic", "razorgore ranged",
                        "broodlord ranged"):
            self.assertIn('"%s"' % trigger, strategy)

    def test_page_lists_blackwing_lair(self):
        text = DOC.read_text()
        self.assertIn("Blackwing Lair", text)
        self.assertIn("2026_11_30_01_tortoisebots_boss_tactics_blackwing_lair.sql", text)
        self.assertIn("test_boss_tactics_blackwing_lair.py", text)
        self.assertIn("test_blackwing_lair_policy.cpp", text)
        for name in ("Razorgore", "Vael", "Broodlord", "Chromaggus", "Nefarian", "suppression"):
            self.assertIn(name, text)


if __name__ == "__main__":
    unittest.main()
