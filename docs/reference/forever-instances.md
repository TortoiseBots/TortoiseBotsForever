---
id: reference-forever-instances
title: WoW Forever Instances (Generated)
category: reference
summary: Generated table of the Forever instances the bots can enter, with their bosses, spawns, entrance kind and verdict.
tags: [instances, dungeons, generated, bosses]
---

# WoW Forever instances (generated)

The systems the bots' dungeon run needs before they can be sent into one of the WoW Forever instances: the map, the
instance script, how many bosses the core's encounter table has, where each boss spawns, how players get in, whether
the map's path data is on the test server, and whether a dungeon plan exists.

The table itself is generated and lives with the data it describes:
[`forever/docs/FOREVER-INSTANCES.md`](../../forever/docs/FOREVER-INSTANCES.md). Its machine-readable twin is
`forever/data/forever-instances.csv`.

## How it is made

`forever/tools/forever_instances.py` reads the core checkout pinned in `forever/PINNED_CORE`: the instance scripts
under `src/server/scripts/Custom/Classic/instances`, and the SQL under `sql/custom/world`. The core's own text decides
every value, so the table is regenerated, never edited:

```sh
python3 forever/tools/forever_instances.py --core <core checkout> \
    --bosses forever/data/aotc/new-forever-bosses.csv \
    --mmaps-list forever/data/forever-instances/mmaps-7509ecbf.txt \
    --out forever/data/forever-instances.csv --md forever/docs/FOREVER-INSTANCES.md
```

`--check` exits 1 when a committed output is stale. The run refuses a checkout whose `HEAD` is not the pin and one
whose commit does not carry the instance scripts, core SQL or base schema (`sql/base/dev/world_database.sql`, the column
order a statement without a column list is read through); `--core` may be any path inside the checkout. Those three
inputs are read from the pinned commit, not from the working directory, so an uncommitted, untracked or ignored file
cannot change the table — a tracked change is reported and ignored. An imported world dump (`--tdb`) is read first as a
baseline, so a spawn or an entrance a core migration deletes stays deleted; the entrance tables are replayed in file
order by primary key, so a teleport, trigger or safe location a later migration deletes, replaces or updates is read the
way the core ends up with it. A WHERE clause on an entrance table that the replay cannot evaluate (a subquery, a
function call, a column it does not keep) stops the run with the migration's file name instead of leaving a row in
place on a guess.

## How to read a verdict

- `no`: the bots cannot run the instance yet. A dungeon plan is missing, the bots' enter command cannot use the
  entrance, or the map has no path data.
- `untested`: every prerequisite is there, but no live run has been reported.
- `yes`: a live clear is recorded in `forever/data/forever-instances/live.csv` (`map,date,result,report`).

The vanilla 1.12 dungeons belong to the dungeon-plan work tracked as #159 and are not in the table. Hyjal Summit and
the Barrow Deeps are named by the Legacy achievements, but the pinned core has no map, script or instance table row
for them, so no bot can go there.
