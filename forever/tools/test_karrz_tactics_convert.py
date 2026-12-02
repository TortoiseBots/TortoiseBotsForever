"""Guards the Karrz tactics port: the converter's mapping rules and the shipped upsert.

The migration adds per-boss rows for The Stockade, Shadowfang Keep and Blackfathom Deeps to `ai_boss_tactic`,
converted from Karrz's DungeonTacticsData tables (GPL-2.0, used with permission). Three things a change could
silently break:
  * a mapping rule (unverified drop, client spell check, instant step-out, severity bar, non-add summon), proven
    on fixture copies of the three source files;
  * the upsert: it must touch only its exact primary keys, so a re-run leaves an operator row alone (the #535
    review lesson was a broad DELETE);
  * the shipped rows themselves: they must be ForeverCore spells our client check records as present.
"""
import csv
import importlib.util
import io
import pathlib
import re
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOLS = ROOT / "forever/tools"
FIXTURES = TOOLS / "testdata/karrz_tactics"
SHIPPED = ROOT / "forever/sql/world/2026_12_01_00_tortoisebots_boss_tactics_karrz.sql"
SPELLS = ROOT / "forever/data/waterys/tactic-spells.csv"

PK = ("map", "boss_entry", "kind", "target_entry", "spell_id", "hp_min", "hp_max")
ZONE = {33: "Shadowfang Keep", 34: "The Stockade", 48: "Blackfathom Deeps"}
SLUG = {33: "shadowfang_keep", 34: "stormwind_stockade", 48: "blackfathom_deeps"}
BOSS_CSV = ROOT / "data/boss/boss_abilities.csv"


def load_converter():
    spec = importlib.util.spec_from_file_location("karrz_tactics_convert", TOOLS / "karrz_tactics_convert.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def strip_line_comments(text):
    return "\n".join(line.split("--", 1)[0] for line in text.splitlines())


def split_tuples(body):
    out, cur, depth, quote = [], [], 0, None
    i = 0
    while i < len(body):
        ch = body[i]
        if quote:
            cur.append(ch)
            if ch == "'":
                if i + 1 < len(body) and body[i + 1] == "'":
                    cur.append(body[i + 1])
                    i += 1
                else:
                    quote = None
        elif ch == "'":
            quote = ch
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
            else:
                cur.append(ch)
        elif depth > 0:
            cur.append(ch)
        i += 1
    return out


def typed(value):
    value = value.strip()
    if re.fullmatch(r"-?\d+", value):
        return int(value)
    if re.fullmatch(r"-?\d+\.\d+", value):
        return float(value)
    return value


def parse_upsert(text):
    """(columns, rows, updated_columns) of the migration's one INSERT (IGNORE) statement."""
    live = strip_line_comments(text)
    match = re.search(
        r"INSERT\s+(?:IGNORE\s+)?INTO\s+`ai_boss_tactic`\s*\(([^)]*)\)\s*VALUES\s*(.*?);",
        live, re.I | re.S)
    if not match:
        raise AssertionError("no ai_boss_tactic insert found")
    columns = [c.strip().strip("`") for c in match.group(1).split(",")]
    body = match.group(2)
    updated = []
    clause = re.search(r"ON\s+DUPLICATE\s+KEY\s+UPDATE\s+(.*)$", body, re.I | re.S)
    if clause:
        updated = re.findall(r"`(\w+)`\s*=\s*VALUES\s*\(\s*`\w+`\s*\)", clause.group(1))
        body = body[:clause.start()]
    rows = []
    for raw in split_tuples(body):
        fields = next(csv.reader(io.StringIO(raw), quotechar="'", skipinitialspace=True))
        rows.append(dict(zip(columns, (typed(f) for f in fields))))
    return columns, rows, updated


def apply_upsert(text, table):
    """Apply the migration's upsert to a {primary key: row} table."""
    columns, rows, updated = parse_upsert(text)
    key_index = [columns.index(c) for c in PK]
    for row in rows:
        key = tuple(row[c] for c in PK)
        if key not in table:
            table[key] = dict(row)
            continue
        for column in updated:
            table[key][column] = row[column]
    return table


class Converter(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.conv = load_converter()
        cls.dungeons = [cls.conv.load_dungeon(FIXTURES / ("DungeonTacticsData_%s.cpp" % key))
                        for key in cls.conv.DUNGEONS]
        cls.facts = cls.conv.load_spells(FIXTURES / "tactic-spells.csv")
        cls.cast_times = cls.conv.load_cast_times(FIXTURES / "names.json")
        cls.kickable = cls.conv.load_kickable(FIXTURES / "boss_abilities.csv")
        cls.rows, cls.drops = cls.conv.convert(cls.dungeons, cls.facts, cls.cast_times, cls.kickable)

    def row_set(self):
        return {(r.map, r.boss_entry, r.kind, r.target_entry, r.spell_id, r.priority, r.param)
                for r in self.rows}

    def test_mapping_rules(self):
        self.assertEqual(self.row_set(), {
            (33, 4274, "kill_first", 7777, 0, 3, 0),
            (34, 100, "avoid_cast", 0, 116, 0, 12),
            (34, 100, "dispel_priority", 0, 118, 1, 0),
            (34, 100, "interrupt", 0, 111, 0, 0),
            (34, 100, "interrupt", 0, 118, 0, 0),
            (34, 100, "interrupt", 0, 123, 0, 0),
            (34, 100, "interrupt", 0, 125, 0, 0),
            (48, 500, "dispel_priority", 0, 501, 2, 0),
        })

    def summon_reason(self, entry, summon):
        for drop in self.drops:
            if drop.entry == entry and drop.name == "summon %u" % summon:
                return drop.reason
        self.fail("no drop for summon %u of %u" % (summon, entry))

    def test_source_filters_and_reasons(self):
        reasons = {(drop.entry, drop.spell): drop.reason for drop in self.drops}
        self.assertIn("unverified", reasons[(100, 113)])
        self.assertIn("no entry in our client spell check", reasons[(100, 114)])
        self.assertIn("client DB2", reasons[(100, 115)])
        self.assertIn("instant", reasons[(100, 112)])
        self.assertIn("no row kind", reasons[(100, 117)])
        self.assertIn("severity-2 bar", reasons[(100, 119)])
        self.assertIn("no counter", reasons[(100, 120)])
        self.assertIn("no row kind", reasons[(100, 121)])
        self.assertIn("quest NPC", self.summon_reason(4829, 6729))
        self.assertIn("intro cameo", self.summon_reason(4274, 4275))
        self.assertIn("after Fenrus dies", self.summon_reason(4274, 4627))
        mapped_spells = {(row.boss_entry, row.spell_id) for row in self.rows}
        for dropped in ((100, 113), (100, 114), (100, 115), (100, 112), (100, 117), (100, 121)):
            self.assertNotIn(dropped, mapped_spells)

    def test_unknown_cast_time_is_not_a_cast_bar(self):
        # kCastUnknown is not a cast time: names.json (a known ms) or our `int` flag (a DB2-verified
        # kickable cast) keeps the row; with neither the row is dead and reported.
        reasons = {(drop.entry, drop.spell): drop.reason for drop in self.drops}
        self.assertIn("unknown", reasons[(100, 122)])
        self.assertIn("no client cast time", reasons[(100, 122)])
        self.assertIn("step-out", reasons[(100, 124)])
        self.assertIn("no client cast time", reasons[(100, 124)])
        # int says the cast has a bar, but ok.interrupt=nokick says the core cannot kick it.
        self.assertIn("no client cast time", reasons[(100, 126)])
        mapped_spells = {(row.boss_entry, row.spell_id) for row in self.rows}
        self.assertIn((100, 123), mapped_spells)
        self.assertIn((100, 125), mapped_spells)
        self.assertNotIn((100, 122), mapped_spells)
        self.assertNotIn((100, 124), mapped_spells)
        self.assertNotIn((100, 126), mapped_spells)

    def test_declared_counts_must_match_the_arrays(self):
        text = (FIXTURES / "DungeonTacticsData_stockade.cpp").read_text()
        broken = text.replace("kSpells_stockade_100, 16,", "kSpells_stockade_100, 15,")
        with tempfile.TemporaryDirectory() as tmp:
            path = pathlib.Path(tmp) / "DungeonTacticsData_stockade.cpp"
            path.write_text(broken)
            with self.assertRaises(ValueError):
                self.conv.load_dungeon(path)

    def test_report_lists_trash_for_the_plans(self):
        report = self.conv.render_report(self.rows, self.drops, self.dungeons)
        self.assertIn("Trash Caster (200)", report)
        self.assertIn("CcPriority and priority 5", report)
        self.assertNotIn("Test Boss (100) | 1 |", report)

    def test_converter_sql_is_an_exact_key_insert_ignore(self):
        sql = self.conv.render_sql(self.rows)
        live = strip_line_comments(sql).upper()
        self.assertNotIn("DELETE", live)
        self.assertIn("INSERT IGNORE INTO `AI_BOSS_TACTIC`", live)
        self.assertNotIn("ON DUPLICATE", live)
        columns, rows, updated = parse_upsert(sql)
        self.assertEqual(updated, [])
        self.assertEqual(set(PK) - set(columns), set())
        self.assertEqual(len(rows), 8)


class ShippedMigration(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.text = SHIPPED.read_text()
        cls.columns, cls.rows, cls.updated = parse_upsert(cls.text)

    def test_rows(self):
        got = {(r["map"], r["boss_entry"], r["kind"], r["target_entry"], r["spell_id"],
                r["priority"], r["param"]) for r in self.rows}
        self.assertEqual(got, {
            (33, 4275, "interrupt", 0, 7588, 0, 0),
            (34, 1717, "interrupt", 0, 421, 0, 0),
            (48, 4832, "dispel_priority", 0, 8399, 1, 0),
            (48, 4832, "interrupt", 0, 8399, 0, 0),
        })
        self.assertNotIn(7803, {r["spell_id"] for r in self.rows},
                         "Thundershock has no cast bar, so its interrupt row must not be written")
        self.assertEqual({r["map"] for r in self.rows}, {33, 34, 48})
        self.assertEqual({r["kind"] for r in self.rows}, {"interrupt", "dispel_priority"})

    def test_no_broad_delete(self):
        live = strip_line_comments(self.text).upper()
        for statement in ("DELETE", "TRUNCATE", "DROP ", "UPDATE `AI_BOSS_TACTIC`"):
            self.assertNotIn(statement, live)
        self.assertEqual(len(re.findall(r"INSERT\s+(?:IGNORE\s+)?INTO", live)), 1)
        self.assertIn("INSERT IGNORE INTO", live)

    def test_attribution_header(self):
        for needle in ("Karrz", "forever-bots", "b441bf74e0", "GPL-2.0", "used with permission",
                       "DungeonTacticsData_stockade.cpp", "DungeonTacticsData_sfk.cpp", "DungeonTacticsData_bfd.cpp"):
            self.assertIn(needle, self.text)

    def test_interrupts_are_kickable_casts(self):
        kickable = load_converter().load_kickable(BOSS_CSV)
        for row in self.rows:
            if row["kind"] != "interrupt":
                continue
            key = (SLUG[row["map"]], row["boss_entry"], row["spell_id"])
            self.assertIn(key, kickable, "no DB2-verified kickable cast for %s" % (key,))

    def test_every_row_is_a_client_present_forever_cast(self):
        facts = load_converter().load_spells(SPELLS)
        for row in self.rows:
            boss = row["comment"].split(":", 1)[0]
            fact = facts.get((ZONE[row["map"]], boss, row["spell_id"]))
            self.assertIsNotNone(fact, "no client fact for %s %s %u" % (
                ZONE[row["map"]], boss, row["spell_id"]))
            self.assertEqual(fact["exists"], "yes", fact)
            self.assertNotIn("no static evidence", fact["cast_on_forever"], fact)

    def test_insert_ignore_leaves_an_operator_row_alone(self):
        # A same-key operator row must survive untouched, and the second apply must change nothing.
        operator_key = (34, 1717, "interrupt", 0, 421, 0, 100)
        operator = dict(zip(PK, operator_key), priority=7, param=12.0, comment="operator row")
        table = {operator_key: dict(operator)}
        apply_upsert(self.text, table)
        self.assertEqual(table[operator_key], operator, "a same-key operator row was touched")
        self.assertEqual(len(table), len(self.rows))
        after_first = {key: dict(value) for key, value in table.items()}
        apply_upsert(self.text, table)
        self.assertEqual(table, after_first, "the second run changed the table")


if __name__ == "__main__":
    unittest.main()
