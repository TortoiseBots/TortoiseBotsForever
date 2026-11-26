#!/usr/bin/env python3
"""Checks for the alt level-zone spot table and its generator (TBF #360).

The committed table forever/data/zones/alt-level-spots.csv and the header generated from it
(forever/src/host/data/TbAltLevelSpots.gen.h) must be exactly what forever/tools/gen_alt_level_spots.py produces from
the two inputs: the Waterys graveyard export and the committed zone-level migration. The rows are also re-derived
here from those inputs one by one, so a hand edit of the CSV fails even when --check would agree with a broken
generator.
"""
import csv
import importlib.util
import math
import pathlib
import re
import subprocess
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
GENERATOR = ROOT / "forever/tools/gen_alt_level_spots.py"
CSV_PATH = ROOT / "forever/data/zones/alt-level-spots.csv"
HEADER = ROOT / "forever/src/host/data/TbAltLevelSpots.gen.h"
WATERYS = ROOT / "forever/data/waterys/service-points/graveyards-spirit-healers.csv"
MIGRATION = ROOT / "forever/sql/world/2026_11_24_00_tortoisebots_zonelevels.sql"

COLUMNS = ["safe_loc_id", "zone_id", "zone_name", "zone_level", "map", "x", "y", "z", "graveyard"]
FORBIDDEN = ("(OLD)", "(MOVED)", "Exit", "AQ Only")


def load_generator():
    spec = importlib.util.spec_from_file_location("gen_alt_level_spots", GENERATOR)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def read_rows(path=CSV_PATH):
    with open(path, newline="", encoding="utf-8") as handle:
        lines = [line for line in handle if not line.startswith("#")]
    return list(csv.DictReader(lines))


def waterys_by_entry():
    """entry -> the export's rows for it (one graveyard appears under every ghost zone that uses it)."""
    with open(WATERYS, newline="", encoding="utf-8") as handle:
        found = {}
        for row in csv.DictReader(handle):
            found.setdefault(row["entry"], []).append(row)
        return found


class CommittedTable(unittest.TestCase):
    def test_the_generator_reproduces_the_committed_files(self):
        run = subprocess.run([sys.executable, str(GENERATOR), "--check"], cwd=str(ROOT), capture_output=True, text=True)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)

    def test_the_header_and_the_csv_hold_the_same_rows(self):
        rows = read_rows()
        header = HEADER.read_text()
        numbers = re.findall(r"\{\s*(\d+)u,\s*(\d+)u,\s*(-?\d+),\s*(\d+)u,", header)
        self.assertEqual(len(numbers), len(rows))
        for row, (safe_loc, zone, level, map_id) in zip(rows, numbers):
            self.assertEqual(row["safe_loc_id"], safe_loc)
            self.assertEqual(row["zone_id"], zone)
            self.assertEqual(row["zone_level"], level)
            self.assertEqual(row["map"], map_id)
        self.assertIn("kAltLevelSpotCount", header)

    def test_the_table_has_72_rows_in_36_zones(self):
        rows = read_rows()
        self.assertEqual(len(rows), 72)
        self.assertEqual(len({row["zone_id"] for row in rows}), 36)
        self.assertEqual(len({(row["map"], row["zone_id"]) for row in rows}), 36)
        self.assertEqual(len({row["safe_loc_id"] for row in rows}), 72)
        self.assertEqual(list(rows[0].keys()), COLUMNS)

    def test_the_selection_rules_hold_row_by_row(self):
        levels = load_generator().load_levels(MIGRATION)
        waterys = waterys_by_entry()
        for row in read_rows():
            name = row["graveyard"]
            for token in FORBIDDEN:
                self.assertNotIn(token, name, row)
            self.assertIn(row["map"], ("0", "1"), row)
            self.assertGreater(int(row["zone_level"]), 0, row)
            self.assertEqual(int(row["zone_level"]), levels[int(row["zone_id"])], row)
            source = next(candidate for candidate in waterys[row["safe_loc_id"]]
                          if candidate["zone_id"] == row["zone_id"] and candidate["map"] == row["map"]
                          and candidate["name"] == f'{row["zone_name"]} - {row["zone_name"]}, {row["graveyard"]}')
            self.assertEqual(source["kind"], "graveyard", row)
            self.assertEqual(source["map"], row["map"], row)
            self.assertEqual(source["zone_id"], row["zone_id"], row)
            self.assertEqual((source["x"], source["y"], source["z"]), (row["x"], row["y"], row["z"]), row)
            ghost, own, grave = re.match(r"^(.*) - (.*), (.*)$", source["name"]).groups()
            self.assertEqual(ghost, own, row)
            self.assertEqual(grave, name, row)
            self.assertNotIn("4.x", source["name"])

    def test_every_level_10_to_60_has_two_spots_in_two_zones(self):
        rows = read_rows()
        for level in range(10, 61):
            window = [row for row in rows if max(1, level - 5) <= int(row["zone_level"]) <= min(60, level + 5)]
            zones = {row["zone_id"] for row in window}
            self.assertGreaterEqual(len(window), 2, f"level {level}: {len(window)} spots")
            self.assertGreaterEqual(len(zones), 2, f"level {level}: {len(zones)} zones")

    def test_the_rows_are_sorted(self):
        keys = [(int(row["zone_level"]), int(row["zone_id"]), int(row["safe_loc_id"])) for row in read_rows()]
        self.assertEqual(keys, sorted(keys))

    def test_the_coordinates_are_the_waterys_text(self):
        rows = read_rows()
        for row in rows:
            for axis in ("x", "y", "z"):
                self.assertTrue(math.isfinite(float(row[axis])), row)


class SyntheticInputs(unittest.TestCase):
    def setUp(self):
        self.generator = load_generator()

    def home_row(self, entry="7", zone_id="12", name="Elwynn Forest - Elwynn Forest, Goldshire"):
        return {"entry": entry, "zone_id": zone_id, "name": name, "map": "0", "x": "1.5", "y": "2.5", "z": "3.5",
                "kind": "graveyard"}

    def test_a_missing_zone_level_drops_the_row_and_reports_it(self):
        selected, dropped = self.generator.select([self.home_row()], {})
        self.assertEqual(selected, [])
        self.assertEqual(len(dropped), 1)
        self.assertIn("7", dropped[0])

    def test_a_negative_zone_level_drops_the_row(self):
        selected, dropped = self.generator.select([self.home_row()], {12: -1})
        self.assertEqual(selected, [])
        self.assertEqual(len(dropped), 1)

    def test_a_non_home_row_is_dropped_silently(self):
        row = self.home_row(name="The Deadmines - Westfall, Sentinel Hill GY", zone_id="1581")
        selected, dropped = self.generator.select([row], {1581: 20})
        self.assertEqual((selected, dropped), ([], []))

    def test_a_duplicate_home_row_stops_the_run(self):
        rows = [self.home_row(), self.home_row(name="Elwynn Forest - Elwynn Forest, Northshire")]
        with self.assertRaises(self.generator.GenerationError):
            self.generator.select(rows, {12: 6})

    def test_retired_names_are_skipped(self):
        rows = [
            self.home_row(name="Thousand Needles - Thousand Needles, The Great Lift GY (OLD)"),
            self.home_row(name="Thousand Needles - Thousand Needles, Splithoof Heights GY (MOVED)"),
            self.home_row(name="Alterac Valley - Alterac Valley, Alliance Exit"),
            self.home_row(name="Silithus - Silithus, Scarab Wall (AQ Only)"),
            self.home_row(name="Mount Hyjal 4.x - Aessina GY - Mount Hyjal"),
        ]
        selected, dropped = self.generator.select(rows, {12: 40})
        self.assertEqual((selected, dropped), ([], []))


if __name__ == "__main__":
    unittest.main()
