"""Guards the Naxxramas boss rows of forever/sql/world/2026_11_30_00_tortoisebots_boss_tactics_naxxramas.sql.

The loaders only count a refused row in the log, so this replays BossTacticTable::Add and BossStandTable::Add for every
row, checks the ids against ForeverCore's data, and keeps every listed encounter covered.

Id facts:
  * creature entries are ForeverCore's own world data (creature/creature_template): the eleven bosses, the summoned
    adds the rows name, and the Four Horsemen, which carry no dungeon-boss flag and therefore need a tactic row so the
    per-encounter fight switch sees them;
  * a spell id must be a cast the boss script makes on ForeverCore. forever/data/waterys/tactic-spells.csv records the
    client-DB2 spell data; a spell the script casts but the csv has no row for is listed in CORE_SCRIPT_ONLY with the
    script function that casts it. A spell marked absent in the csv is refused.
"""
import csv
import io
import math
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SQL = ROOT / "forever/sql/world/2026_11_30_00_tortoisebots_boss_tactics_naxxramas.sql"
SPELLS = ROOT / "forever/data/waterys/tactic-spells.csv"

MAP = 533
BOSSES = {
    15956: "Anub'Rekhan",
    15936: "Heigan the Unclean",
    16011: "Loatheb",
    16061: "Instructor Razuvious",
    16028: "Patchwerk",
    15932: "Gluth",
    15928: "Thaddius",
    15931: "Grobbulus",
    15989: "Sapphiron",
    15990: "Kel'Thuzad",
    16062: "Highlord Mograine",
    16063: "Sir Zeliek",
    16064: "Thane Korth'azz",
    16065: "Lady Blaumeux",
}
# The two constructs are not dungeon bosses in this world data; their linked_death rows are what the fight switch reads.
CONSTRUCTS = {15929: "Stalagg", 15930: "Feugen"}
ADD_TARGETS = {16573, 16698, 16286, 16360, 16427, 16428, 16429, 16441}
# Spells the ForeverCore Naxx scripts cast that forever/data/waterys/tactic-spells.csv has no client-DB2 row for. The
# report names them as unverified in the csv; the core script is the evidence that the cast exists.
CORE_SCRIPT_ONLY = {
    (16011, 29232),  # Loatheb: spell_loatheb.cpp SPELL_FUNGAL_CREEP
    (16011, 29234),  # Loatheb: spell_loatheb.cpp SPELL_SUMMON_SPORE
    (15989, 28524),  # Sapphiron: spell_sapphiron.cpp SPELL_FROST_BREATH
    (15936, 29350),  # Heigan: boss_heigan.cpp SPELL_PLAGUE_CLOUD
}
ROLES = {"tank", "melee", "ranged", "healer"}
MODE_WORDS = {
    "dispel_priority": {"", "now", "clear", "never"},
    "flee_on_aura": {"", "away", "to_tank"},
    "swap_on_aura": {""},
    "threat_successor": {"", "strict"},
    "tank_post": {"", "hold_spot"},
    "seek_aura": {""},
    "spread": {""},
    "kill_first": {""},
    "behind": {""},
    "interrupt": {""},
    "linked_death": {""},
}
TABLE_READ_KINDS = {"linked_death", "threat_successor"}
GATED_KINDS = {"linked_death", "threat_successor"}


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


class NaxxRows(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = SQL.read_text()
        cls.sql = _commentless(cls.raw)
        cls.tactics = insert_rows(cls.sql, "ai_boss_tactic")
        cls.stands = insert_rows(cls.sql, "ai_boss_stand")
        cls.spells = {}
        for row in csv.DictReader(io.StringIO(SPELLS.read_text())):
            cls.spells[(row["raid_or_dungeon"], row["boss"], int(row["spell_id"]))] = row

    def test_stand_statements_terminate(self):
        # A trailing comma with no following tuple leaves the INSERT unterminated;
        # the row parser below would silently accept it while MySQL rejects it.
        # (Matched on the comment-stripped text: real comments may hold ';'.)
        # Each INSERT must exist exactly once and end with ');', not a dangling comma.
        for table in ("ai_boss_stand", "ai_boss_tactic"):
            bodies = re.findall(r"INSERT INTO `%s`.*?VALUES\s*(.*?);" % table, self.sql, re.S)
            self.assertEqual(len(bodies), 1, "expected one %s INSERT" % table)
            self.assertFalse(re.search(r",\s*$", bodies[0].strip()),
                             "%s INSERT ends with a dangling comma" % table)

    def test_idempotent_map(self):
        self.assertEqual(deleted_maps(self.sql, "ai_boss_tactic"), {MAP})
        self.assertEqual(deleted_maps(self.sql, "ai_boss_stand"), {MAP})
        self.assertTrue(self.tactics)
        self.assertTrue(self.stands)

    def test_every_listed_boss_is_covered(self):
        covered = {int(r["boss_entry"]) for r in self.tactics} | {int(r["boss_entry"]) for r in self.stands}
        for entry, name in {**BOSSES, **CONSTRUCTS}.items():
            self.assertIn(entry, covered, "%s %u has no row" % (name, entry))
        # The four horsemen and the two constructs carry no dungeon-boss flag: their tactic rows are what arms the fight.
        tactic_entries = {int(r["boss_entry"]) for r in self.tactics}
        for entry in (16062, 16063, 16064, 16065, 15929, 15930):
            self.assertIn(entry, tactic_entries)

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
            # Column limits of ai_boss_tactic (2026_11_20_00_tortoisebots_plans.sql): a comment past
            # varchar(255) fails the whole tactic INSERT under strict SQL mode, after the DELETEs.
            self.assertLessEqual(len(row.get("comment", "")), 255, row)
            self.assertLessEqual(len(row.get("burn_order", "")), 96, row)
            self.assertIn(kind, MODE_WORDS, row)
            self.assertIn(mode, MODE_WORDS[kind], row)
            self.assertLessEqual(hp_min, hp_max, row)
            self.assertLessEqual(hp_max, 100, row)
            if kind in GATED_KINDS:
                self.assertEqual((hp_min, hp_max), (0, 100), row)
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
                self.assertTrue(5.0 <= param <= 30.0, row)
            elif kind == "threat_successor":
                self.assertEqual(target, 0, row)
            elif kind == "linked_death":
                self.assertGreater(target, 0, row)
                self.assertTrue(0.0 < param <= 100.0, row)
                self.assertGreater(window, 0.0, row)
            elif kind == "seek_aura":
                self.assertGreater(target, 0, row)
                self.assertGreater(spell, 0, row)
                self.assertGreater(cycle_spell, 0, row)
                self.assertGreater(cycle_s, 0.0, row)
                self.assertGreater(window, 0.0, row)
                self.assertLess(window, cycle_s, row)
                self.assertTrue(0.0 < param <= 10.0, row)
                self.assertNotEqual(spot, (0.0, 0.0, 0.0), row)
            elif kind == "tank_post":
                self.assertGreater(target, 0, row)
                self.assertNotEqual(spot, (0.0, 0.0, 0.0), row)
                self.assertTrue(5.0 <= param <= 100.0, row)
                self.assertTrue(10.0 <= window <= 120.0, row)
                self.assertLessEqual(healers, 4, row)
            if kind not in ("seek_aura", "tank_post"):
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
            if (boss, spell) in CORE_SCRIPT_ONLY:
                continue
            name = BOSSES.get(boss) or CONSTRUCTS.get(boss)
            fact = self.spells.get(("Naxxramas", name, spell))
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
            self.assertIn(role, ROLES, row)
            self.assertGreater(ar, 0.0, row)
            self.assertIn(side, (0, 1), row)
            self.assertTrue(1 <= slots <= 8, row)
            self.assertLessEqual(len(row.get("comment", "")), 255, row)
            self.assertLessEqual(len(row.get("window_signal", "")), 24, row)
            if row["window_signal"] == "stopped_no_target":
                self.assertGreater(int(row["window_spell"]), 0, row)
                self.assertGreater(int(row["aura"]), 0, row)
            key = (map_id, boss, anchor, role, int(row["window_spell"]), side, seq)
            self.assertNotIn(key, keys, "duplicate stand key %s" % (key,))
            keys.add(key)
            have = anchors.setdefault((map_id, boss, anchor), (ax, ay, ar))
            self.assertEqual(have, (ax, ay, ar), "anchor %s disagrees with its first row" % (key,))
            self.assertLessEqual(math.hypot(x - ax, y - ay), 60.0, "seat %s is beyond the anchor's room" % (key,))

    def test_four_horsemen_marks_are_never_dispelled(self):
        marks = {16062: 28834, 16063: 28835, 16064: 28832, 16065: 28833}
        for boss, spell in marks.items():
            rows = [r for r in self.tactics if int(r["boss_entry"]) == boss and int(r["spell_id"]) == spell]
            self.assertEqual(len(rows), 1, (boss, spell))
            self.assertEqual(rows[0]["kind"], "dispel_priority")
            self.assertEqual(rows[0]["tactic_mode"], "never")

    def test_constructs_die_together(self):
        pairs = {}
        for row in self.tactics:
            if row["kind"] == "linked_death":
                pairs[int(row["boss_entry"])] = row
        self.assertEqual(set(pairs), {15929, 15930})
        self.assertEqual(int(pairs[15929]["target_entry"]), 15930)
        self.assertEqual(int(pairs[15930]["target_entry"]), 15929)
        for row in pairs.values():
            self.assertEqual(row["burn_order"], "%s,%s" % (row["boss_entry"], row["target_entry"]))

    def test_boss_rules(self):
        def has(boss, kind, **match):
            for row in self.tactics:
                if int(row["boss_entry"]) != boss or row["kind"] != kind:
                    continue
                if all(str(row[column]) == str(value) for column, value in match.items()):
                    return True
            return False

        # Anub'Rekhan: the summoned guard dies first, the scarabs after it.
        self.assertTrue(has(15956, "kill_first", target_entry="16573", priority="1"))
        self.assertTrue(has(15956, "kill_first", target_entry="16698", priority="3"))
        # Loatheb: the spore is killed and the raid gathers on it for the Fungal Creep aura. The gather owns the
        # bot until the aura lands: stand rows must not fire mid-gather (the row's own arrival test goes quiet
        # within 5 yd of the spore, exactly when unconditional stand rows would walk the bot off the cloud).
        self.assertTrue(has(16011, "kill_first", target_entry="16286"))
        self.assertTrue(has(16011, "seek_aura", target_entry="16286", spell_id="29232"))
        # Patchwerk: off-tank threat cap and a soak post beside the main tank.
        self.assertTrue(has(16028, "threat_successor"))
        self.assertTrue(has(16028, "tank_post", target_entry="16028", priority="1"))
        # Gluth: chow first, then the five-stack Mortal Wound swap.
        self.assertTrue(has(15932, "kill_first", target_entry="16360"))
        self.assertTrue(has(15932, "swap_on_aura", spell_id="25646", priority="5"))
        # Grobbulus: stay out of the front cone and run the injection clear.
        self.assertTrue(has(15931, "behind"))
        self.assertTrue(has(15931, "flee_on_aura", spell_id="28169"))
        # Sapphiron: interrupt the air-phase drain and keep the ranged spread.
        self.assertTrue(has(15989, "interrupt", spell_id="28542"))
        self.assertTrue(has(15989, "spread"))
        # Kel'Thuzad: the four add types are ordered and the Frost Blast carrier runs clear.
        self.assertTrue(has(16427, "kill_first", priority="1"))
        self.assertTrue(has(16429, "kill_first", priority="2"))
        self.assertTrue(has(16428, "kill_first", priority="3"))
        self.assertTrue(has(16441, "kill_first", priority="4"))
        self.assertTrue(has(15990, "flee_on_aura", spell_id="27808"))
        # The spread row is written for Frost Blast carriers and Detonate Mana victims (ranged/healer spacing);
        # melee never spread by it (the trigger and action refuse melee: spreading would pull them out of attack
        # range and oscillate against melee reach every tick).
        self.assertTrue(has(15990, "spread"))
        def stand(boss, role, **match):
            for row in self.stands:
                if int(row["boss_entry"]) != boss or row["role"] != role:
                    continue
                if all(str(row[column]) == str(value) for column, value in match.items()):
                    return True
            return False

        # Kel'Thuzad: no per-boss Guardian tank stand row (a tank seat only ever
        # selects its current victim at melee range, so it could only pick KT's own tank);
        # the Guardian add gets a tank_post post instead.
        self.assertTrue(has(15990, "tank_post", target_entry="16441", priority="1", param="65", hp_min="0", hp_max="40"))
        # Guardians spawn below 40% (classic_boss_kelthuzad.cpp: the Guardian summon starts at 40%):
        # above that no post record exists, so FindTankPostHealDuty assigns nobody.
        self.assertFalse(has(15990, "tank_post", target_entry="16441", hp_min="0", hp_max="100"))
        # The Guardian tank fights ~50 yd from the KT healer seats, so the post
        # carries its own healers (hold_spot + within-30-yd post healers).
        self.assertTrue(has(15990, "tank_post", target_entry="16441", healers="2"))

        # Heigan: NO dance stand seats. The dance teleports Heigan onto the platform and
        # casts Plague Cloud there, so platform seats would hold casters inside the cloud;
        # the dance movement (safe sections + suppression) already positions the raid.
        self.assertFalse(stand(15936, "healer"))
        self.assertFalse(stand(15936, "ranged"))
        # Sapphiron: NO fixed hide seats. Cover must come from actual iceblock positions
        # (sapphiron hide action computes it live); fixed coordinates cannot verify it.
        self.assertFalse(stand(15989, "ranged"))
        self.assertFalse(stand(15989, "healer"))
        self.assertFalse(stand(15989, "melee"))
        # Thaddius: NO polarity side seats (charge-unaware geometric assignment would
        # keep opposite charges together after a polarity change); only the tank centre.
        self.assertEqual({r["role"] for r in self.stands if int(r["boss_entry"]) == 15928},
                         {"tank"})
        # Loatheb: the tank walks the boss 43.7 yd, past anchor 1's 12-yd radius, so the
        # four seats are repeated on anchor 2 at the destination (2877.57, -3967.00).
        for role in ("tank", "ranged", "healer", "melee"):
            self.assertTrue(stand(16011, role, anchor="2", anchor_x="2877.57", anchor_y="-3967.00"),
                            "no destination anchor for Loatheb %s" % role)
        # Kel'Thuzad: NO melee stand seat. The melee seat stood 8.3 yd from the tank seat while the encounter
        # requires 10-yd spreading: spread (ACTION_EMERGENCY+1) would push the melee bot out and stand
        # (ACTION_EMERGENCY) would pull it straight back, oscillating forever. Melee stay on the boss through
        # the ordinary tank-victim rule instead of a fixed seat.
        self.assertFalse(stand(15990, "melee"))
        # Kel'Thuzad: two slots per point (20 and 29 yd out), so no valid seat strands a
        # bot outside a 30-yd caster range of a boss held at the anchor.
        for row in self.stands:
            if int(row["boss_entry"]) == 15990 and row["role"] in ("ranged", "healer"):
                self.assertLessEqual(int(row["slots"]), 2,
                                     "KT seat row holds bots past spell range: %s" % (row,))
        # Seats must stay in range: every ranged/healer slot sits within 35 yd of
        # its anchor (a 30-yd caster range plus slack for a boss anywhere in the disk).
        import math as _math
        for row in self.stands:
            if row["role"] not in ("ranged", "healer"):
                continue
            ax, ay = float(row["anchor_x"]), float(row["anchor_y"])
            dx, dy = float(row["x"]) - ax, float(row["y"]) - ay
            length = _math.hypot(dx, dy) or 1.0
            for k in range(int(row["slots"])):
                dist = _math.hypot(dx + dx / length * 9.0 * k, dy + dy / length * 9.0 * k)
                self.assertLessEqual(dist, 35.0,
                    "seat %d of %s %s is %.1f yd from its anchor (out of caster range)" % (
                        k, row["boss_entry"], row["role"], dist))
        # Melee seats are single-slot points at melee reach: a multi-slot melee
        # line expands 9 yd per slot and strands bots out of melee range (the mover
        # holds them there at emergency priority with no range escape).
        for row in self.stands:
            if row["role"] == "melee":
                self.assertEqual(int(row["slots"]), 1,
                    "melee row %s holds %s seats" % (row, row["slots"]))
        # Anub'Rekhan: the boss does not move for Locust Swarm, so no seat may sit on
        # the anchor (it would hold bots inside the swarm): seats stand off it.
        for row in self.stands:
            if int(row["boss_entry"]) == 15956 and int(row["anchor"]) == 1:
                self.assertGreater(abs(float(row["x"]) - float(row["anchor_x"])), 0.5,
                    "Anub seat on the unmoving boss: %s" % (row,))
        # Four Horsemen: NO corner stand seats. Spawn-anchored seats go stale the moment a
        # tank drags a horseman to a real corner (8-yd anchor window), and while the bosses
        # pile at the spawn the unconditional seats pin tanks inside overlapping mark areas.
        # The rotation listener owns corners off the live horsemen instead.
        for boss in (16062, 16063, 16064, 16065):
            roles = {r["role"] for r in self.stands if int(r["boss_entry"]) == boss}
            self.assertEqual(roles, set(), boss)


if __name__ == "__main__":
    unittest.main()
