# Alt level-zone spots

`alt-level-spots.csv` is the destination table of the alt level-zone move (`TortoiseBots.AltBots.LevelZone`): one
graveyard per row, the zone it lies in and that zone's shipped level. The module compiles it in as
`forever/src/host/data/TbAltLevelSpots.gen.h` and checks every row at startup against the core's own safe-loc, map and
area stores and against its terrain data:

- the safe loc must be the core's own point for the row (same map, within a yard);
- the loaded terrain must place that point in the zone the row names. Each point is asked twice: the first answer loads
  its map grid and vmap tile and can name the grid's zone where the loaded tile names an interior's, so only the second
  answer decides (a world without vmap data is placed by its grid, which is then the answer the server gives there). A row the world database also lists for the open zone
  while the point itself lies over a border or inside a capital (safe locs 90, 569 and 851 in the shipped table) is
  dropped with a log line;
- the destination level is the world's own zone level (`ai_playerbot_zone_level`, read once at start by the engine),
  the same lookup that rates the zone the alt stands in. The `zone_level` column is the shipped seed and evidence only:
  a world whose stored rows differ from it moves alts by the stored values, and a zone the world rates no level drops
  the row.

A dropped row is logged with its safe-loc id at startup. Dropping a few rows leaves the coverage intact: the generator's
rule still holds for the levels 10..60.

Two inputs, both read by `forever/tools/gen_alt_level_spots.py` and never edited by hand:
`forever/data/waterys/service-points/graveyards-spirit-healers.csv` and
`forever/sql/world/2026_11_24_00_tortoisebots_zonelevels.sql`.

    python3 forever/tools/gen_alt_level_spots.py          # rewrite both files
    python3 forever/tools/gen_alt_level_spots.py --check  # fail with a diff when they are stale

The generator prints the coverage of levels 10..60 and fails when a level has fewer than two spots in two zones
inside +-5.
