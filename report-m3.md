# feat/parity-verified-3 — integration report

Branch `feat/parity-verified-3`, started at `origin/dev` (`75c323503`, PR #642), six live-verified
ticket branches merged with `git merge --no-ff --no-edit`, in the requested order. Not pushed.

| # | Branch | Merge commit | Conflicts |
|:-:|:---|:---|:---|
| 1 | `feat/591-pool-bot-health` | `9553428c0` | `docs/server/config-keys.md`, `forever/conf/aiplayerbot.conf.dist`, `forever/docs/SLICE1-R6B-NOTES.md` |
| 2 | `feat/601-profession-specs` | `8dfa2b51b` | `docs/server/config-keys.md`, `forever/conf/aiplayerbot.conf.dist` |
| 3 | `fix/560-viper-low-mana` | `d3c1cf4c2` | `forever/tools/gen_aiplayerbot_conf.py` |
| 4 | `fix/562-prot-warrior-routine` | `5ab32bea4` | `forever/src/slice/SliceAiFactory.cpp`, `docs/classes/warrior.md`, `docs/server/config-keys.md`, `forever/conf/aiplayerbot.conf.dist` |
| 5 | `fix/590-pool-spawn-zone` | `5bccfc16f` | `forever/src/host/pool/TbPoolSpawn.cpp`, `forever/src/host/pool/TbPoolSpawn.h`, `docs/server/settings/world-population.md`, `docs/server/config-keys.md`, `forever/conf/aiplayerbot.conf.dist` |
| 6 | `fix/595-pool-strategy-vary` | `587868245` | `forever/src/host/pool/TbPoolScheduler.cpp`, `forever/src/slice/SliceAiFactory.cpp`, `forever/tools/gen_aiplayerbot_conf.py`, `docs/server/settings/world-population.md`, `docs/server/config-keys.md`, `forever/conf/aiplayerbot.conf.dist` |
| — | test fix carried for ticket 591 | `9ef3a5c14` | — |

Baseline for every resolution was `feat/parity-batch-5` (read-only; merged dev `6ec7b02fc`, so it is a superset
of dev). For a conflicted file the batch-5 version of the hunk was the starting point; content belonging to a
ticket outside the six was dropped.

## Per-merge conflict resolution

**1. `feat/591-pool-bot-health`**
- `forever/docs/SLICE1-R6B-NOTES.md`: took batch-5's `RandomBotFacade::IsRandomBot / IsFreeBot` row (the
  `GetValue`/`SetValue` store is real in `host/pool/TbPoolValues.cpp`, so it leaves the stand-in table). Kept
  dev's `PlayerConvenience::RequestSummon | false, counted` row: batch-5 replaced it with the real service from
  `feat/586-summoning`, which is excluded.
- `docs/server/config-keys.md`, `forever/conf/aiplayerbot.conf.dist`: generated; batch-5's copy seeded the merge,
  then `python3 forever/tools/gen_aiplayerbot_conf.py` rewrote both from the merged code (718 keys at this point).
- Auto-merged seam files checked by hand: `TbHostBotManager.cpp` loses the `RandomBotFacade::GetValue` stand-ins,
  `SliceLinkStubs.cpp` loses the value-store / price-multiplier / `GetData` / `SetValue` stand-ins; all of those
  are now defined once in `host/pool/TbPoolValues.cpp`.

**2. `feat/601-profession-specs`** — both generated files conflicted; regenerated (717 keys: the ticket deletes
the old profession-specialization config keys from `PlayerbotAIConfig`).

**3. `fix/560-viper-low-mana`** — `forever/tools/gen_aiplayerbot_conf.py`: kept dev's `DOC_NOTES` dict
(`AiPlayerbot.XPRate`) and added the ticket's `WIRED_DATA_LIMITS` dict (`AiPlayerbot.HunterViperOnLowMana`), the
same shape batch-5 has (batch-5's body references both). The generated files that follow (none conflicted here)
were regenerated.

**4. `fix/562-prot-warrior-routine`**
- `forever/src/slice/SliceAiFactory.cpp`: took batch-5's three blocks — the Slice-3 header comment (tank kit now
  `"protection", "tank assist", "pull", "pull back", "close", "tank face", "buff", "cc", "aoe", "boost"`, the
  weapon stone / `buff protection pve` note, the ungrouped-pool `flee` note, and "Left out on purpose: behind,
  should pull (autonomous pulls), chat"), the combat line, and the non-combat line (dev's `followStrategy` plus the ticket's
  `"buff"`). Dev's `"pull back"` (ticket 632) is kept; the branch's older `without "pull back"` text is not.
- `docs/classes/warrior.md`: batch-5's line — dev's `aoe fear` strategy override (ticket 563) plus the ticket's
  "Protection **also** maintains Demoralizing Shout". The branch's "override is not registered yet" is stale.
- Generated files regenerated (573 wired keys).

**5. `fix/590-pool-spawn-zone`**
- `TbPoolSpawn.cpp` / `TbPoolSpawn.h`: kept both sides in batch-5's order — `TakeFreshSpawnScatter` (this
  ticket) then `BackstopSeedGear` (ticket 591). The branch's single trailing `}` was folded into the second
  function; `Forget` keeps both store erases.
- `docs/server/settings/world-population.md`: both sections kept (`AiPlayerbot.XPRate` from dev, then the new
  `AiPlayerbot.EnableRandomTeleports`), batch-5 order.
- Generated files regenerated (574 wired keys).

**6. `fix/595-pool-strategy-vary`**
- `TbPoolScheduler.cpp`: include block and `Tracked` fields merged as batch-5 has them
  (`PlayerbotAIStorage.h`, `TbStrategyReapply.h`, `playerbot/AiFactory.h`, then `PoolBotHealthPolicy.h`;
  `nextStrategyMs` first, then 591's `stallWatch` / `seedBackstopDueMs`). The merged file is byte-identical to
  batch-5's, which already contains 591 + 590 + 595 together.
- `SliceAiFactory.cpp`: installed the `configuredKit` scope guard above dev's `worldBuffKit` guard and kept both
  (the rest of the ticket's `ApplyConfigured*` helpers and include arrive by auto-merge, as batch-5).
- `docs/server/settings/world-population.md`: both sections kept, batch-5 order — "Strategy sets and their
  rotation" (595) then "Pool health" (591); the `tfish` / `rpg craft` note sits at the end of the rotation
  section as batch-5 has it.
- `forever/tools/gen_aiplayerbot_conf.py`: took the ticket's unconditional `.rstrip()` line (an empty default
  leaves no trailing space), replacing dev's conditional; batch-5 has the same line.
- Generated files regenerated (final: 717 keys, 583 wired, 134 not wired).

## Files where excluded-ticket hunks were removed

- `forever/docs/SLICE1-R6B-NOTES.md` — dropped batch-5's `PlayerConvenience::RequestSummon` / `RequestGroupSummon`
  row (feat/586-summoning); dev's stand-in row stays.
- `docs/server/config-keys.md` and `forever/conf/aiplayerbot.conf.dist` — every merge reseeded from batch-5 and
  was then regenerated, which drops the keys/sections of the excluded tickets (gear progression 592, guild bank
  617/612, summoning 586, bank whispers 617, update check 554, BG objective tactics 544, lockbox 624, pet return
  605, free-bot social 606, and the config-census generator work from 627/592).

Every other batch-5 content difference in the six tickets' files was audited file by file and is excluded-ticket
content only (`TbScripts.cpp`, `TbHostBotManager.cpp`, `TravelMgr.cpp/.h`, `PlayerbotAIConfig.cpp`,
`SliceLinkStubs.cpp`, `SliceAiFactory.cpp`, `test_w4_life_wiring.py`, `tortoisebots.conf.dist`, `docs/*`).
New files from the six tickets are byte-identical to their branch (`runtime/*`, `TbPoolValues.cpp`,
`TbPoolScatter.*`, `TbAutoProfs.*`) except `runtime/PoolSpawnPolicy.h`, which carries dev's starting-purse helpers
(fix/631) on top of the ticket's scatter policy.

## Carried test fix (ticket 591)

`forever/tools/test_w4_travel_wiring.py` still pinned the `RandomBotFacade::GetData` and
`RandomBotFacade::IsPinnedBot` link stand-ins, which 591 removed when it made the per-bot value store real
(`host/pool/TbPoolValues.cpp`). The pin now asserts those two definitions are gone from `SliceLinkStubs.cpp` and
present in the pool store; the test's docstring says so. Without it the suite had a third failure that is not on
dev (`test_w4_travel_wiring.py` passes on `origin/dev`).

## Gates (all run on the final tree, `9ef3a5c14`)

| Gate | Result |
|:---|:---|
| `python3 forever/tools/slice_gen_context.py --check` | OK — `SliceAiObjectContext.cpp` up to date |
| `python3 forever/tools/gen_aiplayerbot_conf.py --check` | OK — 717 keys, 583 wired, 134 not wired |
| `python3 forever/tools/slice_registry_check.py --quiet` | OK — (a)=0, (b)=237 keys to register or stub later |
| `python3 tools/verify_okf.py` | PASSED (72 nodes) |
| `python3 tools/verify_command_docs.py` | OK — 58 `.bot` verbs documented |
| `python3 forever/tools/test_run_knobs.py` | OK (109 keys, 48 read) |
| `python3 -m unittest discover -s tools -p 'test_*.py'` | OK — 916 tests, 68 skipped |
| `nice -n 19 python3 forever/tools/run_tools_tests.py --no-rerun` | 238 files: 236 passed, 2 failed — `test_bot_texts_sql.py` and `test_wl4_wiring.py`, both also fail on `origin/dev` (`75c323503`, checked in a throwaway worktree) |
| `git diff --check` | clean |

No cmake, ninja or realm was run.

## `-fsyntax-only` (builder image `forever-builder:local`, module mounted at `/src/src/modules/TortoiseBots`)

Flags taken from `forever-local/build/build.ninja` for the module target (`-std=c++20`, core includes,
`-DTORTOISEBOTS_SLICE1=1`).

Slice ON, every merged TU: `TbScripts.cpp`, `host/TbAutoProfs.cpp`, `host/TbHostBotManager.cpp`,
`host/pool/TbPoolScatter.cpp`, `host/pool/TbPoolScheduler.cpp`, `host/pool/TbPoolSpawn.cpp`,
`host/pool/TbPoolValues.cpp`, `slice/SliceAiFactory.cpp`, `slice/SliceLinkStubs.cpp`,
`ai/playerbot/PlayerbotAIConfig.cpp`, `ai/playerbot/TravelMgr.cpp`,
`ai/playerbot/strategy/hunter/HunterStrategy.cpp` — all clean (one pre-existing
`-Wdeprecated-enum-float-conversion` warning in `HunterStrategy.cpp:163`, mongoose bite).

Slice ON, header coverage for the changed headers whose includer is a different TU: `PlayerbotAISpells.cpp`
(`TbSpellTargetingPure.h`), `HunterTriggers.cpp` (`runtime/HunterViperPolicy.h`), `HunterActions.cpp`
(`HunterActions.h`), `ChatHelper.cpp` (`AiFactory.h`), `PlayerbotAI.cpp` (`SurvivePolicy.h`,
`PlayerbotFactory.h`) — all clean.

Slice OFF (flags with `-DTORTOISEBOTS_SLICE1=1` removed), always-built files: `TbScripts.cpp`,
`host/TbAutoProfs.cpp`, `host/pool/TbPoolScatter.cpp`, `host/pool/TbPoolScheduler.cpp`,
`host/pool/TbPoolSpawn.cpp`, `host/pool/TbPoolValues.cpp` — all clean. `slice/*` and `host/TbHost*.cpp` are
slice-ON only by CMake, and the `ai/playerbot/*` TUs are on `forever/SLICE-W4.txt`, so they have no OFF build.

## Not run

- No link: duplicate-symbol/undefined-symbol risk is argued from the definitions (all `RandomBotFacade` answers
  are defined once, in `TbPoolValues.cpp`; no stand-in left for them) and from 591's own wiring pin, not from a
  link.
- No runtime: no realm boot, no bot login, no gameplay observation.
