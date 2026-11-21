# S3: throws, falls and forced speed (FOREVER-SMALL-SLICES-SPEC section 3, S3; core d02645dd21)

Branch `slice/s3` from `tbf/main` 5f1ac1dae, worktree `~/wt-s3`. ZERO core changes. (gates below)

## 1. What changed

| Question | Turtle | ForeverCore before | ForeverCore now |
|---|---|---|---|
| a knockback | `SMSG_MOVE_KNOCK_BACK`, the bot answers with `CMSG_MOVE_KNOCK_BACK_ACK` and a jump (`PlayerbotAIPackets.cpp:459-540`) | the core sends a bot no packet (`Unit::KnockbackFrom`: `IsBot()` flies it like a creature, `MoveKnockbackFrom`); the engine's `StopMoving` (`PlayerbotAI.cpp:609`) could cut the flight | the host watcher sees the `EFFECT_MOTION` spline, sets the engine's jump time (no `StopMoving`; `InterruptSpell(false, "knockback")` once) |
| fall damage after it | `SetFallInformation(maxHeight)` + the jump landing block, then the 1.12 land packets | `SetFallInformationCompat` was an unported no-op | `FallLandCompat`: the core's own `SetFallInformation` + `HandleFall` from the highest z seen |
| forced speed | the six `SMSG_FORCE_*` packets; the headless ack row | `SetSpeedRate` applies at once; nothing to ack (D5) | `.tb speed` for the live check; the row is reworded "core applies, nothing to ack" |

### Files

| File | Change |
|---|---|
| `forever/src/host/TbThrownPure.h` | pure `Observe`/`State`/`Step`: Start, Flying (apex, jump deadline only raised), Land once |
| `forever/src/host/TbThrown.{h,cpp}` | the per-bot watcher, `Forget`, `AppendThrownState`, `.tb knock`, `.tb speed` |
| `forever/src/compat/TbCompat_KB.h` | `FallLandCompat`: movement info position, apex, `HandleFall`, reset |
| `forever/src/compat/TbCompat_Unported.h` | `SetFallInformationCompat` is the core's `SetFallInformation(0, z)` |
| `forever/src/host/TbEngineBrain.{h,cpp}` | `NoteThrown` (start: interrupt, reset jump destination; raise the jump deadline) and the OFF stub |
| `ai/playerbot/PlayerbotAI.h` | `GetJumpTime()` (the deadline is only raised) |
| `forever/src/TbBotMgr.cpp` | `kb::Update` for every bot in `Update`; `kb::Forget` in `OnPlayerLogout` |
| `forever/src/TbScripts.cpp` | `.tb knock`, `.tb speed` rows at the end of `tbTable` |
| `forever/src/host/TbPartyState.cpp` | `thrown=`, `falldmg=`, `runrate=` after the P11 keys |
| `ai/playerbot/UnportedFeatures.h`, `forever/docs/UNPORTED.md` | the three rows reworded; no enum entry deleted (the legacy packet path still names all three) |
| `forever/docs/TB-COMMANDS.md` | section 17 |
| `forever/SLICE-KB.txt`, `forever/tools/test_thrown.cpp`, `test_kb_wiring.py` | census list and tests |

The spec's "called from `BotMgr::UpdateEntry`" does not fit this tree: `UpdateEntry` runs only while a dungeon entry is active
(`if (bot.entry.active)`); the one place every bot passes each world tick is `BotMgr::Update`. The watcher is one line there.

## 2. Why it is safe

* Nothing is started on Turtle (`forever/` only; two headers).
* `Observe` is pure and one-directional: a flight needs a Start; a Land is reported once; the jump deadline only grows.
* `NoteThrown` acts only on a usable brain; without one the bot still lands with the core's fall damage.
* `HandleFall` reads exactly what the core's own `CMSG_MOVE_FALL_LAND` path leaves (position, last fall z), so thresholds, safe-fall,
  rate and caps are the core's.
* OFF build: `AppendThrownState` has a no-op body (the only user is the engine's `.tb state`); commands and the watcher compile without the engine.

## 3. Tests

* `forever/tools/test_thrown.cpp` (VM, `g++ -std=c++17 -O1 -Wall -Wextra -I.`): first case `knockback_off_ledge_lands_once_with_apex`
  (z 10, 13.5, 9, then -12 done -> one `Land{13.5,-12}`); no Land without Start; a refresh never lowers the jump deadline; spline-done
  ending; a second throw. Red first (mutation, reverted): `if (state.flying && !state.landed)` -> `if (false)` gives `23 checks, 8 failed`.
* `forever/tools/test_kb_wiring.py`: watcher, engine, wiring, rows and docs pins; `--mutate` exits 1. Mutation proof (reverted):
  removing `kb::Update` from `BotMgr::Update` -> `AssertionError: BotMgr::Update does not run the watcher for every bot` (rc 1).

Gate lines (build VM, slots 6 and 7, core d02645dd21):

* ON module (slot 6, `-DTORTOISEBOTS_SLICE1=ON`): first attempt `MAKE_RC=1` at `TbThrown.cpp:66:64: error: member access into incomplete type 'Movement::MoveSpline'` (MotionMaster.h forward-declares it); adding `#include "MoveSpline.h"` and rebuilding: `CMAKE_RC=0` / `MAKE_RC=0` (`TOTAL_SECONDS=1366`)
* OFF module (slot 7, no extra options): `combined build: slot 7 key core-9b88bd2d6584-opt-78bf025f` / `CMAKE_RC=0` / `MAKE_RC=0` (`TOTAL_SECONDS=66`)
* census (`FOREVER_SLOT=91 FOREVER_CENSUS_LIST=forever/SLICE-KB.txt forever/tools/vm-census.sh "" 14`, run folder `wt-s3-s91-SLICE-KB-20261121T031337Z-3679851`): `files 286  compile clean 286  with errors 0  error places 0 (in 0 files)  includes of a header ForeverCore does not have 0`
* generator: `python3 forever/tools/slice_gen_context.py --check` -> `SliceAiObjectContext.cpp is up to date` (rc 0); registry `(a)=0` (unchanged)
* Turtle build (`vm-build ~/wt-s3 --wait`, job `1-1795228916214341159-3492533`, tree `051a8cafc-dirty`): **RED, a pre-existing break**:
  `COMPILE_SECONDS=4010 CMAKE_RC=0 MAKE_RC=2`, first error `ai/cmangos-compat-unported.h:126:44: error: 'char* ChatHandler::ExtractKeyFromLink(char**, const char*, char**)' is protected within this context`
  (`'ChatHandler' is not an accessible base of 'PlayerbotChatHandler'`, compiling `ai/playerbot/PlayerbotAI.cpp`). That file is byte-identical to `tbf/main`
  (`0d27298a9`); the separately committed `fix/turtle-build` (20068fc43) repairs it, not this round. S3 changes no Turtle code: the new
  `GetJumpTime`/`UnportedFeatures.h` text only forces `PlayerbotAI.cpp` to recompile, which is what meets the existing break (S2 met the same line).
* `vm-test tb ~/wt-s3`: `RESULT: PASS  kind=tb wt=wt-s3 sha=051a8cafc dirty=1 files=4076` / `rc=0  vm_duration=2147s` (log `wt-s3-20261121-033911-3061550-82d7.log`)
* pure unit (`test_thrown.cpp` in `forever-builder`, VM): `23 checks, 0 failed`
* wiring: `Ran 7 tests ... OK`; `--mutate` rc 1.

## 4. Live checks (not run)

a) flat ground `.tb knock Mwar 10 7`: lands, `thrown=1`, `falldmg=0`, follows within 3 s.
b) 25 yd ledge edge (record coordinates), `.tb knock Mwar 20 7`: `falldmg` within 10% of `0.018*(drop)-0.2426` of max health.
c) knock mid cast: cast interrupted, recast after landing.
d) `.tb speed Mwar run 0.5`: state `runrate=0.50`, follow keeps up, back at 1.0.
e) a Hamstring/Frostbolt slow (or a second bot's cast) shows in `runrate`.
f) a live knockback mob/boss on the route: the same watcher line and one landing.
