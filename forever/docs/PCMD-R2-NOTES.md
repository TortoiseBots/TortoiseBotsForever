# PCMD R2: the player's orders (`.bot cmd <order>`)

TBF #300 round R2. Spec: SPEC-tbf-300-player-commander.md section 2. Base: `tbf/dev` with R1 and R1b merged (PR 377, PR 395).
Branch `feat/300-r2`.

## What was built

- The pure rule (`forever/src/host/player/TbPlayerCommanderPure.h`):
  - `IsPlayerCmdVerb`: the player order set (`.tb cmd`'s player-safe words, after the two-word folds), nothing else;
    `CmdVerbOf` folds `auto cc`, `corpse run` and `fall back`; `OrderHasToken` and `CmdNamesCursor` are the two typed-word
    refusals. `summon`, `ritual`, `scout` and `enter` never reach the surface.
  - `JudgeOrder`: the order-time decision in the documented order — `CommanderSurfaceOn`, the caller's card (`not-bound`), the
    card's own `OrderAllowed` row (`disabled`, `OrderOffText`), the battleground, then every member (the lead included) under
    `MemberOwned` (so a hire the caller hired passes, R1b's rule) with `CodeOf` and a player-word text (`.bot run pause`, never
    `.tb run pause`).
  - `ReadCmdReply`: the captured grammar-v2 reply read into one outcome. The accepted (or `waiting`) `cmd` head — or a task
    start naming its bot — is the ok, with its decoded `result=` and the scope derived from the result's first word
    (`party <n>`/`bot:<Name> 1`; `cc` adds `family=` after it). The count is the END record's own (`placed`, `released`,
    `ok`): the head's `bots=` is the number addressed and counts a bot that refused, which acknowledged a partial order as a
    full one. `refused=` is read too, so the human line says `ok 1 bot (2 refused)`. A read head (`status=read|shown|ok`, so
    `aoe status`, a bare `rally`, `lootmethod`) also prints its payload (`state=`, `set=`/`pos=`, `method=`/`threshold=`). Every other record (a
    refused bot row, a place slot, a `task` row of `state`) is one human line with decoded values, at most 12 then a count.
    The one-line `error` is the refusal only when the reply holds no record: `cmd::HandleCmd` first answers a pending cursor
    placement's cancellation with one and then runs the order. `<kind>+` continuation lines are folded into the record before
    them (a split head keeps its tail), and `#token` is dropped everywhere. No record at all is `no-reply`.
- The host (`forever/src/host/player/TbPlayerCmdOrders.cpp`): `SessionCapture final : ChatHandler` holds the caller's session,
  so `h3::SenderPlayer` is the caller and the `.tb cmd` body (`cmd::HandleCmd`) runs unchanged — `CheckBotAccess`, the place
  access check, the run's outside-order rule and the card log (`NoteRunOrder`) included. The file keeps no copy of the order
  judge. `RunOrder` reads the words (`usage` for `#`, the allowlist, the cursor anchor), reads the gates once (`Gates()`), the
  card (`ResolveBinding` + the new `cmd::BindingKindOf`, which answers the flags the bind recorded), the world and the members'
  `Decide(..., Tier::Owner)` + `HiredByCaller`, answers a refusal through `Refused`, otherwise runs `HandleCmd`, reads the reply
  and emits one `Outcome` (`Emit`): a summary line, the row lines, then the `TBM:ACTION_ACK`/`ERR` wire line.
- The binding read: `cmd::BindingKindOf(ObjectGuid, RemoteCommander::BindingKind&)` in `TbCmdBinding.cpp/.h` (card flags: System,
  then InParty, then PlayerLed, else Remote; false when there is no restored card). The player-led flag is a LIVE fact — every
  in-party binding whose commander holds the party's lead carries it, and a player's in-party bind must lead the party — so it
  cannot choose the order gate; the in-party kind is the broad one (`RemoteCommander` OR `DungeonSelfClear`), which is also what
  a real player-led run card passes (a player-led run cannot start without `DungeonSelfClear`). Off build: a stub.
- Shared with R1: `Outcome`, `Emit`, `Refused`, `InBattleground` and the hire predicate moved from R1's file-local helpers to
  `TbPlayerCommander.h`/`.cpp` (`HiredByCaller`), so the bind and the orders read one implementation; no behaviour changed.
- The off text: `PlayerOrderOffText` in the pure header names the key that really blocks the card (the remote commander for an
  in-party card, the self-clear key for a player-led one) and offers no word the allowlist refuses; the shared `OrderOffText`
  promises the run leader's `enter`/`summon`, which `.bot cmd` answers `unknown-verb`.
- Dispatch: `if (verb == "cmd")` next to `commander`; `.bot help` gains the `.bot cmd` row under `cmdr::SurfaceOn()`.
- Addon: `RegisterAddonVerbsCommander` registers `cmd` (advertises `cmd`), and the commander/cmd verbs share one capture helper
  (`HandleCapturedVerb`), so both transports answer the same `Outcome`.
- Switch: `AiPlayerbot.RemoteCommander` stays default `0`; no new key.

## Tests

- `forever/tools/test_player_commander.cpp` (standalone g++, `-I forever/src -I .`): 542 checks, 0 failed. Failing case first
  `cmd_refuses_unowned_bound_bot` (a card whose second member is a pool bot answers `not-yours` naming it; fails on dev because
  `OrderFacts`/`JudgeOrder` do not exist), plus `valid_order_accepted`, `cmd_allowlist_rejects_unknown_and_token`,
  `cmd_place_cursor_refused`, `order_off_inparty_when_remote_0`, `order_needs_the_surface_and_a_card`,
  `battleground_refused_after_the_switch`, `cmd_refuses_in_run_member`, `cmd_accepts_the_callers_hire`,
  `read_cmd_reply_stance_and_engage`, `read_cmd_reply_bot_scope`, `read_cmd_reply_error`, `read_cmd_reply_place_rows`,
  `read_cmd_reply_waiting_head`, `read_cmd_reply_tasks`, `read_cmd_reply_is_bounded`, `read_cmd_reply_no_reply`,
  `read_cmd_reply_error_before_a_head_is_not_the_answer`, `read_cmd_reply_result_words_after_the_scope`,
  `read_cmd_reply_read_head_keeps_its_payload`. The reply cases use the real lines of TB-COMMANDS.md sections 14, 20 and 23.
- `forever/tools/test_player_commander_wiring.py`: 30 tests OK, all mutations caught. New pins that Dispatch routes `cmd`, the handler runs `cmd::HandleCmd` on a
  session-bound `SessionCapture` (and holds no `run::Issue`), the owner rule runs before the order, the words are gated before
  the card, the answer goes through the one `Emit`, the addon registers `cmd` and the docs list the round. Mutations
  `owner-check-skipped`, `allowlist-open`, `cursor-allowed`, `reply-error-as-ok`, `stray-error-refuses-an-order`,
  `scope-takes-last-word` and `read-head-payload-dropped` turn the unit test red. The binding-kind precedence and the pending
  cursor cancellation are pinned too.
- The R1/R1b cases are unchanged except the two pins that name the now-shared `HiredByCaller` and the `Outcome` declaration in
  the header (one definition, not two).

## Docs

`docs/play/commands/commander.md` (the Orders section: the word list, the rules, the refusal table, the answer shapes; the "Not
on ForeverCore Yet" list trimmed to `.bot run` and the view), `docs/play/commands/README.md` (the row),
`forever/docs/TB-COMMANDS.md` (section 1a row), `docs/play/commands/addon.md` (`cmd` verb).

## Build

`TORTOISEBOTS_SLICE1=ON`: the new file and the touched files compile. `TORTOISEBOTS_SLICE1=OFF`: the new file answers the stub and
the touched files keep their stubs. `tbf-premerge`: see the report.

## Live check (owed, not run here)

From an R1 Remote binding (non-GM, `AiPlayerbot.RemoteCommander = 1`), away from the bots on the same map:

1. `.bot cmd move <x> <y> <z>` -> the bots walk there; `.bot cmd stay`, `.bot cmd follow`.
2. Select a mob near the bots, take its guid from a GM `.tb state`, `.bot cmd attack <guid>` -> they fight.
3. `.bot cmd place line here` -> ok; `.bot cmd place line cursor` -> `unsupported`; `.bot cmd tele` -> `unknown-verb`;
   `.bot cmd move #p1 1 2 3` -> `usage`.
3b. Type `place line cursor` in party chat (a pending placement), then within 30 s `.bot cmd stay`: the chat gets the
   `cancelled` notice, and the order's answer is an ok (never `refused cancelled`).
3c. `.bot cmd aoe status` prints `state=<on|off>`; a bare `.bot cmd rally` prints `set=`/`pos=`; `.bot cmd cc skull <guid>`
   answers `family=` after the bot scope in chat (the ACK scope stays `bot:<Name>`).
4. A GM-made `.tb master party <poolLead> <player>`, then `.bot cmd stay` -> `not-yours`.
5. `.tb commander status` shows the orders on the card (the `.tb cmd` body's `NoteRunOrder`).
6. With `AiPlayerbot.RemoteCommander = 0` the same card answers `disabled`.

Quote the lines.

## Limits

- `.bot cmd` takes no `#token` (the `.tb` surface's), no `cursor` placement (the GM surface owns the ping reader) and no
  `summon|ritual|scout|enter`.
- The order's own reply says how many bots took it; the bot-side result is the `.tb cmd state` read and `.tb state`'s `ord=`.
- `.bot run` (R3) is not here: a running run refuses every order (`in-run`), a paused one accepts them (R3 makes the pause
  reachable from `.bot`).

## Fix round (round 2 review)

- `lootmethod` works on an in-party binding. `SetLootMethodForParty` took the bound lead bot as the actor, but the core's
  `HandleSetLootMethodOpcode` acts for the session's own character and only when it leads the group; an in-party bind requires
  the CALLER to lead, so every one of its `lootmethod` orders was refused `lead-unavailable`. The order now resolves the actor
  by the pure `LootMethodActorFor(callerLeads, leadLeads)` (TbRunTasksPure.h): the caller when the caller leads, else the lead
  bot, else `lead-unavailable`; the packet goes through that character's session (`TbCmdTasks.cpp` passes the sender). A master
  loot leader is the group's own leader guid. The run path (`tasks::SetLootMethod`) passes no caller: its lead bot leads.
  Tests: `lootmethod_actor_follows_the_group_leader` (test_run_tasks.cpp) and
  `test_the_loot_method_goes_through_a_session_whose_character_leads` (test_slice9_doors_wiring.py).
- The ack counts what happened. `ReadCmdReply` took the head's `bots=` (addressed) as the count; for `aoe`-style tactical
  orders and placements the end record's `ok`/`placed`/`released` is the executor's confirmed number. The count (chat line and
  wire ACK) and the new `refused` are read from the end record; `CmdOkLine` builds the one human line both transports share.
  Tests: `read_cmd_reply_confirmed_count_is_what_took_the_order`, `read_cmd_reply_place_with_nothing_placed`,
  `read_cmd_reply_end_without_a_count_keeps_the_head`, the updated `read_cmd_reply_place_rows`/`read_cmd_reply_is_bounded`;
  mutations `confirmed-count-ignored`, `refused-count-dropped`.
