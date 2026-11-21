# Place, rally and fall back (issue #15)

The commander verbs that put the player's bots in a shape at a chosen spot (`place`), remember a fall-back point (`rally here`) and re-form the whole
group on it (`fallback` / `fall back` / `back`). The player-facing surface is [`TB-COMMANDS.md`](TB-COMMANDS.md) section 17; this file is the build record:
what decides what, why, and what has to be checked live.

* Corpus: TortoiseBots on ForeverCore d02645dd21, module only — **no core change** (the ping is read through `ServerScript::OnPacketReceive`, the chat
  form through `PlayerScript::OnChat`/`OnChatSent`; nothing in `src/` of the core was touched).
* Source: issue #15 (`~/TortoiseBots-audit/notes/issue15.md`, ForeverCore parity analysis, 2026-11-18). The original Turtle `dev` has no `place`/`fallback`
  command of its own, so nothing was harvested from a donor tree; the built-on parts are the module's own: `.tb cmd` (P3), the order queue (`come`,
  `follow`), the stay/formation machinery and the `run` judge's ground/path helpers.

## What was built

| File | What |
|---|---|
| `forever/src/host/cmd/TbPlacePure.h` | the geometry, the words, the rank order, the who filter, the fall-back layout and the minimap-ping parser, pure (no core header) |
| `forever/src/host/cmd/TbPlace.{h,cpp}` | the world half: binding, anchor, floor snap, path check, one `come` per bot, the hold, the walk back, the ping hook, the chat form |
| `forever/src/host/cmd/TbCmdOrders.cpp` | routes `place`/`rally`/`fallback`/`fall back`/`back`/`resume` to `place::Handle` before the lifted judge; ends a fall back on an accepted `attack`/`pull`/`pullback`/`follow` |
| `forever/src/TbScripts.cpp` | `tortoisebots_server` (`OnPacketReceive` → the ping), the player's `OnChat`/`OnChatSent` (the chat form), `place::Update()` in the 1 Hz tick |
| `forever/tools/test_place_pure.cpp` | the pure unit test (all shapes, gaps, rings, slot order, frames, who words, fall-back layout, ping layout) |
| `forever/tools/test_place_wiring.py` | the wiring pins for each verb, the reply format, the read-only ping and the chat hooks (+ a mutation mode) |
| `forever/docs/TB-COMMANDS.md` | section 17: the verbs, the reply shapes, the refusals |

## Decisions worth knowing

1. **The geometry is one pure function per shape.** `LayoutShape(shape, gap, count, targetHalf)` returns slots in *assignment order*: slot 0 is the front
   slot and the slot order is the rank order (tank, melee, ranged, healer, name breaks a tie). So "tanks front, then melee, ranged, healers at the back" is
   one rule for every shape, and the test pins it: the row shapes' y never grows backwards, the circle starts at the front and goes clockwise, the arc
   starts at its centre, the line is centre-out, the spread grid is 2.5 gaps apart.
2. **Rings.** `circle`/`arc` radius = max(the circumference that holds every bot one gap apart, the target's combat reach + one gap). Round a target the
   ring therefore never crosses the target, and past 35 yd the shape is **refused** (`too-far`, `Layout::tooFar`) rather than shrunk onto the target. The
   ceiling is `kMaxRadiusYd = 35`, also applied per slot for the row shapes.
3. **Anchors.** `here`: the whole shape stands along the player's facing, with its nearest slot `kHereClearYd = 2` yd out — so no bot is ever on the
   player's own spot, and the offset uses the layout's own extent so every shape obeys it. `target`: a ring is centred on the target with slot 0 on the
   player's side (the tank between the player and the target, the group wrapping round it); the row shapes stand between the player and the target with the
   tank row `targetHalf + gap` clear of it (nearest the target) and the rest behind it. No slot is ever inside the target. `cursor`: centred on the player's ping, facing away from the player; the ping is only read.
4. **The cursor wait does not block the world thread.** The command answers `status=waiting` + `pending=yes` at once and parks the request; the server's
   packet hook completes it on the commander's `CMSG_MINIMAP_PING` (the same opcode, read with `MinimapPingClient::Read`'s layout: an optional flags
   byte with bit 7 = a party index after the floats, plus the vanilla 8-byte two-float body) and the 1 Hz tick expires it after `kCursorWaitSeconds = 30`
   with `error code=timeout`. The completion and the timeout reply with the command's own `#token`, and no bot is touched before the ping.
5. **One order per slot, not one order string.** The lifted judge (`run::Issue`) issues one order to a party; `place` needs a different destination per
   bot, so it queues the module's own `come` order per bot (`h3::QueueOrder`: pre-flight, then stay position + stay movement + ordered walk + AI reset,
   so the order also drops the bot's target). Every bot's slot is judged first: same map and instance as the commander, alive, valid coordinates, a floor
   from `GetHeightCompat` (25 yd search) and a real path from the same `PathGenerator` the move judge reads (`PathCalculateCompat`/`PathActualEndCompat`,
   at least two points, the end within 3 yd). A slot that fails any of them is skipped with its code and that bot is not queued at all.
6. **Holding the slot, and runs.** The slot *is* the bot's stay position, so the engine's own `return to stay position` walk brings a bot back after a fight (it is
   in the stay strategy's combat triggers too). `place::Update()` adds the net under the cases that walk gives up in: outside combat, more than 3 yd
   (`kSlotToleranceYd`) from the slot, not casting, not moving, at most a fresh `come` every 5 s. A bot that leaves the map/instance, dies, is unbound or
   logs out drops out of the hold, and so does a bot a dungeon run drives (the run owns its movement; a walk-back `come` would read as an outside order and
   pause the run) or one a newer order of someone else left off its stay. A place command typed while a run goes on still moves the bots — the run pauses
   itself with `outside-order`, exactly as for a hand-typed `.tb cmd` order. `follow` and `place follow` release the hold; `attack`/`pull`/`pullback` do not (the placed bots must keep their slots
   through every fight).
7. **Fall back.** The rally point is memory per commander (`rally here`: the player's position, map, instance). `fallback` uses it while the player is on the
   same map and instance, else the player's position; the reply says which (`from=memory|commander`). The formation is `FallbackSlots` (pure): a tank row
   half a gap ahead of the point, a melee row half a gap behind, ranged and healers on a 140° arc behind them (the healers at the ends), so nobody stands on
   the rally point. Rows run through the same floor/path judgement and the same `come` order. The hold is flagged `fallback`: `attack`, `pull`,
   `pullback`, `resume` or `follow` ends it (the first four by `place::NoteOrdered`, queued nothing; `resume` sends `follow` to every bot that formed up).
8. **Only the commander's own bots.** `cmd::ResolveBinding` is the binding (the existing commander check `.tb cmd` uses) and every bot is re-checked with
   `cmd::IsCommandedBy` before it may take a slot; a bound bot that fails it (or is not in the world) is a refused row, never placed. The chat form only
   counts for a commander's own chat: a whisper to one of its own bots, or party/raid chat, and a non-commander's text is left alone (`ResolveBinding`
   decides). The bare aliases (`back`, `fallback`, `resume`, `rally`) only count when the whole message is the command, so ordinary conversation ("back
   off, pull!") is never an order.
9. **Replies** follow grammar v2 with the `cmd` markers and record kind: one head record (`verb=`, `status=`, `bots=`, `shape=`, `gap=`, `anchor=`,
   `radius=`, `slots=`/`rally=`/`from=`/`wait=`), one `cmd bot=..` row per bot (`role=`, `slot=`, `status=queued|refused`, `pos=`, `seq=`, `code=`,
   `msg=`), one end record with the counts (`placed=`, `released=`, `refused=`). Typed errors are the vocabulary of `TB-COMMANDS.md`: `missing-argument`,
   `bad-argument`, `duplicate`, `unexpected-argument`, `bad-target`, `no-selection`, `no-bots`, `not-bound`, `needs-player-sender`, `other-map`,
   `teleporting`, `too-far`, `timeout`, `no-fallback`. The order is also recorded on the commander's card (`.tb commander status`, `NoteRunOrder`).
10. **Add-on "Positions" tab: out of this round.** The shape/gap/who/Here/Target/At-cursor buttons need the TBM add-on round; the command-side surface is
    complete and answers with everything a tab would show.

## Verification

### Gates (slot 7, core d02645dd21, through the slot lock)

Unit tests:

```
$ g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_place_pure.cpp -o /tmp/test_place_pure && /tmp/test_place_pure
all 1508 checks passed
$ python3 forever/tools/test_place_wiring.py
Ran 11 tests in 0.003s

OK
$ PLACE_MUTATE=1 python3 forever/tools/test_place_wiring.py
MUTATION FAILED AS EXPECTED:
MUTATION FAILED AS EXPECTED:
$ python3 forever/tools/slice_gen_context.py --check
SliceAiObjectContext.cpp is up to date
$ python3 tools/verify_okf.py
OKF verification PASSED (60 nodes validated, graph edges consistent).
$ python3 tools/verify_command_docs.py
verify_command_docs: all 64 .bot commands documented.
$ bash tools/verify_tortoise_surface.sh
Tortoise 1.18.1 Core module surface: OK
$ git diff --check
(no output)
```

Builds and the Turtle build: see the "Gate lines" section at the end (copied verbatim from the runs).

## Live checks (not run in this round — no live server)

1. **Place a circle round a target.** `.tb master party Mtank Mcmd`, `.tb cmd place circle normal target` with a mob targeted: the reply lists five
   `pos=` values on one ring at least `reach + 4` yd from the mob's centre, slot 0 (the tank) on the player's side of the ring; every bot walks there and
   `state` reads `mv=stay` with `pos` at its slot. Pull the pack onto the tank, kill it: every bot walks back to the same `pos=` (compare before/after),
   and the tank stays on slot 0.
2. **Fall back after a pull.** `.tb cmd pull <guid>` (or `.tb order party pull`), then `.tb cmd rally here` at the camp, pull a pack, then `.tb cmd fallback`
   mid-fight: every bot drops its target (no `tgt=`/`victim=` right after the answer), runs to the rally point and stands in the three rows (tank front,
   melee behind, ranged/healers on the arc, nobody on the player's spot); the reply's `rally=` is the point the player stood on. Mobs that follow are fought
   and the group returns to its rows; `.tb cmd state` shows `tgt=` empty once nothing follows. `.tb cmd resume` returns them to following; `error
   code=no-fallback` answers a second `resume`.
3. **Cursor ping.** `.tb cmd place line wide cursor Mtank Mpriest` from a party with a group: the answer is `status=waiting`/`pending=yes` with the token;
   a minimap ping (the client's Ctrl+click on the minimap) within 30 s answers with the slots centred on the pinged point and the line facing away from the
   player; without a ping the same token gets `error code=timeout` after 30 s and no bot moves. A ping that arrives with no `cursor` command waiting
   changes nothing (the core's own ping handler still broadcasts it).
4. **Release.** `.tb cmd place follow` after a placement: every bot follows the commander again, `mv=follow`, and a fight no longer ends with a walk back
   to the old slot. `.tb cmd place circle` a second time on the same commander replaces the hold (no two slots fight over one bot).
5. **Chat form.** Whisper `place arc here` to one of the bots: the reply lines arrive as system messages and the whole group forms the arc; whisper `back`
   to one bot after a fight: the group falls back to the stored rally point; a non-commander player's party chat "back" does nothing.

## Open items

* The add-on "Positions" tab (issue #15's addon line) — later add-on round.
* `resume` is accepted by `.tb cmd` only for the fall back; the run's own `resume` is `.tb run resume` and is untouched.
* A `place` hold is memory only: a server restart forgets the slots (the bots keep their stay positions for the life of the engine session).

## Gate lines

### Module build, TORTOISEBOTS_SLICE1=ON (slot 7, core d02645dd21)

`tar -C ~/wt-place-rally --exclude=.git -cf - . | ssh yulon-ubuntu2 "~/forever-build/slot-sync-build.sh 7 tortoisebots -DTORTOISEBOTS_SLICE1=ON"`

```
combined build: slot 7 key core-9b88bd2d6584-opt-85c8cb4e
waiting for the shared tree core-9b88bd2d6584-opt-85c8cb4e (another job of the same core and options is running)
build token 1 of 3 (slot 7)
module sync: 283 changed/new/deleted files
CMAKE_RC=0
MAKE_RC=0
TOTAL_SECONDS=1264
```

(The ON build ran on the commit whose source files are the ones pushed; the only later change is this notes file. The two runs before the last compile fixes ended `MAKE_RC=1`, on `no viable conversion from 'CmangosLogProxy' to 'Log *'`: `compat/botpch_forever.h` replaces `sLog`, so the core's `TC_LOG_*` macros do not compile in an engine-facing file. That line now logs with `sLog.outString`, the convention TbEngineBrain.cpp documents, and the wiring test pins it.)

### Module build, the option OFF (the same command without the extra option)

```
combined build: slot 7 key core-9b88bd2d6584-opt-78bf025f
build token 1 of 3 (slot 7)
module sync: 304 changed/new/deleted files
CMAKE_RC=0
MAKE_RC=0
TOTAL_SECONDS=28
```

### Turtle build, `vm-build ~/wt-place-rally --wait`

The shared build VM refuses every queued job: its volume is below the runner's free-space floor (three other sessions were building at the time). The exact result lines:

```
CORE_SELECT: default core CORE_BASE=/mnt/tb/tb-build/src/core-e836b85b8d5c CORE=/mnt/tb/tb-build/src/core-e836b85b8d5c-s0 BUILD=/mnt/tb/tb-build/build-s0
only 7G free on /mnt/tb/tb-build, need >= 8G
QUEUE_RC=3 QUEUE_RUN_SECONDS=0
```
(`df -h /mnt/tb/tb-build`: 6.7G free of 59G, 88% used.) This is an infrastructure refusal, not a compile failure: no TortoiseBots source was compiled in that attempt, and a second `--wait` a few minutes later repeated the same lines (`QUEUE_RC=3`). The two ForeverCore gates above are the ones that judge this change; the Turtle build must be re-run on the shared VM once its volume is above the floor. Nothing in this round touches `src/`, `ai/`, `runtime/` or `behavior/` (the Turtle tree), so it cannot regress that build.

