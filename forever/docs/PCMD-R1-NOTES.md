# PCMD R1: the player commander's binding (`.bot commander bind|unbind|status`)

TBF #300 round R1. Spec: SPEC-tbf-300-player-commander.md section 1. Base: `tbf/dev` at `30b5943df` (PR 364 merged).
Branch `feat/300-r1-commander-bind`.

## What was built

- The rule: `forever/src/host/player/TbPlayerCommanderPure.h` (`cmdr::BindFacts`, `cmdr::JudgeBind`, `cmdr::DecideBind`,
  `cmdr::OwnerOfAll`, `cmdr::FirstNotOwned`, `cmdr::FirstForeign`, and the unbind answer `cmdr::UnbindFacts`/`cmdr::UnbindLines`
  with `cmdr::StayOutcome`). Core-free; the refusals are answered in one fixed order
  (usage, unsupported, disabled, battleground, already-bound, not-found/not-a-bot, not-grouped, raid, in-party,
  not-in-party, not-leader, player-in-party, unnamed-bot, the first member the owner rule refuses, the first member the
  ownership guard refuses). The owner rule walks **every** member, the lead included.
- The host: `forever/src/host/player/TbPlayerCommander.cpp` / `.h`. `player::cmdr::Gates()` reads the three switches;
  `HandleCommander` reads the live party (no group change), calls the shared write body, answers one `Outcome` (human
  lines, then one `TBM:ACTION_ACK`/`TBM:ACTION_ERR`) over chat or, with the sink set, the addon channel.
- The shared write body: `h3::ApplyMaster(commander, bots, leader, rows)` in `forever/src/host/TbOrders.cpp`, declared in
  `TbH3.h` with `MasterRow`. `.tb master` and `.bot commander bind` both call it: `BindBotMaster`/`ClearBotMaster`,
  `SetCommander`, the per-bot BG kind, the `rekit` enqueue (`h3::QueueRekit`, a new `TbOrdersApi.h` call) and one
  `cmd::NoteMaster`. `.tb master` keeps its exact records, now printed from the rows.
- Unbind ends the binding through `cmd::ReleasePlayerBinding` (TbCmdBinding.cpp): the release set is the saved record's
  members plus h3's live pairs (`life::ReleaseSet`), the lead first, so a member that left the lead's party, was kicked, or
  is offline leaves the record and the stored row too (`store::Erase`), with no party surgery and no `ClearBotMaster` (the
  master stays the caller's; `.tb master none` clears it). The table's entry is read with `StoredCommander`, not
  `CommanderGuid`: `life::ReleaseClearsEntry` ends every entry the binding really wrote, so an offline member's entry goes
  with the release instead of becoming valid again on a re-login under the same master (a group-hook release and a bg
  member's release end it the same way). The online bots get `h3::QueueRekit`; the lead gets one `stay`, and only when the
  release really took it and the caller is still its host master (`life::MayHoldAfterRelease`): a record lead another
  commander holds by now is not part of the release and no stay is queued under that commander. The stay's answer is read:
  the pure `cmdr::UnbindFacts`/`cmdr::UnbindLines` states the release, and a refused hold (its code and detail), an offline
  lead or a lead that answers another commander is reported as such with `.bot stay <Lead>` as the recovery where one
  exists, never as a group that holds. The release answers `ReleaseResult`: nothing to release (`not-bound`), ended with the
  stored row gone, or ended while the row's DELETE is not confirmed (it failed, or the database never answered) - the answer is then an ERR,
  `release-incomplete`, with the same words the upkeep's retry makes true, because a restart before the retry lands can restore it. A bind the host
  half-refused rolls back with the binding-only release (`ReleaseBinding`), all or nothing.
- A bind reads the authoritative presence (`cmd::BindingBusy`: a recorded release waiting for the tick, h3's pairs, or a
  record with a lead or member) instead of the order view `ResolveBinding`, so a bind between a group hook and the cleanup
  tick answers `already-bound` instead of dropping the pending cleanup and carrying the old bots along.
- Addon: the addon channel's dedicated `commander` verb (`TbPlayerCommanderAddon.cpp`): the same handler with
  `player::SetReplySink` set, every captured line sent as an addon message; `RegisterVerb` advertises `commander`, plus
  `commander:bind`, `commander:unbind`, `commander:status`.
- `player::Dispatch` routes `commander` before the unknown-verb refusal; `.bot help` shows the three rows when
  `cmdr::SurfaceOn()` (RemoteCommander or DungeonSelfClear).
- Native ForeverCore code in `forever/src/host/player/`: no `compat/` include, no direct database query, zero core changes,
  no CMake edit (GLOB_RECURSE). Both new sources sit behind `TORTOISEBOTS_SLICE1`; the OFF build keeps the `.bot` word the
  core's and links its own empty definitions.

## Fix: the gate read a configuration nobody loads

A live check refused every `.bot commander bind` with `disabled: In-party bindings are off ...` although
`AiPlayerbot.RemoteCommander` and `AiPlayerbot.DungeonSelfClear` were `1`. `Gates()` read `PlayerbotAIConfig::instance()`,
a function-static object that is never `Initialize()`d, so its three switches were the C++ defaults; the engine loads
`sPlayerbotAIConfig` (`TbEngineBrain.cpp` calls `Initialize()` on its first brain). `Gates()` now reads
`sPlayerbotAIConfig`, so a reloaded key takes effect on the next command. A module-wide wiring test
(`test_aiplayerbot_config_wiring.py`) fails if a source reads the uninitialized copy again.

## Tests

- `forever/tools/test_player_commander.cpp` (standalone g++, `-I forever/src -I .`): 317 checks. The failing case is
  `bind_refuses_foreign_member_not_lead`: a Remote party whose lead is owned and whose third member is a pool bot answers
  `not-yours` naming it. It fails on `tbf/dev` because neither the header nor `DecideBind` exists there. Also every row of
  the refusal table with its code and text, the three precedence pairs (4 over 5, 9 over 11, 13 over 14), the two gates,
  the whole-member owner rule, the two foreign codes, the case list the spec names, and the unbind answer's three states
  plus the incomplete release (`unbind_says_an_incomplete_release`) and the lead that was reassigned
  (`unbind_holds_only_a_lead_it_released`).
- `forever/tools/test_player_commander_wiring.py`: Dispatch routes `commander`; `HandleMaster` and `.bot commander bind`
  both call `ApplyMaster`; the shared body owns every write; the bind is all-or-nothing; unbind keeps the master, clears the
  entry the table holds (never only the live pair), answers `release-incomplete` for a row whose DELETE is not confirmed, holds only a lead it
  released, and counts only the bots it released; the pure header stays core-free; the new files name no compat helper and
  no raw query; `RegisterAddonVerbsCommander` is called from `TbScripts.cpp`; the help rows are gated; the unit cases are
  named. Mutations (`PLAYER_CMDR_MUTATE=1`): `owner-check-lead-only`, `bg-check-dropped`,
  `remote-gate-uses-inparty`, `unnamed-bot-skipped`, `already-bound-dropped`, `unbind-claims-a-refused-hold`,
  `unbind-acks-a-kept-row`, `unbind-holds-a-reassigned-lead`. `cmd_binding_life_check.cpp` covers `life::BindingPresent`,
  `life::ReleaseSet` (a departed or offline record member is released; the lead comes first, each guid once),
  `life::ReleaseClearsEntry` (a miniature of the table and its filtered read: the offline member's entry is cleared, so the
  re-login cannot revive it, and another commander's entry stays), the live unbind shape (four saved members, one logged
  out: the release set and the count the answer reports are the four that were really cleared, and the re-login revives
  nothing) and `life::MayHoldAfterRelease`; 213 checks.
- `forever/tools/cmd_binding_store_check.cpp` (standalone g++, the store's own translation unit against the fakes): the
  delete is confirmed by a targeted `SELECT COUNT(*)` read-back, so a failed statement, a failed schema probe and a
  read-back the database never answered are all `EraseResult::Pending`: the row is kept out of `Rows()`, the release says
  `release-incomplete`, and `RetryErases()` deletes it once the database answers. `EraseResult::NotStored` is persistence
  off or an answered "the table is not there"; `EraseResult::Deleted` only after the read-back confirms it. The fakes
  carry the characters/world guard's symbols (`WorldDatabase`, the transaction surface), so the check builds against the
  merged host guards. 87 checks.
- `forever/tools/test_aiplayerbot_config_wiring.py`: no C++ source in the module calls `PlayerbotAIConfig::instance()`
  (the function-static copy nothing initializes), and `player::cmdr::Gates()` reads `sPlayerbotAIConfig` plus the three keys.
- Existing `.tb master` tests: `test_master_bind_pure.cpp` is untouched and green. The two wiring pins that looked for
  `SetCommander`/`NoteMaster`/`IsBgBind` literally inside `HandleMaster`'s braces had to follow the extraction: the same
  assertions now check `ApplyMaster`'s body and `HandleMaster`'s call, because the extraction the spec asks for moves those
  statements out of `HandleMaster` by construction (`test_cmd_p1_wiring.py`, `test_bg2_wiring.py`).

## Build

`TORTOISEBOTS_SLICE1=OFF` compiles (the `.bot` word stays the core's; `TbPlayerCommander.cpp` and its addon file compile
to their stubs). On `TORTOISEBOTS_SLICE1=ON` every translation unit of this round compiles: `TbScripts.cpp`, `TbOrders.cpp`
(which also holds `player::cmdr::Gates()`), `TbPlayerCmd.cpp`, `TbPlayerCommander.cpp` and `TbPlayerCommanderAddon.cpp`. The
new player file reads no bot configuration itself, so it needs no compat pre-include; `Gates()` reads the loaded
`sPlayerbotAIConfig` singleton (the one `Initialize()` fills), never the uninitialized `PlayerbotAIConfig::instance()` copy.

The ON build still stops, in files this round does not touch: `ai/playerbot/strategy/actions/ReviveFromCorpseAction.cpp`,
`MovementActions.cpp`, `ReleaseSpiritAction.cpp`, `ChooseTravelTargetAction.cpp` and `strategy/rogue/RogueActions.cpp` fail on
the unported variadic log calls. That is PR 364's compat removal, which the core owner is finishing.

## Live check (owed, not run here)

No server was built or started for this round; the lines below are the spec's live check, to run on the test server with
`AiPlayerbot.RemoteCommander = 1`:

1. Non-GM account (security 0) with four own characters: `.bot add` x4, promote the tank bot, `/leave`.
2. `.bot commander bind <Tank>` -> the ok line with 4 and the ACK; `.tb commander status` (GM) shows
   `binding cmd=<player> ... inparty=no`; `.bot commander status` lists them.
3. A second non-GM account's `.bot commander bind <Tank>` -> `foreign-bot`/`not-yours`.
4. `.bot commander unbind` -> the card is gone and the bots stay grouped.
5. `inparty`: rejoin, `.bot commander bind <Tank> <B> <C> <D> inparty` -> ok; with one bot unnamed -> `unnamed-bot`.
6. `AiPlayerbot.RemoteCommander = 0`: Remote bind -> `disabled`; in-party bind -> ok.

## Limits

- Round R1 is the binding only: `.bot cmd` (R2), `.bot run` (R3) and `.bot commander view` (R4) are not here; `view`
  answers `unsupported` and `raid` answers `unsupported` (the GameMaster uses `.tb master`/`.tb layout`).
- Owner-only, as the spec ships it: a hired companion is not the caller's character, so a party holding one answers
  `not-yours`. The open question (spec section 6) is whether a hire whose master is the caller should count as owned;
  allowing it is one extra fact in `JudgeBind` and the R2 check.
- The bind never changes a group; a player makes the Remote shape with the client (invite, promote the lead, leave).
