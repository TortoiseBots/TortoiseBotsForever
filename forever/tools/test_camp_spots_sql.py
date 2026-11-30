#!/usr/bin/env python3
"""Guards the camp spot migration (forever/sql/world/2026_11_30_00_tortoisebots_camp_spots.sql).

The loader (ai/playerbot/CampMgr.cpp) reads these rows at engine start. A row the loader refuses means one fewer place
a bot may camp, so the shipped data is checked here: the columns the loader selects exist, the maps are the two
continents, the coordinates are finite and inside the world, the zone/name/note columns are filled, the Turtle-only
custom zones the Forever client does not carry are absent, and no two spots of a map are closer than 50 yd.
"""
import math
import os
import re
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
MIGRATION = os.path.join(ROOT, "forever/sql/world/2026_11_30_00_tortoisebots_camp_spots.sql")
COLUMNS = ("id", "map", "x", "y", "z", "orientation", "zone_id", "name", "note", "source")
TURTLE_ONLY_ZONES = {5024, 5121, 5179, 5536, 5561, 5581, 5602, 5642}
NAME_MAX = 100
NOTE_MAX = 255
MIN_SPACING_YD = 50.0
ROW_RE = re.compile(
    r"^\s*\((\d+),\s*([-0-9.]+),\s*([-0-9.]+),\s*([-0-9.]+),\s*([-0-9.]+),\s*(\d+),\s*"
    r"'((?:[^']|'')*)',\s*'((?:[^']|'')*)',\s*(\d+)\)", re.MULTILINE)


def read(path):
    with open(path, encoding="utf-8") as handle:
        return handle.read()


def rows():
    found = []
    for match in ROW_RE.finditer(read(MIGRATION)):
        for m, x, y, z, o, zone, name, note, source in [match.groups()]:
            found.append({
                "map": int(m),
                "x": float(x),
                "y": float(y),
                "z": float(z),
                "orientation": float(o),
                "zone": int(zone),
                "name": name.replace("''", "'"),
                "note": note.replace("''", "'"),
                "source": int(source),
            })
    return found


class CampSpotSql(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.text = read(MIGRATION)
        cls.rows = rows()

    def test_the_table_has_every_column_the_loader_selects(self):
        table = re.search(r"CREATE TABLE IF NOT EXISTS `ai_playerbot_camp_spot` \((.*?)\) ENGINE", self.text, re.S)
        self.assertIsNotNone(table, "the migration does not create ai_playerbot_camp_spot")
        created = set(re.findall(r"`([a-z_]+)`\s+(?:INT|SMALLINT|FLOAT|VARCHAR|TINYINT)", table.group(1)))
        self.assertEqual(set(COLUMNS), created)

    def test_the_shipped_rows_are_present(self):
        self.assertGreaterEqual(len(self.rows), 20)

    def test_every_row_passes_the_loaders_shape_checks(self):
        for row in self.rows:
            with self.subTest(row=row["name"], map=row["map"]):
                self.assertIn(row["map"], (0, 1))
                self.assertTrue(math.isfinite(row["x"]) and math.isfinite(row["y"]) and math.isfinite(row["z"]))
                self.assertLess(abs(row["x"]), 30000.0)
                self.assertLess(abs(row["y"]), 30000.0)
                self.assertLess(abs(row["z"]), 10000.0)
                self.assertGreater(row["zone"], 0)
                self.assertTrue(row["name"])
                self.assertLessEqual(len(row["name"]), NAME_MAX)
                self.assertTrue(row["note"])
                self.assertLessEqual(len(row["note"]), NOTE_MAX)
                self.assertEqual(row["source"], 0)

    def test_no_turtle_only_custom_zone_is_shipped(self):
        for row in self.rows:
            self.assertNotIn(row["zone"], TURTLE_ONLY_ZONES)

    def test_spots_on_one_map_are_at_least_50_yards_apart(self):
        for i, a in enumerate(self.rows):
            for b in self.rows[i + 1:]:
                if a["map"] != b["map"]:
                    continue
                distance = math.dist((a["x"], a["y"], a["z"]), (b["x"], b["y"], b["z"]))
                self.assertGreaterEqual(distance, MIN_SPACING_YD,
                                        "%s and %s are %.1f yd apart" % (a["name"], b["name"], distance))


if __name__ == "__main__":
    unittest.main()
