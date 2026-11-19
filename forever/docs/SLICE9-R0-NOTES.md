# Slice 9, R0: whole-tree census and the facts tracer

Branch `s9/r0` (worktree `~/wt-s9-r0`, base `tbf/port/forever` 55dff9543). Scratch work (exporter copy, tracer tree,
logs) lives outside the repo.

## 1. Census (not yet a valid baseline)

- Ran `forever/tools/vm-census.sh` with `FOREVER_SLOT=4` (the default slot was busy with a worldserver build; slot 4 was
  free). Output folder requested: `yulon-ubuntu2:~/forever-build/census-r0`.
- Two runs, same tree, different results: run 1 `files 649 compile clean 90 with errors 559 error places 3380 (in 159 files)`;
  run 2 `files 649 compile clean 140 with errors 509 error places 3593 (in 176 files)`. Both lines printed by vm-census.sh.
- The `census-r0` folder on the VM holds `summary.txt` = `files 0 ...` (written 22:37), not either run's summary.
  Something else writes `census-4` between runs. Cause not found. Also `vm-census.sh` rsyncs the tree into `src-4` before
  it takes `census-4.lock`, so two slot-4 users can overwrite each other's source.
- Conclusion: the census numbers are not reproducible yet. Do not quote them as the R0 baseline. Re-run when slot 4 is
  not used by anyone else, and check the summary in the folder after the run.
- Earlier census folders kept on the VM: `census-r0-hold/census-4-before-r0` (the lead's 0-file census-4, moved aside).

## 2. Facts tracer (S5 R0 tool, Wailing Caverns only)

Tool: `forever/tools/facts_trace.cpp`, `facts_fields.py`, `facts_rfc_rows.py`, `facts_rfc_report.py` (S5, branch `run/p5`,
copied unchanged into a scratch tree; the policy `runtime/DungeonRunPolicy.h` is identical in `run/p5` and this branch).

Inputs:
- **Wailing Caverns** (map 43): `plan-export --forever` gives 15 legs, 153 steps (99 pull, 46 move, 8 boss), 245 unit rows,
  8 boss rows. The stock exporter refuses to write it: its float readback check fails (`X:-3.64081` read back as `-3.641`).
  The trace used a scratch build of forever-agent with that check disabled (and the same check in `plan_export_forever.go`).
  The migration itself is what the exporter wrote. Not committed.
- **Deadmines** (map 36): not traced. `plan-export` refuses it: (a) the plan is a draft (not mapped, not live-checked);
  (b) with `--allow-draft`, the S5 format cannot carry `legs[3].after_boss[0].wait_for`, `legs[4].steps[0].use_object`,
  `legs[4].steps[1].wait_for`, `legs[5].after_boss[0/1].wait_for`, `legs[6].steps[0].use_object`, `legs[6].steps[1].wait_for`,
  `legs[9].after_boss[0].wait_for`, `legs[11].steps[0].loot_object`, `legs[11].steps[1].wait_for`,
  `legs[11].steps[2].use_object`, `legs[11].steps[3].wait_for`. These are exactly the object, loot and wait rows.
- The S5 loader (`facts_rfc_rows.py`) also breaks on the S9 `ai_dungeon_boss` insert (`ON DUPLICATE KEY UPDATE` parsed as a
  tuple). Patched in the scratch copy only: strip that clause before parsing.

Result (Wailing Caverns, 7 scenarios, 3000 ticks: six reach step 153/153; patrol stops at step 61/153 at tick 3000): `fields 246: A 86,
C2 155, D 5`. The S5 table for the RFC plan gave `A 83`. Groups from `facts_rfc_report.py`:

| group | fields | read in the WC run (A) |
|---|---|---|
| doors, objects, loot, items, gossip, tasks | 25 | 0 (WC has no object, loot or wait steps) |
| party roster and lead state | 30 | 24 |
| config copy | 31 | 21 |
| step read: units, pack, approach, path, floor | 30 | 14 |
| boss read | 36 | 10 |
| firing stand, shot, stand-pull | 25 | 0 |

The 25 object/loot/wait fields (never read by this run; the S5 policy reads them only in functions the WC rows never call):
`legNeedRead legNeedHolders doorNeedRead doorNeedState doorNeedX doorNeedY doorNeedZ doorNeedCarrier doorNeedLockpick doors
objectState objectReadable itemsSplit taskActStarted objectReacted carrierHasItem carrierHasEntryItem carrierBusy itemHolder
lootTurn corpseChecked corpseHasItem taskReply taskText lootMethod` (plus `lootFfaOn` in the config group).

**Object, loot and wait rows: not answered by R0.** The Deadmines rows that read these facts cannot be exported in the
S5 format, and no trace of them exists. The answer needs the S9 export format (the `wait_for`, `use_object`,
`loot_object` columns) and a Deadmines plan that is not a draft, then a re-run of `facts_rfc.sh` on that export.

Files are in the scratch folder (not committed): `.../scratchpad/r0/trace-res/` (logs, `out-*.tsv`, `syms.tsv`,
`fields.tsv`, `tables.md`).
