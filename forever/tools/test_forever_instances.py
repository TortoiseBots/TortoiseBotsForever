#!/usr/bin/env python3
"""Tests for forever_instances.py: the generated Forever instance table.

The fixture under testdata/forever_instances/ is a miniature core (SQL + the instance scripts) and a miniature
module (the dungeon plans, the boss ability table and the live rows). Every value a test reads is written there, so
the tests run without a core checkout. One test talks to the real core when FOREVER_CORE names one, because the
generated table's own numbers must come from the pinned text.
"""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import forever_instances as fi  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
FIXTURE = os.path.join(HERE, "testdata", "forever_instances")
FIXTURE_CORE = os.path.join(FIXTURE, "core")
FIXTURE_MODULE = os.path.join(FIXTURE, "module")
FIXTURE_CSV = os.path.join(FIXTURE, "new-forever-bosses.csv")
MMAPS = os.path.join(FIXTURE_MODULE, "mmaps.txt")


def fixture_rows(live="live-empty.csv"):
    return fi.build(
        core=FIXTURE_CORE,
        bosses_csv=FIXTURE_CSV,
        abilities_csv=os.path.join(FIXTURE_MODULE, "boss_abilities.csv"),
        plans_dir=os.path.join(FIXTURE_MODULE, "sql", "world"),
        mmaps_list=MMAPS,
        live_csv=os.path.join(FIXTURE_MODULE, live),
    )


def row(rows, map_id):
    for r in rows:
        if r["map"] == str(map_id):
            return r
    raise AssertionError("no row for map %s: %r" % (map_id, [r["instance"] for r in rows]))


class FixtureTable(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rows = fixture_rows()

    def test_server_at_entry_is_not_client_at(self):
        rol = row(self.rows, 2999)
        self.assertEqual(rol["entry"], "server-at")
        self.assertEqual(rol["enter_cmd"], "no")

    def test_action_that_is_not_a_teleport_is_ignored(self):
        kroldok = row(self.rows, 3039)
        self.assertEqual(kroldok["entry"], "unknown")

    def test_client_teleport_row_marks_the_entry(self):
        shapers = row(self.rows, 3001)
        self.assertEqual(shapers["entry"], "client-at")
        self.assertEqual(shapers["enter_cmd"], "yes")

    def test_npc_constant_resolves(self):
        pairs = [(b["name"], b["entry"]) for b in row(self.rows, 3001)["boss_detail"]]
        self.assertIn(("Nanaya", 261809), pairs)

    def test_boss_with_no_spawns_pulls_by_event(self):
        viktor = [b for b in row(self.rows, 2999)["boss_detail"] if b["entry"] == 256035][0]
        self.assertEqual(viktor["spawns"], 0)
        self.assertEqual(viktor["pull"], "event")

    def test_smartai_row_makes_the_pull_an_event(self):
        rath = [b for b in row(self.rows, 2999)["boss_detail"] if b["entry"] == 250657][0]
        self.assertEqual(rath["pull"], "event")

    def test_spawns_on_another_map_do_not_count(self):
        witherfang = [b for b in row(self.rows, 2999)["boss_detail"] if b["entry"] == 250483][0]
        self.assertEqual(witherfang["spawns"], 2)

    def test_column_less_creature_insert_is_read(self):
        # The fixture has one REPLACE INTO `creature` VALUES row (canonical column order, no column list).
        witherfang = [b for b in row(self.rows, 2999)["boss_detail"] if b["entry"] == 250483][0]
        self.assertEqual(witherfang["spawns"], 2)

    def test_instance_names_match_without_apostrophe_or_leading_the(self):
        self.assertEqual(fi.fold_name("Shapers Terrace"), fi.fold_name("Shaper's Terrace"))
        self.assertEqual(fi.fold_name("The Hall of Thanes"), fi.fold_name("Hall of Thanes"))
        self.assertEqual(row(self.rows, 3001)["aotc_pct"], "1")

    def test_hyjal_is_listed_as_not_in_the_core(self):
        hyjal = [r for r in self.rows if fi.fold_name(r["instance"]) == fi.fold_name("Hyjal Summit")][0]
        self.assertEqual(hyjal["present"], "no")
        self.assertEqual(hyjal["map"], "-")
        self.assertEqual(hyjal["verdict"], "no")

    def test_vanilla_map_is_excluded(self):
        self.assertFalse([r for r in self.rows if r["map"] == "36"])
        self.assertFalse([r for r in self.rows if r["instance"] == "Deadmines"])
        self.assertIn("#159", fi.render_md(self.rows))

    def test_game_object_entry(self):
        self.assertEqual(row(self.rows, 2998)["entry"], "object")

    def test_sql_header_flags_become_the_note(self):
        self.assertEqual(row(self.rows, 2999)["note"], "INFERRED, No sniff")

    def test_deleted_spawns_are_not_counted(self):
        grox = [b for b in row(self.rows, 3039)["boss_detail"] if b["entry"] == 255001][0]
        self.assertEqual(grox["spawns"], 1)

    def test_map_delete_removes_the_rows(self):
        nanaya = [b for b in row(self.rows, 3001)["boss_detail"] if b["entry"] == 261809][0]
        self.assertEqual(nanaya["spawns"], 0)
        self.assertEqual(nanaya["pull"], "event")

    def test_mmaps_cell_names_the_map_file(self):
        self.assertEqual(row(self.rows, 2999)["mmaps"], "2999.mmap")
        self.assertEqual(row(self.rows, 3039)["mmaps"], "no")

    def test_verdict_needs_a_plan_the_entry_and_the_mmaps(self):
        self.assertEqual(row(self.rows, 2999)["verdict"], "no")  # no plan
        shapers = row(self.rows, 3001)  # plan, client-at, mmap present
        self.assertEqual(shapers["plan"], "shapers_terrace")
        self.assertEqual(shapers["verdict"], "untested")

    def test_a_live_pass_turns_a_verdict_yes(self):
        rows = fixture_rows(live="live-pass.csv")
        self.assertEqual(row(rows, 3001)["verdict"], "yes")

    def test_csv_has_the_spec_columns(self):
        text = fi.render_csv(self.rows)
        self.assertEqual(text.splitlines()[0], ",".join(fi.CSV_COLUMNS))
        self.assertTrue(text.endswith("\n"))


class PinCheck(unittest.TestCase):
    def test_pin_compare(self):
        tmp = tempfile.mkdtemp(prefix="fi")
        try:
            subprocess.run(["git", "init", "-q", tmp], check=True)
            with open(os.path.join(tmp, "x"), "w", encoding="utf-8") as f:
                f.write("x")
            subprocess.run(["git", "-C", tmp, "-c", "user.name=t", "-c", "user.email=t@example.com",
                            "add", "x"], check=True)
            subprocess.run(["git", "-C", tmp, "-c", "user.name=t", "-c", "user.email=t@example.com",
                            "commit", "-q", "-m", "x"], check=True)
            head = subprocess.run(["git", "-C", tmp, "rev-parse", "HEAD"], check=True,
                                  capture_output=True, text=True).stdout.strip()
            self.assertTrue(fi.pin_matches(tmp, head))
            self.assertFalse(fi.pin_matches(tmp, "0" * 40))
            self.assertEqual(fi.main(["--core", tmp, "--bosses", FIXTURE_CSV,
                                      "--out", os.path.join(tmp, "o.csv"),
                                      "--md", os.path.join(tmp, "o.md")]), 2)
        finally:
            shutil.rmtree(tmp, ignore_errors=True)


@unittest.skipUnless(os.environ.get("FOREVER_CORE"), "set FOREVER_CORE to run against the pinned core")
class PinnedCore(unittest.TestCase):
    def test_map_2999_bosses_and_spawns(self):
        rows = fi.build(
            core=os.environ["FOREVER_CORE"],
            bosses_csv=os.path.join(ROOT, "forever", "data", "aotc", "new-forever-bosses.csv"),
            abilities_csv=os.path.join(ROOT, "data", "boss", "boss_abilities.csv"),
            plans_dir=os.path.join(ROOT, "forever", "sql", "world"),
            mmaps_list=os.path.join(ROOT, "forever", "data", "forever-instances", "mmaps-7509ecbf.txt"),
            live_csv=os.path.join(ROOT, "forever", "data", "forever-instances", "live.csv"),
        )
        rol = row(rows, 2999)
        self.assertEqual(int(rol["bosses"]), 6)
        rath = [b for b in rol["boss_detail"] if b["name"] == "Rath'mael"][0]
        self.assertEqual(rath["spawns"], 1)


if __name__ == "__main__":
    unittest.main()
