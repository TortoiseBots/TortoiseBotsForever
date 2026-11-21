# Integration batch 9

`integ/batch-9` on `tbf/main` @ `5f1ac1dae`, module `TortoiseBots`, ForeverCore pin **d02645dd21** (`~/ForeverCore-d02645dd`, core key `core-9b88bd2d6584` per options). Zero core changes.

Ten branches merged one at a time with `git merge --no-ff`, in the brief's order, each after `git fetch tbf`. The tree is the merge result; every conflict was resolved by reading the branch notes in `forever/docs/` and keeping both sides' intent.

| # | Branch (tip merged) | What it brings |
|---|---|---|
| 1 | `pr-99` (a9c05c124) | Team PR #99, Turtle regressions: the quest-link parser may read the chat handler's protected link helper again; the Turtle quest accept and vendor template buy restored; the weight-scale SQL un-prefixed and its checker. Merged unchanged |
| 2 | `tbf/tb/removeitem` (d79475f88) | `.tb removeitem`: destroy an item from a host bot's or the sender's bags through the core's `DestroyItemCount`, with `removed=` and `left=` |
| 3 | `tbf/slice/s1r1` (0a7198507) | S1-R1: the core-free chat-link parser (`ChatLinkScan`), both-core `ExtractSpellIdCompat` / `ItemLinkQualifierCompat`, non-throwing number parsing, `.tb link` |
| 4 | `tbf/slice/s1r2` (1149dd617) | S1-R2: chat commands in through `PlayerScript::OnChat`, the pure filter/inbox, the chat strategy keys, `.tb hear` |
| 5 | `tbf/slice/s2` (575a74859) | S2: pushback and failed casts reach the engine (`SMSG_SPELL_DELAYED`, `SpellDelayed` wait, `SpellInterrupted` on an async failure, `.tb pushback`, state `delayed=`) |
| 6 | `tbf/slice/s3` (c9b3f9af5) | S3: throws, falls and forced speed (the host watcher, the core-started flight's fall damage, `.tb knock`, `.tb speed`, state `thrown=`/`falldmg=`/`runrate=`) |
| 7 | `tbf/feat/place-rally` (c25a104d0) | Place, rally and fall back (issue #15): `.tb cmd place|rally|fallback|resume`, the holds, the cursor ping, the chat aliases |
| 8 | `tbf/world/w0a` (9393e6069) | W0-A: the account/character pool registry, `.tb pool create|list|prune`, its migration, the name service |
| 9 | `tbf/world/w0b` (aeba4bcbb) | W0-B: the pool scheduler, `.tb pool start|stop|status`, one session per account |
| 10 | `tbf/run/wc` (6c7434317) | WC: the Wailing Caverns plan, the gossip step, the event holds and the run's wade rule |

## Conflicts and resolutions

1. **`pr-99`** — clean.
2. **`tbf/tb/removeitem`** — clean.
3. **`tbf/slice/s1r1`**:
   - `ai/playerbot/PlayerbotAI.h`: main (via pr-99) added the `ExtractQuestIdCompat` friend and parsed `extractSpellId` through the unported `ChatLinks` block; S1-R1 ports both extractors (`ExtractSpellIdCompat(this, str)`) and friends both helpers. Took S1-R1's body and both friend declarations: the ported spell extractor replaces the block, pr-99's quest friend stays.
4. **`tbf/slice/s1r2`** — clean.
5. **`tbf/slice/s2`**:
   - `ai/playerbot/UnportedFeatures.h`, `forever/docs/UNPORTED.md`: kept the S1-R2 chat row (the host hook) and took S2's newer spell-delay row (the host reads the core's typed packet; the 1.12 case stays unregistered).
   - `forever/src/TbScripts.cpp`: kept all four rows, `.tb link`, `.tb hear`, `.tb pushback`.
   - `forever/src/host/TbEngineBrain.cpp`: kept both includes (`host/chat/TbChatIn.h`, `host/TbSpellDelayPure.h`); the merged body keeps `DeliverChat` and S2's cast-failure re-arm.
6. **`tbf/slice/s3`**:
   - `ai/playerbot/UnportedFeatures.h`, `forever/docs/UNPORTED.md`: per row, took S3's newer forced-speed, knock-back and jump/fall rows and kept the S2 cast-failure/spell-delay rows and the S1-R2 chat row.
   - `forever/docs/TB-COMMANDS.md`: sections 17 (S1-R1) and 18 (S1-R2) kept; S3's new section renumbered **19**.
   - `forever/src/TbScripts.cpp`: `.tb knock` and `.tb speed` added next to `.tb pushback`, `.tb link`, `.tb hear`.
   - `forever/src/TbBotMgr.cpp`: both includes (`host/chat/TbChatIn.h`, `host/TbThrown.h`).
   - `forever/src/host/TbEngineBrain.cpp`: all three includes (`TbChatIn.h`, `TbSpellDelayPure.h`, `TbThrownPure.h`); `NoteThrown` and the chat/cast paths coexist.
7. **`tbf/feat/place-rally`**:
   - `forever/docs/TB-COMMANDS.md`: sections 17-19 kept; place/rally/fall back renumbered **20** (its own `###` subheads unchanged).
8. **`tbf/world/w0a`**:
   - `forever/src/TbBotMgr.cpp`: `Update` keeps S1-R2's `chatin::DrainArrivals()` and W0-A's `ConfirmCreations()`, in that order.
   - `forever/tools/slice_gen_context.py`: kept S1-R2's `CH_KEYS` block and joined `WL0_KEYS` after it.
9. **`tbf/world/w0b`** — clean (it descends from W0-A).
10. **`tbf/run/wc`**:
    - `forever/docs/TB-COMMANDS.md`: sections 17-20 kept; the Wailing Caverns section renumbered **21**.

## Integration fixups

Two kinds of cross-branch gaps only the merged tree shows; both are fixed on top of the merges (commit `96506262a`):

- `forever/SLICE-W0.txt`: S1-R2 added ten chat files to `forever/SLICE-W1.txt`, but the build now reads `SLICE-W0.txt` (W0-A moved the pointer), so the ten paths are added to `SLICE-W0.txt` (the ring of W1's list therefore holds, as `test_w1_wiring` requires).
- `forever/tools/test_run_revfix1_wiring.py`, `forever/tools/test_run_review_wiring.py`: WC gave `CheckLeadMove` a fifth argument (`bool wade`); the two older pins matched the old signature and now match the new one. Both failures also exist on `tbf/run/wc` itself; no behaviour pin was weakened.

## Gates

Filled below from the final tree (core d02645dd21, zero core changes). Builds are judged by `CMAKE_RC=0` / `MAKE_RC=0`; the module builds go through the slot lock of `~/forever-build/slot-sync-build.sh`.

Census, as the slices' notes run it (`FOREVER_CORE=~/ForeverCore-d02645dd`, core d02645dd21):

| List | Result |
|---|---|
| `forever/SLICE-CH.txt` (slot 8) | `files 299  compile clean 299  with errors 0  error places 0 (in 0 files)  includes of a header ForeverCore does not have 0` (run folder `wt-integ9-s8-SLICE-CH-20261121T081639Z-2745512`) |
| `forever/SLICE-SD.txt` (slot 5) | `files 286  compile clean 286  with errors 0  error places 0 (in 0 files)  includes of a header ForeverCore does not have 0` (run folder `wt-integ9-s5-SLICE-SD-20261121T082234Z-2796517`) |
| `forever/SLICE-KB.txt` (slot 6) | `files 286  compile clean 286  with errors 0  error places 0 (in 0 files)  includes of a header ForeverCore does not have 0` (run folder `wt-integ9-s6-SLICE-KB-20261121T082642Z-2846671`) |
| `forever/SLICE-W0.txt` (slot 7) | `files 297  compile clean 297  with errors 0  error places 0 (in 0 files)  includes of a header ForeverCore does not have 0` (run folder `wt-integ9-s7-SLICE-W0-20261121T082906Z-2882102`; the list includes the ten S1-R2 chat files added above) |

Local checks on the final tree:

| Check | Result |
|---|---|
| `python3 forever/tools/slice_gen_context.py --check` | `SliceAiObjectContext.cpp is up to date` (rc 0) |
| `python3 forever/tools/slice_registry_check.py --quiet` | `(a)=0`, `(b)=296 keys to register or stub later` (the S1-R2 count; rc 0) |
| `python3 -m unittest discover -s forever/tools -p 'test_*.py'` | `Ran 276 tests in 65.246s`, `OK (skipped=9)` |
| `python3 tools/test_forever_no_direct_queries.py` | `Ran 5 tests`, `OK` |
| `python3 tools/verify_okf.py` | `OKF verification PASSED (60 nodes validated, graph edges consistent)` |
| `git diff --check` | clean |

Slice unit tests (pure C++, run on the merged tree):

| Test | Result |
|---|---|
| `test_chat_link` (`g++ -std=c++17 -Wall -Wextra -I.`) | `RESULT: PASS (test_chat_link)` |
| `test_chat_in` (same flags) | `RESULT: PASS (test_chat_in)` |
| `test_spell_delay` (`g++ -std=c++20 -I forever/src`) | `RESULT: PASS: 16 checks, 0 failed` |
| `test_thrown` (`g++ -std=c++17 -O1 -Wall -Wextra -I.`) | `57 checks, 0 failed` |
| `test_place_pure` (`g++ -std=c++17 -O1 -Wall -Wextra -Werror -I.`) | `all 1508 checks passed` |
| `test_place_plan` | `all 122 checks passed` |
| `test_pool_composition_policy` | `RESULT: PASS (2079 checks)` |
| `test_pool_registry_policy` | `RESULT: PASS (85 checks)` |
| `test_pool_schedule_policy` | `RESULT: PASS (3834 checks)` |
| `test_run_orders` | `RESULT: PASS (276 checks)` |
| `test_run_liquid` | `RESULT: PASS (test_run_liquid)` |
| `test_run_wc` | `test_run_wc: 727 checks, 0 failed (plan: 302 steps, 31 legs, 193 unit rows)` |
| `test_run_facts` (Ragefire Chasm rows) | `RESULT: PASS` |
| `test_tb_self_target` | `test_tb_self_target: 143 checks, 0 failed` |
| `test_wc_plan_rows.py` | `test_wc_plan_rows: 3507 checks, 0 failed` |

Slice wiring tests:

| Test | Result |
|---|---|
| `test_cl_wiring` | `Ran 4 tests`, `OK` |
| `test_chat_in_wiring` | `Ran 2 tests`, `OK` |
| `test_sd_wiring` | `Ran 2 tests`, `OK` |
| `test_kb_wiring` | `Ran 7 tests`, `OK` |
| `test_place_wiring` | `Ran 11 tests`, `OK` |
| `test_removeitem_wiring` | `Ran 2 tests`, `OK` |
| `test_weightscales_sql` | `Ran 2 tests`, `OK` |
| `test_wl0_wiring` (runs `pool_registry_check`) | `Ran 37 tests in 13.226s`, `OK (skipped=3)` |

Builds:

| Gate | Result |
|---|---|
| Module ON, `slot-sync-build.sh <slot> tortoisebots -DTORTOISEBOTS_SLICE1=ON` | slot 8: `combined build: slot 8 key core-9b88bd2d6584-opt-85c8cb4e`, `build token 1 of 3 (slot 8)`, `module sync: 260 changed/new/deleted files`, `CMAKE_RC=0`, `MAKE_RC=0`, `TOTAL_SECONDS=674` (slot 4 on the same tree: `TOTAL_SECONDS=1530`, `CMAKE_RC=0`, `MAKE_RC=0`); the final-tree rerun is the row below |
| Module ON, final tree | slot 4: `combined build: slot 4 key core-9b88bd2d6584-opt-85c8cb4e`, `build token 1 of 3 (slot 4)`, `module sync: 1 changed/new/deleted files` (the regenerated decision-capture header, which no module source includes), `CMAKE_RC=0`, `MAKE_RC=0`, `TOTAL_SECONDS=1`; slot 7 on the same tar: `module sync: 0`, `CMAKE_RC=0`, `MAKE_RC=0`, `TOTAL_SECONDS=2` |
| Module OFF, `slot-sync-build.sh <slot> tortoisebots` | slot 6: `combined build: slot 6 key core-9b88bd2d6584-opt-78bf025f`, `build token 2 of 3 (slot 6)`, `module sync: 438 changed/new/deleted files`, `CMAKE_RC=0`, `MAKE_RC=0`, `TOTAL_SECONDS=63` (the wrapper's exit code is 1 because `build.sh` ends on a no-match grep; no `error:`/`FAILED:` line) |
| Full `worldserver` link, `slot-sync-build.sh <slot> worldserver -DTORTOISEBOTS_SLICE1=ON` | slot 5: `combined build: slot 5 key core-9b88bd2d6584-opt-85c8cb4e`, `build token 1 of 3 (slot 5)`, `module sync: 6 changed/new/deleted files`, `CMAKE_RC=0`, `MAKE_RC=0`, `TOTAL_SECONDS=449` (wrapper exit 1 is the same no-match grep) |
| `bash tools/verify_all.sh` | pending |
| Turtle `vm-build ~/wt-integ9 --wait` | `QUEUE_RC=0`, `COMPILE_SECONDS=2829`, `CMAKE_RC=0`, `MAKE_RC=0`, `TOTAL_SECONDS=2834`, `module-tree-hash=9f5f2d56b92c5ab2`, job `1-1795249522308162133-902176`, tree `a3549c905` (the later commits are the regenerated decision-capture header and tests/docs, no module source) |
| Turtle `vm-test tb ~/wt-integ9` RESULT line | pending |

