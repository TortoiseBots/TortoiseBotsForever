#!/usr/bin/env python3
"""Pins for the delivered named-location rows (ai_playerbot_named_location).

The travel manager reads the `FISH_LOCATION*` rows at world start and turns them into fishing destinations, so a
pool bot that decides to fish walks to a stored spot. The same table carries the `AV_*` Alterac Valley points.

Checks:
  * forever/sql/world/2026_11_30_00_tortoisebots_named_locations.sql is what its generator produces (--check);
  * it creates a `ai_playerbot_named_location` aware of a server that already has TB's table, deletes each set
    before inserting it inside one transaction, holds 52,766 FISH_LOCATION rows on maps 0 and 1 only, 17 AV_*
    rows on map 30, every fish description an area flag, no duplicate names, and ends with one statement and a
    newline;
  * the loader query is the one this file answers (`ai_playerbot_named_location` filtered by FISH_LOCATION) and
    turns the rows into a `GatherFishing` travel destination;
  * the install page and the SQL catalogue name the migration;
  * the generator refuses drift: a missing row, a fish row off the overworld maps, a non-numeric area flag, an AV
    row off map 30, or a donor body with a DDL statement (which would break the replace-only idempotency).

Run: python3 tools/test_named_locations_sql.py
"""
import pathlib
import re
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "forever" / "tools"))

import gen_named_locations_sql as gen  # noqa: E402

SQL = gen.OUT
INSTALL = ROOT / "docs" / "server" / "install.md"
CATALOGUE = ROOT / "forever" / "sql" / "README.md"
TRAVEL_MGR = ROOT / "ai" / "playerbot" / "TravelMgr.cpp"


def read(path):
    return pathlib.Path(path).read_text(encoding="utf-8")


class ShippedFile(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.text = read(SQL)

    def test_generator_is_current(self):
        result = subprocess.run([sys.executable, str(ROOT / "forever" / "tools" / "gen_named_locations_sql.py"),
                                 "--check"], cwd=str(ROOT), capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_table_is_created_before_the_rows(self):
        create = self.text.index("CREATE TABLE IF NOT EXISTS `ai_playerbot_named_location`")
        self.assertLess(create, self.text.index(gen.FISH_DELETE))
        self.assertLess(self.text.index(gen.FISH_DELETE), self.text.index(gen.AV_DELETE))
        self.assertIn("DEFAULT CHARSET=utf8mb4", self.text[create:self.text.index(";", create)])
        self.assertNotIn("DROP ", self.text)

    def test_replace_runs_in_one_transaction(self):
        # The core applies update files statement by statement, not in a transaction.
        self.assertEqual(self.text.count("START TRANSACTION;"), 1)
        self.assertTrue(self.text.rstrip().endswith("COMMIT;"))
        self.assertLess(self.text.index("CREATE TABLE IF NOT EXISTS"), self.text.index("START TRANSACTION;"))
        self.assertLess(self.text.index("START TRANSACTION;"), self.text.index(gen.FISH_DELETE))
        self.assertGreater(self.text.index("COMMIT;"), self.text.index(gen.AV_DELETE))

    def test_fishing_rows(self):
        body = self.text[self.text.index(gen.FISH_DELETE):self.text.index(gen.AV_DELETE)]
        rows = gen.rows(body, SQL)
        self.assertEqual(len(rows), gen.FISH_ROWS)
        self.assertGreater(len(rows), 0)
        self.assertEqual({int(row[1]) for row in rows}, {0, 1})
        self.assertTrue(all(row[0].startswith("FISH_LOCATION_") for row in rows))
        self.assertTrue(all(row[6].isdigit() for row in rows))
        self.assertEqual(len({row[0] for row in rows}), len(rows))

    def test_alterac_valley_points(self):
        body = self.text[self.text.index(gen.AV_DELETE):]
        rows = gen.rows(body, SQL)
        self.assertEqual(len(rows), gen.AV_ROWS)
        self.assertEqual({int(row[1]) for row in rows}, {30})
        self.assertTrue(all(row[0].startswith("AV_") for row in rows))
        self.assertEqual(len({row[0] for row in rows}), len(rows))

    def test_file_ends_with_one_statement_and_newline(self):
        self.assertTrue(self.text.endswith(";\n"))
        self.assertFalse(self.text.endswith("\n\n"))
        self.assertNotIn("\r", self.text)

    def test_loader_reads_the_rows(self):
        source = read(TRAVEL_MGR)
        self.assertRegex(source, r"SELECT[^;]*`name`[^;]*`description`[^;]*FROM `ai_playerbot_named_location`"
                                 r"[^;]*LIKE 'FISH_LOCATION%'")

    def test_loader_builds_a_fishing_destination(self):
        source = read(TRAVEL_MGR)
        self.assertIn("AddDestination<GatherTravelDestination>(zone, TravelDestinationPurpose::GatherFishing)", source)
        self.assertIn("dest->AddPoint(point);", source)
        self.assertIn("fishSpotsByZone[zone].emplace_back(", source)

    def test_install_page_and_catalogue_name_the_migration(self):
        name = SQL.name
        self.assertIn(name, read(INSTALL), "the install page must name the named-location migration")
        self.assertIn(name, read(CATALOGUE), "forever/sql/README.md must list the named-location migration")


class GeneratorGuards(unittest.TestCase):
    def test_missing_fish_row_is_refused(self):
        body = gen.donor_body(gen.FISH, gen.FISH_DELETE)
        broken = re.sub(r"^\('FISH_LOCATION_[^\n]*\n", "", body, count=1, flags=re.M)
        with self.assertRaises(SystemExit):
            gen.check_fish(broken)

    def test_fish_row_off_the_overworld_maps_is_refused(self):
        body = gen.donor_body(gen.FISH, gen.FISH_DELETE)
        broken = re.sub(r"^\('(FISH_LOCATION_[^']*)', 0,", r"('\1', 5,", body, count=1, flags=re.M)
        self.assertNotEqual(body, broken)
        with self.assertRaises(SystemExit):
            gen.check_fish(broken)

    def test_non_numeric_area_flag_is_refused(self):
        body = gen.donor_body(gen.FISH, gen.FISH_DELETE)
        broken = body.replace(", '5'),\n", ", 'pool'),\n", 1)
        self.assertNotEqual(body, broken)
        with self.assertRaises(SystemExit):
            gen.check_fish(broken)

    def test_missing_av_row_is_refused(self):
        body = gen.donor_body(gen.AV, gen.AV_DELETE)
        broken = re.sub(r"^\('AV_[^\n]*\n", "", body, count=1, flags=re.M)
        with self.assertRaises(SystemExit):
            gen.check_av(broken)

    def test_ddl_in_a_donor_body_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = pathlib.Path(tmp) / "donor.sql"
            path.write_text(gen.FISH_DELETE + "\nDROP TABLE `ai_playerbot_named_location`;\n", encoding="utf-8")
            with self.assertRaises(SystemExit):
                gen.donor_body(path, gen.FISH_DELETE)


if __name__ == "__main__":
    unittest.main(verbosity=2)
