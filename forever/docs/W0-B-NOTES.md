# W0-B: the pool scheduler (world slice W0, round B)

Scheduler of the bot pool on ForeverCore, core pin `d02645dd21` (decisions D1/D2 of `FOREVER-W0-W4-SPEC.md` part 1): the
`.tb pool start|stop|status` console words and the once-a-second pass that keeps `TortoiseBots.Pool.TargetOnline` level-1 pool
bots of both factions online, each for a rolled session and each back after a rolled offline time. Built on round W0-A (the
registry, the composition and the creation); zero core changes, everything off by default. Worktree `~/wt-w0b`, branch
`world/w0b`.

Spec: `~/TortoiseBots-audit/FOREVER-W0-W4-SPEC.md` row W0-B, section 1.2 (login/logout/free play) and 1.4 (the tick budget).

## 1. What runs

| Piece | Where |
|---|---|
| The schedule's decisions: count, alternating picks, the 60 s window, session end, the dead wait, the drain orders | `ai/playerbot/policy/world/PoolSchedulePolicy.h` (pure), test `forever/tools/test_pool_schedule_policy.cpp` |
| The translation: registry rows and BotMgr bots to `PoolBotState`, the plan back to `Login`/`Logout`, the stamps to the rows | `forever/src/host/pool/TbPoolScheduler.{h,cpp}` (namespace `PoolScheduler`) |
| `last_login` / `last_logout` writes (read back like every other registry write) | `forever/src/host/pool/TbPoolRegistry.{h,cpp}`: `MarkLogin`, `MarkLogout` |
| `.tb pool start`, `.tb pool stop`, `.tb pool status` | `forever/src/TbScripts.cpp`: three `poolTable` rows, `HandlePoolStart/Stop/Status` |
| The pool mark on a session: `bool pool` on `Bot`, `IsPoolBot`, `Login(..., free, pool)` | `forever/src/TbBotMgr.{h,cpp}`, marked `// W0` |
| The world tick: `PoolScheduler::Update(diff)` right after `BotMgr::Update`, only then `pool::CreateUpdate` | `forever/src/TbScripts.cpp`, `OnBeforeMapsUpdate` |
| Config | `forever/conf/tortoisebots.conf.dist`, the `# W0 pool` block: `TargetOnline = 0`, `LoginsPerMinute = 20`, `SessionMinutes.Min = 30`/`.Max = 90`, `OfflineMinutes.Min = 5`/`.Max = 20` |
| The row of `.tb pool ...` in the command doc | `forever/docs/TB-COMMANDS.md` section 2 |

`Pool.Enable = 0` still gates everything, and `.tb pool start` is explicit: the pool never starts itself at boot (player
control first). With the key on and the tables there, the schedule runs from the first start.

## 2. The decisions the code makes

- **What counts.** The online count is the pool's own: a pool bot (`Login(..., pool=true)`) that is `Loading`, `Online` or
  `Leaving` counts; a bot that got a master does not. `BindMaster` clears `free`, so the scheduler reads `bound` as
  `IsPoolBot && !IsFreeBot`: the bot leaves the count, is never logged out by the pool (not on its session's end, not on a
  lowered target, not on a stop) and is not logged in again by this process. `.tb free <bot> off` has the same effect (it is
  the same flag); `.tb free on` puts it back in the count.
- **Logins.** At most one per pass (a pass is a second), at most `LoginsPerMinute` in any 60 s window (sliding, half-open), and
  only under the target. Candidates are `Offline`, not bound, due (`now >= offlineUntil`) and on an account with no session at
  all (`sWorld->FindSession(accountId)`; the owner may be loading a character). Factions alternate from the faction of the last
  pick; a faction with no candidate falls back to the other, and the alternation continues from the bot that was picked. Inside
  the faction the bot that went offline longest ago goes first (`last_logout`, never-logged-out at the head).
- **Sessions and offline times.** Both are rolled when they start: `RollPoolLengthMs(min, max, rand32())`, a uniform 32-bit roll
  scaled onto the range (0 is the minimum, 0xffffffff the maximum). `last_login` is written at the login, `last_logout` when the
  session is seen gone. The rolled end/offline time is not stored: after a restart a bot that was online when the server stopped
  (`last_login > last_logout`) waits `OfflineMinutes.Min` from boot, one that had logged out waits `Min` from its stamp. That is
  less than the rolled time and never more.
- **Session end.** A session whose end has passed is logged out once (`phase` becomes `Leaving`, so no second request). A bot
  whose body is still there waits until it is alive again (W1's corpse run) or until 10 minutes after the end; then it is logged
  out anyway and the line says `dead (the corpse run had its 10 min)`. The line is
  `pool logout <name>: reason=session, session <n> min` (the live check's `reason=session` and the length inside the window).
- **Lowered target and stop.** A target below the online count gives up the newest sessions first (least played), and
  `.tb pool stop` drains every pool bot. Both are paced at 5 logouts per second (`kPoolLogoutsPerSecond`): 20 bots drain in 4 s,
  200 in 40 s, and one world tick never tears down a hundred sessions. The spec fixes the 5/s only for stop; the same rate for a
  lowered target is the deliberate choice against a teardown burst. `reason=target` / `reason=stop` in the lines.
- **A disabled pool drains.** `.reload config` with `Pool.Enable = 0` (or a table that went away) stops new logins and drains
  the bots that are in the world; the tracks are kept although the registry no longer answers, and no stamps are written while
  the key is off. The registry's `last_logout` keeps the truth that the row will read next boot.
- **A refused login** (the character is in the world by hand, the account is loading, the party rule) is one `WARN` line and a
  60 s retry, never a loop. The registry's stamp writes failing is one `ERROR` line from the registry; the schedule carries on
  with its own clock.
- **The creation never shares a tick with a login** (spec 1.4): `PoolScheduler::Update` answers true when it started a login,
  and only then is `CreateUpdate` skipped for that tick.

## 3. Shared lines touched (W2/W3/W6a and Commander P3/P6)

| File | Lines |
|---|---|
| `forever/src/TbBotMgr.h` | `Login` gained `bool pool = false`; `IsPoolBot`; `bool pool` on `Bot` (all `// W0`) |
| `forever/src/TbBotMgr.cpp` | `Login` signature, the pool/free refusal, `bot.pool = pool` (4 lines) |
| `forever/src/TbScripts.cpp` | one include; `PoolScheduler::LoadConfig()` in `OnConfigLoad` and `OnWorldInitialized`; the world tick's `PoolScheduler::Update` and its `if (!poolLogin)`; three `poolTable` rows (appended after `prune`) and three handlers before `HandleFree` |
| `forever/src/host/pool/TbPoolRegistry.h/.cpp` | `MarkLogin`/`MarkLogout` (the scheduler's two columns; the W0-A notes left them for this round) |
| `forever/conf/tortoisebots.conf.dist` | six keys and their comments in the `# W0 pool` block (the block's header no longer says the scheduler's keys "arrive with W0-B") |
| `forever/tools/test_wl0_wiring.py` | the `Scheduler`, `ScheduleBehaviour` and `ScheduleMutations` classes |
| `forever/docs/TB-COMMANDS.md` | one row for `.tb pool ...` |

`FreeKitPolicy.h`, `SliceLinkStubs.cpp`, `UnportedFeatures.h`, `TbH3.cpp`, `RpgSubActions.cpp` and the migration are untouched.

Open for the wave's seam owner: `UnportedFeatures.h` and `forever/docs/UNPORTED.md` still read `pool and hire services` as
unported. The spec's shared-seam table gives the rewrite to W0, and W0-A deferred it until "the scheduler and the live pool are
in". It touches a legacy `ai/` file (its Turtle gate waits on PR #99), so it is left to W0-L or the seam owner, together with
the `.tb state` `pool=` key (W0-C).

## 4. Tests (failing case first)

`forever/tools/test_pool_schedule_policy.cpp` (compiled and run by the gate; `ScheduleBehaviour` runs it again in the wiring
suite): the round's five cases, in the spec's words —

| Case | What the test drives |
|---|---|
| 200 due logins with `LoginsPerMinute` 20 start at most 20 in any 60 s | 200 offline bots, 200 seconds of one pass a second: no half-open 60 s window holds more than 20, and at least 60 logins happened (the rate is used) |
| a session past its end logs out once | one ended session → one logout; the same bot as `Leaving` → none; a live session → none |
| a bound bot never logs out | bound + ended session, bound + stop, bound + lowered target: no logout, and it does not count; a bound offline bot is never logged in |
| a bot offline less than `OfflineMinutes.Min` is not picked | two due bots: only the one whose rolled offline time has run out is picked (and the other faction's) |
| target lowered from 200 to 50 logs out the newest first | 200 sessions, five per pass, 150 logouts, strictly newest-first, each bot once, then nothing |

Plus: the alternation and the fallback, oldest `last_logout` first, an account with a session skipped, the corpse's ten
minutes, the rolled ranges (both ends, nothing outside, a reversed range), `LoginsPerMinute = 0` and `target = 0`, the stop's
5 per second, and the pass cost over 2000 bots (`average < 500.0` µs; measured ~4 µs average on the build host).

`ScheduleMutations` (13 mutations of the policy header, each compiled with the same test) restores, one at a time: the login
window, the alternation, the oldest-first order, the session end, the second-logout guard, the bound bot's count and drain, the
offline window, the account rule, the lowered target's order, the dead wait, the rolled maximum and the stop's pacing. All are
caught.

Wiring pins (`Scheduler` class): the tick order and the no-creation-in-a-login-tick rule, the `// W0` marks and the pool flags,
the three console words and the status keys, the scheduler's calls into the policy and the registry, the six config keys with
their shipped defaults (a fallback equal to the template), and the five case sentences in the policy test.

## 5. Gates

Slot 6 through the slot lock (`~/forever-build/slot-sync-build.sh 6 ...`), core `d02645dd21`; the shared tree key is
`core-9b88bd2d6584-opt-85c8cb4e` (ON) / `core-9b88bd2d6584-opt-78bf025f` (OFF). The shared tree is shared with other rounds of
this core, so each gate's evidence is the slot's own mirror (`~/forever-build/build-6/...`), checked by content after the build.

| Gate | Exact line |
|---|---|
| Module ON, build (`tar ... \| ssh ... "~/forever-build/slot-sync-build.sh 6 tortoisebots -DTORTOISEBOTS_SLICE1=ON"`) | `combined build: slot 6 key core-9b88bd2d6584-opt-85c8cb4e` / `build token 1 of 3 (slot 6)` / `module sync: 348 changed/new/deleted files` / `CMAKE_RC=0` / `MAKE_RC=0` / `TOTAL_SECONDS=98` |
| Module ON, artifacts (the slot mirror, `build-6`) | `libtortoisebots.a` holds `TbPoolCreate.cpp.o`, `TbPoolRegistry.cpp.o`, `TbPoolScheduler.cpp.o`; 40 `TortoiseBots: pool ` strings, among them `pool stop: {} pool bot(s) will be logged out, 5 per second`, `TortoiseBots: pool logout {}: reason={}, session {}` and `TortoiseBots: the pool stopped: no pool bot is left in the world` |
| Module ON, worldserver link (`... slot-sync-build.sh 6 worldserver -DTORTOISEBOTS_SLICE1=ON`) | `combined build: slot 6 key core-9b88bd2d6584-opt-85c8cb4e` / `build token 1 of 3 (slot 6)` / `module sync: 112 changed/new/deleted files` / `CMAKE_RC=0` / `MAKE_RC=0` / `TOTAL_SECONDS=13`; `build-6/bin/Release/bin/worldserver`, 72,939,192 B, 40 `TortoiseBots: pool ` strings and `TortoiseBots.Pool.SessionMinutes.Max` |
| Module OFF (`... slot-sync-build.sh 6 tortoisebots`) | `combined build: slot 6 key core-9b88bd2d6584-opt-78bf025f` / `build token 1 of 3 (slot 6)` / `module sync: 112 changed/new/deleted files` / `CMAKE_RC=0` / `MAKE_RC=0` / `TOTAL_SECONDS=31`; the mirror archive is 1,931,718 B, the pool objects are there and carry `pool: state=off (the bot engine is not built in: TORTOISEBOTS_SLICE1 is off)`; `pool login of` and `pool logout` appear 0 times |
| Policy test (`g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_pool_schedule_policy.cpp`) | `pass cost over 2000 bots: average 4.0 us, worst 18.2 us` / `RESULT: PASS (1220 checks)` |
| Wiring (`python3 -m unittest forever/tools/test_wl0_wiring.py`) | `Ran 37 tests in 5.288s` / `OK (skipped=3)` |
| Whole tools discovery (`python3 -m unittest discover -s forever/tools -p "test_*.py"`) | `Ran 246 tests in 57.868s` / `OK (skipped=9)` |
| Mutations (`POOL_SCHEDULE_MUTATE=1 python3 -m unittest forever.tools.test_wl0_wiring.ScheduleMutations`) | `Ran 1 test in 47.178s` / `OK` — 13 mutations, each one caught by the policy test (the baseline passes first) |
| Generator (`python3 forever/tools/slice_gen_context.py --check`) | `SliceAiObjectContext.cpp is up to date` |
| Registry (`python3 forever/tools/slice_registry_check.py`) | `summary: (a)=0  (b)=228 keys to register or stub later` |
| Direct queries (`python3 tools/test_forever_no_direct_queries.py`) | `Ran 5 tests in 0.120s` / `OK` |
| Turtle build (`vm-build` / `vm-test tb`) | **waits on PR #99**: not merged on `tbf/main` (`5f1ac1dae`, #104/#105) at this round's end. Nothing of this round is compiled by the Turtle build (the scheduler, the pool files and the test are under `forever/`; the one new file outside it, `ai/playerbot/policy/world/PoolSchedulePolicy.h`, is core-free, header-only and included by no Turtle TU, so Turtle behaviour cannot change) |

Not run: the legacy census (`forever/tools/port_census.py`) — no file in `forever/SLICE-W0.txt` changed; no live server (round
rule).

## 6. Live checks (nothing run this round)

The round is engine-side only: no live server was started. The checks for the live round, on the assigned test server:

1. Config: `TortoiseBots.Pool.Enable = 1`, `.TargetOnline = 10`, `.LoginsPerMinute = 20`, `.SessionMinutes.Min = 1`,
   `.Max = 2`, `.OfflineMinutes.Min = 1`, `.Max = 2` in `etc/worldserver.conf.d/tortoisebots.conf`, then `.reload config`.
2. `.tb pool create 20`: 20 level-1 characters (8 races, both factions; W0-A's own checks). Wait for `pool create stopped ...
   the request is complete`.
3. `.tb pool start`: `pool: state=running target=10 online=0 ... size=20`, then `.tb pool status` every 30 s: exactly 10 online
   within 1-2 minutes (20 logins/min, one per second), alternating factions (`alliance=5 horde=5` plus or minus one), never
   above 10; the log has one `pool login` per bot with its faction.
4. Inside 1-3 minutes: `pool logout <name>: reason=session, session 1 min` (or 2), and the same bot back after 1-2 minutes
   (`pool login`); `SELECT name,last_login,last_logout FROM tb_pool_character` moves for it, and no logout line reports a
   session length outside 1..2 min.
5. A master: `.tb group <one pool bot> <gm character>` → `online` drops by one, the pool fills the slot with another bot, and
   no `pool logout` line names the bound bot; `.tb state <bot>` shows `free=no`. `.tb ungroup` does not put it back (it is not
   free any more).
6. Target up: set `.TargetOnline = 20`, `.reload config` → logins continue up to 20 and stop there; no 60 s window with more
   than 20 `pool login` lines.
7. Target down: `.TargetOnline = 5` → `pool logout ... reason=target` for the newest sessions first, at most five in any
   second, until 5 remain.
8. `.tb kill <one bot>` a few seconds before its session's end: no `pool logout` for it while it is down; it logs out after it
   revives (or 10 minutes after its session's end), then comes back after its offline time.
9. `.tb pool stop`: `pool stop: N pool bot(s) will be logged out, 5 per second`, then `reason=stop` lines five a second,
   `state=stopped online=0` inside `ceil(N/5)` seconds, `.tb status` 0 bot sessions, `.tb pool status` `drain=0`; no
   `ASSERTION FAILED`, clean shutdown.

## 7. Unknowns and stated limits

- The rolled session and offline lengths are not stored (the schema is W0-A's): a restart uses the minimum offline time and a
  fresh session length. Does less, never invents a value.
- A bot bound with `.tb group` (not a persisted commander binding) is "bound" only in this process: after a restart it is
  offline, reads as free and may be logged in again as a pool bot. A persisted commander binding re-binds it.
- A bot logged in by hand (`.tb login <name> free`) is not pool-tagged; the pool ignores it, and while its session exists its
  account is "online" so the scheduler does not pick that character.
- `offlineUntil` is the minimum offline time after a restart, and the dead wait counts from the session's end, not from the
  death itself: a bot that died long before its session's end is logged out at the end (it was alive then).
- Sessions that end in the same second are logged out together (that end is not rate-limited; the rolled lengths spread them);
  the 5/s limit is the stop's and a lowered target's.
