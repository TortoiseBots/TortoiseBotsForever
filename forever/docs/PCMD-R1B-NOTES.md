# PCMD R1b: hired companions in the commander binding

TBF #300 round R1b. Spec: SPEC-tbf-300-player-commander.md section 6 (owner decision 2026-11-26: hires allowed).
Base: `tbf/dev` with R1 merged (PR 377). Branch `feat/300-r1b-hires`.

## What was built

- The rule: `cmdr::Member` in `forever/src/host/player/TbPlayerCommanderPure.h` gained `hireOfCaller`, and the owner row is now
  `cmdr::MemberOwned`: a member passes when `Decide` allows it, or when the hire ledger's recorded hirer is the caller and
  `Decide` answered `not-yours`. `FirstNotOwned`/`OwnerOfAll` read it, so the row still walks every member, the lead included.
  Only the `not-yours` row is covered: an in-run hire keeps `in-run`, and a character that is not a host bot keeps `not-a-bot`.
- The host: `forever/src/host/player/TbPlayerCommander.cpp` reads the fact per member with `HiredBy(caller, bot)`, which is
  `HireLifecycle::Instance().GetMaster(bot) == caller` (`runtime/HireLifecycle.h`). The current master guid is not the fact: a
  hire account is not the caller's Battle.net account, so `Decide`'s owner row answers `not-yours` for it, and the ledger's
  recorded hirer is what makes the companion the caller's for the bind.
- Nothing else changes in the bind: the same refusal order, the same gates (`sPlayerbotAIConfig`), the same
  battleground/token rules, the same `h3::ApplyMaster` writes, the same unbind release. A hire bound this way gets the caller
  as its master (already its master) and the commander entry, exactly like an owned alt.
- The binding's own end now spares the commander's hires (`cmd::life::ReleaseTakes(isHostBot, hiredByCommander)` in
  `TbCmdBindingLifePure.h`, read in `TbCmdBinding.cpp` with `HiredByCommander`): the in-party release took every bot of the
  party out (`ApplyPartyAction`) and cleared every released bot's master, and the hire lifecycle reads a removed hire as a
  dismissal, so the end of a binding (the lead logged out, the lead left the party, the commander left the party) would have
  logged off and deleted a paid companion. A hire of the commander is left in the party and keeps the hirer as its master;
  only the binding entry goes. A hire of another member is no bot of this binding and is taken as before.

## Tests

- `forever/tools/test_player_commander.cpp` (standalone g++, `-I forever/src -I .`): 328 checks, 0 failed.
  - Failing case `bind_accepts_the_callers_hire` (the round's mutation target): a Remote party whose second member is a hired
    companion (`verdict == NotYours`, `hireOfCaller`) binds; the hired lead binds too. Fails on the R1 code because neither
    the field nor `MemberOwned` exists there.
  - `hire_does_not_cover_other_rows_or_other_hirers`: a hired member inside a running run still answers `in-run` naming it,
    and another player's hire still answers `not-yours`.
  - The R1 cases are unchanged.
- `forever/tools/test_player_commander_wiring.py`: 22 tests green. New pins: the pure rule covers only the not-yours row, the
  host sets `hireOfCaller` from `HiredBy`, `HiredBy` reads the ledger (`GetMaster`, the caller's guid) with the include, and the
  release spares the commander's hires (both the party kick and the master clear consult `L::ReleaseTakes`). Mutation
  `hire-fact-dropped` (the pure acceptance replaced by `false`) turns the unit test red; all ten mutations are caught.
- `forever/tools/cmd_binding_life_check.cpp`: 217 checks, 0 failed. New case `TestBindReleaseTakes`: `L::ReleaseTakes` takes a
  host bot, never the commander's hire, and never a real player.

## Docs

`docs/play/commands/commander.md` (player section: hires accepted as yours, the `inparty` note and the Remote limit, the
ownership refusal row), `docs/play/commands/README.md` (the row), `forever/docs/TB-COMMANDS.md` (section 1a row).

## Build

`TORTOISEBOTS_SLICE1=ON`: `TbPlayerCommander.cpp` compiles (the new include is a host header already used by `TbPlayerCmd.cpp`).
`TORTOISEBOTS_SLICE1=OFF`: the file compiles to its stubs as before. `tbf-premerge` gate: see the report.

## Live check (owed, not run here)

1. Non-GM account, `AiPlayerbot.RemoteCommander = 1`, `AiPlayerbot.DungeonSelfClear = 1`, hires enabled. Hire one companion
   (`.bot hire`), keep it in the party, promote the tank, bind `inparty` naming every bot: the ok line counts the hire.
2. A second non-GM account's `.bot commander bind <that lead>` answers `not-yours`/`foreign-bot` naming the hire.
3. `.bot commander unbind`, then `.bot commander status` answers `not-bound`.
4. Binds of the caller's own characters (R1's live check) still answer as before.

## Limits

- Hire bind transitions (`HireLifecycle::BeginCommand`/`ConfirmCommand`/`EndCommand`, the bound-hire sweep) are not wired:
  leaving the party of a hire ends the hire (the departure rule dismisses it), so a Remote binding of hired companions needs
  that work first. The `inparty` binding works while the caller stays in the party, and the binding's own end no longer takes
  the hire out of it (above). Documented in commander.md.
- Round R2's order-time check is not here yet; it reads the same `hireOfCaller` fact when it lands.
