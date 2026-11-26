# Alt level-zone spots

`alt-level-spots.csv` is the destination table of the alt level-zone move (`TortoiseBots.AltBots.LevelZone`): one
graveyard per row, the zone it lies in and that zone's average level. The module compiles it in as
`forever/src/host/data/TbAltLevelSpots.gen.h` and checks every row against the core's own safe-loc, map and area
stores at startup; a row the core does not know is dropped with a log line.

Two inputs, both read by `forever/tools/gen_alt_level_spots.py` and never edited by hand:
`forever/data/waterys/service-points/graveyards-spirit-healers.csv` and
`forever/sql/world/2026_11_24_00_tortoisebots_zonelevels.sql`.

    python3 forever/tools/gen_alt_level_spots.py          # rewrite both files
    python3 forever/tools/gen_alt_level_spots.py --check  # fail with a diff when they are stale

The generator prints the coverage of levels 10..60 and fails when a level has fewer than two spots in two zones
inside +-5.
