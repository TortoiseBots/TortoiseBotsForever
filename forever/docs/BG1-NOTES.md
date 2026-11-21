# BG1: battlegrounds, queue, join, leave, death (round BG1)

`BATTLEGROUNDS-SPEC.md` round BG1. The round sits behind `TortoiseBots.Bg.Enable` (default 0). Nothing in it needs a core change: every
call is a public `WorldSession`/`Player`/`BattlegroundMgr` member the core itself uses.

## What it does

- **Fill a human's queue** (`host/bg/TbBgQueue.cpp`, 5 s while a non-bot session waits): free pool bots of the bracket and faction are
  queued through `WorldSession::JoinBattlegroundQueue` until each side reaches `HumanBgSideTarget(min, max)`, at most 5 bots per side
  per check. `TortoiseBots.Bg.MinPlayersPerTeam` (default 5) is the module minimum, because the pinned core's BattlemasterList rows
  for 489/529 say 1 per team. A side still short after 180 s gets one system line to the waiting humans.
- **Accept** (`PlayerScript::OnBattlegroundInvite`): after a rolled 2-8 s, through the typed `CMSG_BATTLEFIELD_PORT` packet and
  `HandleBattleFieldPortOpcode`; eligibility is re-checked, a bot a `.tb run` took is declined. Bound bots are accepted too (D4.1: the
  module only answers the invites of a human's group join).
- **Queue cleanup**: a bot *the module queued* that got a master or a run leaves with the core's own
  `BattlegroundQueue::RemovePlayer` + `RemoveBattlegroundQueueId` pair.
- **Leave**: a free bot leaves `STATUS_WAIT_LEAVE` after a rolled 10-30 s (`LeaveBattleground()`) and an unfinished match only at
  `Bg.MaxMinutes` (`LeaveBattleground(true, true)`, no Deserter); a bound bot is never sent anywhere. The pool scheduler holds a bot's
  session while it is queued or inside (its rolled end is deferred), so MaxMinutes is also what lets `.tb pool stop` finish.
- **Death**: a dead bot in a WSG/AB releases at once (typed `CMSG_REPOP_REQUEST`), queues at the nearest area spirit healer
  (walking into the core's 20 yd range if it must) and waits for the wave; W1's `GhostRescue` is off inside a battleground.
- **Data**: `host/bg/TbBgMapData` loads the flag stands (179830/179831), the five AB node banners (180087-180091) and both start
  locations from the core's spawn store and world-safe-locs rows at boot; a missing one turns that map off with one error line. No
  position is typed in: the only float constants live in `policy/bg/BgLimits.h`.
- **Status and events**: `.tb bg status`, `.tb bg events [since=N]` (TB-COMMANDS section 22).

## Pure half (core-free, tested)

`ai/playerbot/policy/bg/`:

- `BgIds.h` — the maps (489/529), list ids (2/3), GO entries, world states; `forever/tools/test_bg1_wiring.py` greps the pinned core.
- `BgQueuePolicy.h` — D4 eligibility in the spec's order and D5's queue cleanup.
- `BgJoinLeavePolicy.h` — the accept and leave rolls.
- `BgLimits.h` — the only float constants.

## Tests

```
g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_bg_queue_policy.cpp       # 48 checks
g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_bg_join_leave_policy.cpp  # 8214 checks
g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_pool_schedule_policy.cpp  # the BG hold and the stop skip
g++ -std=c++17 -O1 -Wall -Wextra tools/test_human_bg_demand_policy.cpp              # the min-5 case
python3 -m unittest forever.tools.test_bg1_wiring                                   # the wiring pins
BG_MUTATE=1 python3 -m unittest forever.tools.test_bg1_wiring                       # the mutations must fail
python3 forever/tools/slice_gen_context.py --check                                  # clean
```

Gates: module ON and OFF (`-DTORTOISEBOTS_SLICE1=ON|OFF`) and the full `worldserver` link on the build VM, then `tbf-premerge`. The
audit note `~/TortoiseBots-audit/notes/bg1-2026-11-21.md` carries the gate lines, the R0 facts used and the live checks the lead's
queue still owes (L-Q). There was no live run in this round.

## Risks

- Matches start at the core's 1v1 minimum; the queued bots reach the same instance through the core's free-slot fill. The module
  never creates or resizes a match.
- The W0 pool is level 1: a bracket with no levelled pool bot gets the 180 s line instead of bots.
- Arenas are out: an arena invite has no map in the data loader and a bot inside an arena is not managed.
