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

Filled below from the final tree (core d02645dd21, zero core changes).
