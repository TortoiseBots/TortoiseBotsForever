#!/usr/bin/env python3
"""Generate the alt level-zone spot table and the header compiled from it.

    python3 forever/tools/gen_alt_level_spots.py            # write the CSV and the header
    python3 forever/tools/gen_alt_level_spots.py --check    # exit 1 with a diff when either file is stale

Inputs (owned elsewhere, never this script):
  forever/data/waterys/service-points/graveyards-spirit-healers.csv
        the Waterys export of ForeverCore's graveyards and spirit healers, one row per (ghost zone, graveyard).
  forever/sql/world/2026_11_24_00_tortoisebots_zonelevels.sql
        ai_playerbot_zone_level: (id, level), the zone average levels TravelMgr loads. Read as text, never run.

Selection, in the order the output needs it:
  1. rows with kind == graveyard and map in (0, 1);
  2. the name parses as `<ghost zone> - <own zone>, <graveyard name>` and is a home row (ghost zone == own zone): the
     export repeats one graveyard under every ghost zone that uses it, and only the home row's zone_id is the zone the
     point lies in;
  3. the graveyard name holds none of (OLD), (MOVED), Exit, AQ Only, and the whole name no 4.x (retired or non-classic
     rows);
  4. zone_id has a level > 0 in the migration; a row whose zone is missing or rates -1 is reported and dropped;
  5. one row per safe_loc_id: two home rows for one entry are an error, not a silent pick.

Output: forever/data/zones/alt-level-spots.csv and forever/src/host/data/TbAltLevelSpots.gen.h, sorted by
zone_level, zone_id, safe_loc_id. The coverage table is printed for levels 10..60, and the run fails when a level has
fewer than two spots or fewer than two zones inside +-5 (the band the host accepts).
"""
import argparse
import csv
import dataclasses
import difflib
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
WATERYS = ROOT / "forever/data/waterys/service-points/graveyards-spirit-healers.csv"
MIGRATION = ROOT / "forever/sql/world/2026_11_24_00_tortoisebots_zonelevels.sql"
CSV_OUT = ROOT / "forever/data/zones/alt-level-spots.csv"
HEADER_OUT = ROOT / "forever/src/host/data/TbAltLevelSpots.gen.h"

COLUMNS = ["safe_loc_id", "zone_id", "zone_name", "zone_level", "map", "x", "y", "z", "graveyard"]
NAME_RE = re.compile(r"^(.*) - (.*), (.*)$")
GRAVEYARD_VETOES = ("(OLD)", "(MOVED)", "Exit", "AQ Only")
LEVEL_RE = re.compile(r"^\s*\((\d+),\s*(-?\d+)\),?\s*$")
NUMBER_RE = re.compile(r"^-?\d+(\.\d+)?$")
COVERAGE_LEVELS = range(10, 61)
COVERAGE_WINDOW = 5


class GenerationError(Exception):
    pass


@dataclasses.dataclass
class Spot:
    safe_loc: int
    zone: int
    zone_name: str
    level: int
    map_id: int
    x: str
    y: str
    z: str
    graveyard: str


def load_levels(path=MIGRATION):
    """The migration's (id, level) rows, as a dict; anything else in the file is ignored."""
    levels = {}
    for line in pathlib.Path(path).read_text(encoding="utf-8").splitlines():
        match = LEVEL_RE.match(line)
        if match:
            levels[int(match.group(1))] = int(match.group(2))
    if not levels:
        raise GenerationError(f"{path}: no (id, level) rows")
    return levels


def load_waterys(path=WATERYS):
    with open(path, newline="", encoding="utf-8") as handle:
        return list(csv.DictReader(handle))


def select(rows, levels):
    """The table rows the export yields, plus one report line per row a missing zone level dropped."""
    spots = []
    dropped = []
    seen = {}
    for row in rows:
        if row.get("kind") != "graveyard" or row.get("map") not in ("0", "1"):
            continue
        match = NAME_RE.match(row.get("name", ""))
        if not match:
            continue
        ghost_zone, own_zone, graveyard = match.groups()
        if ghost_zone != own_zone:
            continue
        if any(veto in graveyard for veto in GRAVEYARD_VETOES) or "4.x" in row["name"]:
            continue
        zone_id = int(row["zone_id"])
        level = levels.get(zone_id)
        if level is None or level <= 0:
            dropped.append(f"safe loc {row['entry']} (zone {zone_id}, {row['name']}): no positive zone level")
            continue
        safe_loc = int(row["entry"])
        if safe_loc in seen:
            raise GenerationError(f"safe loc {safe_loc} is a home row twice: {seen[safe_loc]!r} and {row['name']!r}")
        seen[safe_loc] = row["name"]
        spots.append(Spot(safe_loc, zone_id, own_zone, level, int(row["map"]), row["x"], row["y"], row["z"], graveyard))
    spots.sort(key=lambda spot: (spot.level, spot.zone, spot.safe_loc))
    return spots, dropped


def coverage(spots):
    """(level, spots, zones) for every level of the band, inside +-5."""
    table = []
    for level in COVERAGE_LEVELS:
        low = max(1, level - COVERAGE_WINDOW)
        high = min(60, level + COVERAGE_WINDOW)
        in_window = [spot for spot in spots if low <= spot.level <= high]
        table.append((level, len(in_window), len({spot.zone for spot in in_window})))
    return table


def check_coverage(table):
    short = [(level, count, zones) for level, count, zones in table if count < 2 or zones < 2]
    if short:
        detail = ", ".join(f"level {level}: {count} spots in {zones} zones" for level, count, zones in short)
        raise GenerationError(f"the table does not cover the band: {detail}")


def float_literal(text, where):
    text = text.strip()
    if not NUMBER_RE.match(text):
        raise GenerationError(f"{where}: {text!r} is not a coordinate")
    if "." not in text:
        text += ".0"
    return text + "f"


def render_csv(spots):
    header = [
        "# Alt level-zone start spots: one graveyard per row, the zone the world database names for it and that zone's",
        "# shipped average level.",
        "# The level column is the shipped seed: the module rates a destination by the world's own zone level at startup,",
        "# and drops a row whose point the server's terrain data places in another zone.",
        "# Inputs: forever/data/waterys/service-points/graveyards-spirit-healers.csv (rows with kind == graveyard and",
        f"#         map 0 or 1) and {MIGRATION.relative_to(ROOT)} (ai_playerbot_zone_level, read as text).",
        "# Selection: the name parses as `<ghost zone> - <own zone>, <graveyard name>` and ghost zone == own zone;",
        "#         the graveyard name has no (OLD), (MOVED), Exit or AQ Only and the name no 4.x; the zone has a level",
        "#         above 0 in the migration; one row per safe_loc_id. Sorted by zone_level, zone_id, safe_loc_id.",
        "# generated by forever/tools/gen_alt_level_spots.py; do not edit",
        ",".join(COLUMNS),
    ]
    lines = list(header)
    for spot in spots:
        lines.append(",".join([
            str(spot.safe_loc), str(spot.zone), spot.zone_name, str(spot.level), str(spot.map_id),
            spot.x, spot.y, spot.z, spot.graveyard,
        ]))
    return "\n".join(lines) + "\n"


def render_header(spots):
    lines = [
        "// The alt level-zone spot table: the rows of forever/data/zones/alt-level-spots.csv, compiled in.",
        "// `level` is the shipped seed; the module reads the world's own zone level at startup instead.",
        "// generated by forever/tools/gen_alt_level_spots.py; do not edit",
        "#pragma once",
        "",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        "namespace tbhost",
        "{",
        "namespace altlevelzone",
        "{",
        "struct AltLevelSpotRow",
        "{",
        "    std::uint32_t safeLoc;",
        "    std::uint32_t zone;",
        "    std::int32_t level;",
        "    std::uint32_t map;",
        "    float x;",
        "    float y;",
        "    float z;",
        "    char const* zoneName;",
        "};",
        "",
        "constexpr AltLevelSpotRow kAltLevelSpots[] =",
        "{",
    ]
    for spot in spots:
        where = f"alt-level-spots.csv safe loc {spot.safe_loc}"
        lines.append(
            f'    {{{spot.safe_loc}u, {spot.zone}u, {spot.level}, {spot.map_id}u, '
            f'{float_literal(spot.x, where)}, {float_literal(spot.y, where)}, {float_literal(spot.z, where)}, '
            f'"{spot.zone_name}"}},')
    lines += [
        "};",
        "",
        "constexpr std::size_t kAltLevelSpotCount = sizeof(kAltLevelSpots) / sizeof(kAltLevelSpots[0]);",
        "} // namespace altlevelzone",
        "} // namespace tbhost",
    ]
    return "\n".join(lines) + "\n"


def build():
    levels = load_levels()
    spots, dropped = select(load_waterys(), levels)
    if not spots:
        raise GenerationError("the selection is empty")
    table = coverage(spots)
    check_coverage(table)
    for line in dropped:
        print(f"dropped: {line}")
    for level, count, zones in table:
        print(f"coverage level {level}: {count} spots in {zones} zones")
    print(f"selected {len(spots)} spots in {len({spot.zone for spot in spots})} zones, levels "
          f"{min(spot.level for spot in spots)}..{max(spot.level for spot in spots)}")
    return spots, render_csv(spots), render_header(spots)


def write_if_changed(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.exists() and path.read_text(encoding="utf-8") == text:
        return False
    path.write_text(text, encoding="utf-8")
    return True


def diff(path, old, new):
    return "".join(difflib.unified_diff(
        old.splitlines(keepends=True), new.splitlines(keepends=True),
        fromfile=str(path.relative_to(ROOT)), tofile=f"{path.relative_to(ROOT)} (generated)"))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="fail with a diff when the committed files are stale")
    args = parser.parse_args(argv)
    try:
        _, csv_text, header_text = build()
    except GenerationError as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    if args.check:
        stale = False
        for path, text in ((CSV_OUT, csv_text), (HEADER_OUT, header_text)):
            old = path.read_text(encoding="utf-8") if path.exists() else ""
            if old == text:
                continue
            stale = True
            sys.stdout.write(diff(path, old, text))
        if stale:
            print("error: the committed files differ from the generator's output", file=sys.stderr)
            return 1
        print(f"ok: {CSV_OUT.relative_to(ROOT)} and {HEADER_OUT.relative_to(ROOT)} are current")
        return 0
    for path, text in ((CSV_OUT, csv_text), (HEADER_OUT, header_text)):
        print(f"{'wrote' if write_if_changed(path, text) else 'unchanged'} {path.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
