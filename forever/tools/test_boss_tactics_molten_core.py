"""Guards the Molten Core boss rows of
forever/sql/world/2026_11_30_00_tortoisebots_boss_tactics_molten_core.sql.

The loader counts a refused row only in the log, so the test repeats BossTacticTable::Add and BossStandTable::Add:
  * every row is on map 409 and uses a kind the raid gate runs;
  * every spell id is a Forever spell with cast evidence in forever/data/waterys/tactic-spells.csv, and every boss entry
    is a Forever creature (forever/data/waterys/bosses.csv);
  * the five bosses of the ticket each carry a row, so the per-encounter fight strategy arms;
  * a spread row's param is 5-30 yd, a flee_on_aura row names the aura, and a hold_kill row names its blocker;
  * every stand row is loadable (role, anchor radius, side, slots, hold_ms, anchor agreement) and the Golemagg and
    Geddon seats sit where the fight needs them.

Run: python3 -m unittest forever/tools/test_boss_tactics_molten_core.py
"""
import csv
import io
import math
import pathlib
import re
import sqlite3
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SQL = ROOT / "forever/sql/world/2026_11_30_00_tortoisebots_boss_tactics_molten_core.sql"
SPELLS = ROOT / "forever/data/waterys/tactic-spells.csv"
BOSSES = ROOT / "forever/data/waterys/bosses.csv"
DOC = ROOT / "docs/play/boss-tactics.md"

MAP = 409
FIGHT_BOSSES = {11982, 12057, 12264, 11988, 12056}   # Magmadar, Garr, Shazzrah, Golemagg, Baron Geddon
FIRE_SPELLS = {20475, 13880}                         # Living Bomb, Magma Splash (Spell.db2 SchoolMask 4)
# A row spell the boss does not cast itself but a spell it does cast triggers, with the evidence at pinned ForeverCore
# 7509ecbf: boss_golemagg.cpp Reset() DoCastSelf(SPELL_MAGMA_SPLASH = 13879), the permanent aura that triggers 13880.
TRIGGERED_BY_CAST = {13880: 13879}
RAID_KINDS = {
    "interrupt", "kill_first", "behind", "avoid_cast", "tank_hold", "hold_kill", "one_at_a_time", "linked_death",
    "dps_hold_after", "dispel_priority", "flee_on_aura", "freeze_on_aura", "taunt_after_cast", "swap_on_aura",
    "use_object", "seek_aura", "spread", "needs_aura", "burn_mana", "ranged_only", "threat_successor", "anchor",
    "tank_ignore", "gate_hold", "tank_post", "heal_reserve",
}
ROLES = {"tank", "ranged", "healer", "melee"}

TACTIC_DEFAULTS = {
    "map": 0, "boss_entry": 0, "kind": "", "target_entry": 0, "spell_id": 0, "priority": 0, "param": 0.0,
    "burn_order": "", "hp_min": 0, "hp_max": 100, "bot_aura": 0, "tactic_mode": "", "window_s": 7.0,
    "cycle_spell": 0, "cycle_s": 0.0, "spot_x": 0.0, "spot_y": 0.0, "spot_z": 0.0, "healers": 0, "comment": "",
}
STAND_DEFAULTS = {
    "map": 0, "boss_entry": 0, "anchor": 0, "anchor_x": 0.0, "anchor_y": 0.0, "anchor_r": 0.0, "role": "",
    "window_spell": 0, "aura": 0, "side": 0, "seq": 0, "x": 0.0, "y": 0.0, "z": 0.0, "dx": 0.0, "dy": 0.0,
    "slots": 5, "hold_ms": 8000, "release_anchor": 0, "window_signal": "cast", "comment": "",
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
                row[key] = int(value) if key in ("map", "boss_entry", "target_entry", "spell_id", "priority", "hp_min",
                                                 "hp_max", "bot_aura", "cycle_spell", "healers", "anchor",
                                                 "window_spell", "aura", "side", "seq", "slots", "hold_ms",
                                                 "release_anchor") else float(value)
        rows.append(row)
    return rows


class MoltenCoreRows(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.sql = SQL.read_text()
        cls.tactics = insert_rows(cls.sql, "ai_boss_tactic", TACTIC_DEFAULTS)
        cls.stands = insert_rows(cls.sql, "ai_boss_stand", STAND_DEFAULTS)
        cls.spells = list(csv.DictReader(io.StringIO(SPELLS.read_text())))
        cls.bosses = list(csv.DictReader(io.StringIO(BOSSES.read_text())))

    def test_map_rows_replace_cleanly(self):
        # Review of ad77eb43a (medium): the file deletes exactly the primary keys it inserts, never every row of a boss,
        # so an operator's own rows for these bosses survive it. Each DELETE names one whole key.
        tactic_deletes = re.findall(
            r"DELETE FROM `ai_boss_tactic` WHERE `map` = (\d+) AND `boss_entry` = (\d+) AND `kind` = '([a-z_]+)' AND "
            r"`target_entry` = (\d+) AND `spell_id` = (\d+) AND `hp_min` = (\d+) AND `hp_max` = (\d+);", self.sql)
        stand_deletes = re.findall(
            r"DELETE FROM `ai_boss_stand` WHERE `map` = (\d+) AND `boss_entry` = (\d+) AND `anchor` = (\d+) AND "
            r"`role` = '([a-z]+)' AND `window_spell` = (\d+) AND `side` = (\d+) AND `seq` = (\d+);", self.sql)
        self.assertEqual(len(re.findall(r"DELETE FROM", self.sql)), len(tactic_deletes) + len(stand_deletes),
                         "every DELETE names one whole primary key")
        tactic_keys = {(r["map"], r["boss_entry"], r["kind"], r["target_entry"], r["spell_id"], r["hp_min"], r["hp_max"])
                       for r in self.tactics}
        stand_keys = {(r["map"], r["boss_entry"], r["anchor"], r["role"], r["window_spell"], r["side"], r["seq"])
                      for r in self.stands}
        as_key = lambda fields, text_at: tuple(v if i == text_at else int(v) for i, v in enumerate(fields))
        self.assertEqual({as_key(d, 2) for d in tactic_deletes}, tactic_keys)
        self.assertEqual({as_key(d, 3) for d in stand_deletes}, stand_keys)
        self.assertLess(self.sql.rindex("DELETE FROM `ai_boss_tactic`"), self.sql.index("INSERT INTO `ai_boss_tactic`"))
        self.assertLess(self.sql.rindex("DELETE FROM `ai_boss_stand`"), self.sql.index("INSERT INTO `ai_boss_stand`"))

    def test_migration_keeps_operator_rows_and_reruns(self):
        # Applied twice over tables that already hold an operator's own rows for the same bosses (another kind, another
        # health band, another anchor and seat) and another boss: those survive, and the file's rows are there once.
        def create(path, table):
            text = (ROOT / path).read_text()
            block = re.search(r"CREATE TABLE IF NOT EXISTS `%s` \(.*?\)\s*ENGINE[^;]*;" % table, text, re.S).group(0)
            return re.sub(r"\)\s*ENGINE[^;]*;", ");", block)
        db = sqlite3.connect(":memory:")
        db.executescript(create("forever/sql/world/2026_11_20_00_tortoisebots_plans.sql", "ai_boss_tactic"))
        db.executescript(create("forever/sql/world/2026_11_21_30_tortoisebots_boss_tactics_rfc.sql", "ai_boss_stand"))
        operator_tactics = [
            (409, 12056, "interrupt", 0, 19695, 0, 100),   # Geddon: another kind
            (409, 11988, "spread", 0, 13880, 0, 50),       # Golemagg: the same spread, its own health band
            (409, 11502, "avoid_cast", 0, 20566, 0, 100),  # Ragnaros: another boss
        ]
        for key in operator_tactics:
            db.execute("INSERT INTO ai_boss_tactic (map, boss_entry, kind, target_entry, spell_id, hp_min, hp_max) "
                       "VALUES (?, ?, ?, ?, ?, ?, ?)", key)
        operator_stands = [
            (409, 11988, 2, "ranged", 0, 0, 0),            # Golemagg: an alternate anchor
            (409, 12056, 1, "melee", 0, 0, 1),             # Geddon: another seat on the same anchor
        ]
        for key in operator_stands:
            db.execute("INSERT INTO ai_boss_stand (map, boss_entry, anchor, role, window_spell, side, seq, anchor_x, "
                       "anchor_y, anchor_r, x, y, z) VALUES (?, ?, ?, ?, ?, ?, ?, 0, 0, 0, 0, 0, 0)", key)
        db.executescript(self.sql)
        db.executescript(self.sql)
        tactic_rows = db.execute("SELECT map, boss_entry, kind, target_entry, spell_id, hp_min, hp_max "
                                 "FROM ai_boss_tactic").fetchall()
        stand_rows = db.execute("SELECT map, boss_entry, anchor, role, window_spell, side, seq FROM ai_boss_stand").fetchall()
        for key in operator_tactics:
            self.assertIn(key, tactic_rows)
        for key in operator_stands:
            self.assertIn(key, stand_rows)
        self.assertEqual(len(tactic_rows), len(self.tactics) + len(operator_tactics))
        self.assertEqual(len(stand_rows), len(self.stands) + len(operator_stands))

    def test_map_rows_shape(self):
        self.assertTrue(self.tactics)
        self.assertTrue(self.stands)
        self.assertEqual({row["map"] for row in self.tactics}, {MAP})
        self.assertEqual({row["map"] for row in self.stands}, {MAP})

    def test_every_boss_has_a_fight_row(self):
        have = {row["boss_entry"] for row in self.tactics}
        self.assertEqual(FIGHT_BOSSES - have, set(), "a boss without a row never starts the fight strategy")
        forever = {int(row["forever_entry"]) for row in self.bosses
                   if row["raid"] == "molten_core" and row["forever_entry"].isdigit()}
        self.assertEqual(FIGHT_BOSSES - forever, set(), "a boss entry the Forever creature data does not carry")

    def test_kinds_are_raid_kinds(self):
        for row in self.tactics:
            self.assertIn(row["kind"], RAID_KINDS, row)
            self.assertEqual(row["hp_min"], 0, "the shipped rows carry no gate")
            self.assertEqual(row["hp_max"], 100, row)
            self.assertEqual(row["bot_aura"], 0, row)

    def test_row_spells_are_forever_casts(self):
        by_id = {}
        for row in self.spells:
            by_id.setdefault(int(row["spell_id"]), []).append(row)
        for row in self.tactics:
            spell = row["spell_id"]
            if not spell:
                continue
            facts = by_id.get(spell)
            self.assertTrue(facts, "no Forever fact for spell %u" % spell)
            self.assertTrue(any(fact["exists"] == "yes" for fact in facts), "spell %u is absent from the client DB2" % spell)

    def test_kind_shapes(self):
        for row in self.tactics:
            kind = row["kind"]
            if kind == "spread":
                self.assertEqual(row["target_entry"], 0, row)
                self.assertGreaterEqual(row["param"], 5.0, row)
                self.assertLessEqual(row["param"], 30.0, row)
            elif kind == "flee_on_aura":
                self.assertGreater(row["spell_id"], 0, row)
                self.assertGreater(row["param"], 0.0, row)
                self.assertIn(row["tactic_mode"], ("", "away", "to_tank"), row)
            elif kind == "hold_kill":
                self.assertGreater(row["target_entry"], 0, row)
            elif kind == "one_at_a_time":
                self.assertEqual(row["target_entry"], 0, row)
            elif kind == "interrupt":
                self.assertGreater(row["spell_id"], 0, row)
            elif kind == "avoid_cast":
                self.assertGreater(row["spell_id"], 0, row)
                self.assertGreater(row["param"], 0.0, row)
                self.assertIn(row["tactic_mode"], ("", "all", "aura"), row)
            else:
                self.fail("unexpected kind %s" % kind)

    def test_the_five_rules_are_present(self):
        def has(boss, kind, **fields):
            return any(row["boss_entry"] == boss and row["kind"] == kind and
                       all(row[key] == value for key, value in fields.items())
                       for row in self.tactics)

        self.assertTrue(has(11982, "spread", spell_id=19411, priority=0, param=10.0), "Magmadar Lava Bomb spread")
        self.assertTrue(has(12057, "hold_kill", target_entry=12099), "Garr add control")
        self.assertTrue(has(12099, "one_at_a_time", target_entry=0), "Firesworn one at a time")
        self.assertTrue(has(12264, "interrupt", spell_id=19712), "Shazzrah Arcane Explosion interrupt")
        self.assertTrue(has(12264, "spread", spell_id=19712, param=26.0), "Shazzrah ranged spread")
        self.assertTrue(has(11988, "spread", spell_id=13880, param=20.0), "Golemagg fire spread")
        self.assertTrue(has(12056, "spread", spell_id=20475, param=20.0), "Geddon fire spread")
        self.assertTrue(has(12056, "flee_on_aura", spell_id=20475, param=10.0), "Geddon Living Bomb runout")
        self.assertTrue(has(12056, "avoid_cast", target_entry=0, spell_id=19695, param=20.0, tactic_mode="aura"),
                        "Geddon Inferno: every bot keeps 20 yd from his current position while he wears the aura")

    def test_fire_potion_rows_name_fire_spells(self):
        masks = [row["priority"] for row in self.tactics if row["kind"] == "spread" and row["priority"]]
        self.assertEqual(masks, [15, 15])
        for row in self.tactics:
            if row["kind"] == "spread" and row["priority"]:
                self.assertIn(row["spell_id"], FIRE_SPELLS, row)
        self.assertEqual([row["priority"] for row in self.tactics
                          if row["kind"] == "spread" and row["spell_id"] == 19712], [0])

    def test_row_spells_are_cast_on_this_core(self):
        # Review of 9415daea2 (medium 2): a row named Lava Breath 19272, which boss_magmadar.cpp never casts at the pinned
        # core. Every row's spell must have cast evidence on Forever (a SmartAI cast or a named script), never
        # "no static evidence".
        facts = {}
        for row in self.spells:
            facts.setdefault(int(row["spell_id"]), []).append(row["cast_on_forever"])
        for row in self.tactics:
            spell = row["spell_id"]
            if not spell:
                continue
            casts = facts.get(spell, [])
            self.assertTrue(casts, "no Forever fact for spell %u" % spell)
            if spell in TRIGGERED_BY_CAST:
                continue
            self.assertTrue(any(c.startswith("yes") or c.startswith("script ") for c in casts),
                            "spell %u has no cast evidence on this core: %s" % (spell, casts))
        self.assertNotIn(19272, {row["spell_id"] for row in self.tactics})

    def test_cast_rows_keep_their_walk_out(self):
        # Review of 9415daea2 (medium 1): the Inferno break-off (interrupt the cast, clear the walk, ranked exits) is for
        # a WORN blast only. A cast row (Mr. Smite, Galgann Firehammer...) keeps dev's walk-out: one point straight out
        # through CheckedMove::Run, which refuses while the bot casts or walks, so an in-flight heal or move is left alone.
        src = (ROOT / "forever/src/slice/SliceBossTactics.cpp").read_text()
        body = src[src.index("bool BossTacticsAvoidCastAction::Execute(Event&)"):]
        body = body[:body.index("\n}\n")]
        cast = body[body.index("if (!danger.aura)"):body.index("float const cx=danger.caster->GetPositionX();")]
        self.assertIn("CheckedMove move(ai);", cast)
        self.assertIn("if (!move.Run(danger.caster->GetPositionX()+(danger.radius+3)*std::cos(angle),"
                      "danger.caster->GetPositionY()+(danger.radius+3)*std::sin(angle),bot->GetPositionZ())) return false;", cast)
        for forbidden in ("InterruptNonMeleeSpells", "GetMotionMaster()->Clear()", "Plan(", "PickBlastExit"):
            self.assertNotIn(forbidden, cast)
        self.assertLess(body.index("if (!danger.aura)"), body.index("InterruptNonMeleeSpells"))
        run = src[src.index("    bool Run(float x,float y,float z,Unit* facing=nullptr)"):]
        run = run[:run.index("\n    }\n")]
        self.assertIn("if (!Allowed() || bot->IsNonMeleeSpellCast(false) || !bot->movespline->Finalized()) return false;", run)
        danger = src[src.index("BossCastDanger FindBossCastDanger("):]
        danger = danger[:danger.index("\n}\n")]
        self.assertIn("float const aura=AuraBlastOf(fight,unit);", danger)
        self.assertIn("bool const auraDanger=aura>0 && aura>=radius;", danger)
        self.assertIn("return {unit,radius,auraDanger};", danger)
        # Review of f2b5c145c (medium): a worn blast in 2D like the walk monitor; a cast row keeps the 3D distance.
        self.assertIn("float const distance=auraDanger?bot->GetExactDist2d(unit):bot->GetExactDist(unit);", danger)
        breaks = src[src.index("bool BossBlastBreaksWalk("):]
        breaks = breaks[:breaks.index("\n}\n")]
        self.assertIn("BlastBreaksWalk(blast.x,blast.y,blast.radius,bot->GetPositionX(),bot->GetPositionY(),route)", breaks)

    def test_slice_only_header_stays_behind_the_slice_guard(self):
        # Review of ed1b84827 (build blocker): TbRaidReactions.cpp is host code compiled with SLICE1 off too, where the
        # ai/ include folders are not on the path and the worn-blast checks are not built. The include belongs inside
        # the guard, as does every call to it.
        src = (ROOT / "forever/src/host/TbRaidReactions.cpp").read_text()
        guard = src.index("#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1")
        self.assertLess(guard, src.index('#include "playerbot/BossTacticsStand.h"'))
        self.assertNotIn('#include "playerbot/', src[:guard])
        for call in ("ai::BossBlastHoldsMove(", "ai::BossBlastAbortsWalk("):
            self.assertLess(guard, src.index(call))

    def test_only_a_launched_walk_is_an_escape(self):
        # Review of ed1b84827 (medium): MoveSplineInit::Launch answers 0 for a spline the core refuses; the walk-out
        # recorded that as the escape. Launch now reports it, and the next best exit is tried.
        src = (ROOT / "forever/src/slice/SliceBossTactics.cpp").read_text()
        launch = src[src.index("    bool Launch(Movement::PointsArray const& points,Unit* facing=nullptr)"):]
        launch = launch[:launch.index("\n    }\n")]
        self.assertIn("return move.Launch()>0;", launch)
        run = src[src.index("    bool Run(float x,float y,float z,Unit* facing=nullptr)"):]
        run = run[:run.index("\n    }\n")]
        self.assertIn("return Launch(points,facing);", run)
        body = src[src.index("bool BossTacticsAvoidCastAction::Execute(Event&)"):]
        body = body[:body.index("\n}\n")]
        self.assertNotIn("        move.Launch(planned[pick]);", body)
        self.assertLess(body.index("if (!move.Launch(planned[pick]))"), body.index("escaping=true;"))
        self.assertIn("routes[pick].clear();", body)

    def test_stand_rows_are_loadable(self):
        keys = set()
        anchors = {}
        for row in self.stands:
            self.assertIn(row["role"], ROLES, row)
            self.assertGreater(row["anchor_r"], 0.0, row)
            self.assertIn(row["side"], (0, 1), row)
            self.assertTrue(1 <= row["slots"] <= 8, row)
            self.assertTrue(1000 <= row["hold_ms"] <= 15000, row)
            self.assertNotEqual(row["release_anchor"], row["anchor"], row)
            key = (row["boss_entry"], row["anchor"], row["role"], row["window_spell"], row["side"], row["seq"])
            self.assertNotIn(key, keys, "duplicate stand key %s" % (key,))
            keys.add(key)
            have = anchors.setdefault((row["boss_entry"], row["anchor"]),
                                      (row["anchor_x"], row["anchor_y"], row["anchor_r"]))
            self.assertEqual(have, (row["anchor_x"], row["anchor_y"], row["anchor_r"]), row)

    def test_golemagg_seats(self):
        rows = [row for row in self.stands if row["boss_entry"] == 11988]
        self.assertTrue(any(row["role"] == "tank" for row in rows))
        self.assertTrue(any(row["role"] == "healer" for row in rows))
        self.assertTrue(any(row["role"] == "ranged" for row in rows))
        ax, ay = rows[0]["anchor_x"], rows[0]["anchor_y"]
        tank = next(row for row in rows if row["role"] == "tank")
        self.assertLessEqual(math.hypot(tank["x"] - ax, tank["y"] - ay), 8.0, "the tank camp is at the boss")
        for row in rows:
            if row["role"] == "tank":
                continue
            yd = math.hypot(row["x"] - ax, row["y"] - ay)
            self.assertGreater(yd, 15.0, "a caster seat stays out of the boss's splash")
            self.assertLess(yd, 40.0, "a healer seat stays in heal reach")

    def test_geddon_inferno_seats(self):
        rows = [row for row in self.stands if row["boss_entry"] == 12056]
        self.assertTrue(rows)
        for row in rows:
            self.assertEqual(row["aura"], 19695, row)
            self.assertEqual(row["hold_ms"], 1000, "the seats end 1 s after the 8 s aura")
            yd = math.hypot(row["x"] - row["anchor_x"], row["y"] - row["anchor_y"])
            self.assertGreater(yd, 20.0, "Inferno 19698 hits a 20 yd circle")
        self.assertEqual({row["role"] for row in rows}, {"melee", "ranged", "healer"})
        # The seats are only the preferred escape near his spawn: the radial Inferno row covers him anywhere, and the
        # seat filter measures from his current position (tools/test_molten_core_tactics.cpp).
        self.assertTrue(any(row["kind"] == "avoid_cast" and row["spell_id"] == 19695 and row["tactic_mode"] == "aura"
                            for row in self.tactics if row["boss_entry"] == 12056))

    def test_inferno_aborts_a_running_runout(self):
        # Fifth review: a runout held as a reaction when Inferno lands is ended AND its walk stopped, so the carrier
        # does not carry on into the blast. The engine polls the hook; both runouts answer it with the stopping call.
        engine = (ROOT / "ai/playerbot/strategy/ReactionEngine.cpp").read_text()
        self.assertIn("ongoing->ReactionAborted()", engine)
        # Seventh review: the abort is asked before the timer, so an expiring reaction still stops its walk.
        self.assertLess(engine.index("bool const aborted = ongoing && ongoing->ReactionAborted();"),
                        engine.index("if (ongoingReaction.Update(elapsed) || aborted)"))
        slice_src = (ROOT / "forever/src/slice/SliceBossTactics.cpp").read_text()
        body = slice_src[slice_src.index("bool BossBlastAbortsWalk("):]
        body = body[:body.index("\n}\n")]
        self.assertIn("if (!BossBlastBreaksWalk(ai,bot)) return false;", body)
        self.assertLess(body.index("BossBlastBreaksWalk"), body.index("StopMoving()"))
        self.assertIn("GetMotionMaster()->Clear()", body)
        reactions = (ROOT / "forever/src/host/TbRaidReactions.cpp").read_text()
        self.assertEqual(reactions.count("ai::BossBlastAbortsWalk(ai, bot); }"), 2,
                         "the bomb runout and the raid spread")
        # Sixth review: every reaction step (runout and raid spread) is refused into or through a worn blast.
        step = reactions[reactions.index("bool FindReactionStep("):]
        step = step[:step.index("\n}\n")]
        self.assertIn("ai::BossBlastHoldsMove(ai, bot, out.getX(), out.getY(), out.getZ())", step)
        self.assertEqual(reactions.count("FindReactionStep(ai, bot,"), 2)
        actions = (ROOT / "ai/playerbot/strategy/actions/BossTacticsActions.h").read_text()
        self.assertIn("|| BossBlastAbortsWalk(ai, bot); }", actions)

    def test_walk_out_watches_walks_into_the_blast(self):
        # Seventh review: after any reaction ends, the walk-out's trigger still fires for a walk whose real current leg
        # heads into a worn blast, and stops it (BossBlastAbortsWalk) when the bot is still outside.
        src = (ROOT / "forever/src/slice/SliceBossTactics.cpp").read_text()
        trigger = src[src.index("bool BossTacticsAvoidCastTrigger::IsActive()"):]
        trigger = trigger[:trigger.index("\n}\n")]
        self.assertIn("BossBlastBreaksWalk(ai,bot)", trigger)
        self.assertIn("if (!danger.caster) return BossBlastAbortsWalk(ai,bot);", src)
        breaks = src[src.index("bool BossBlastBreaksWalk("):]
        breaks = breaks[:breaks.index("\n}\n")]
        self.assertIn("CurrentDestination()", breaks)
        self.assertNotIn("RouteTo(", breaks)

    def test_page_lists_molten_core(self):
        text = DOC.read_text()
        self.assertIn("Molten Core", text)
        self.assertIn("test_boss_tactics_molten_core.py", text)
        self.assertIn("test_molten_core_tactics.cpp", text)


if __name__ == "__main__":
    unittest.main()
