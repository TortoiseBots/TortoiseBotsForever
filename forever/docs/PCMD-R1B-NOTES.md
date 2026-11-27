# PCMD R1b: hired companions in the commander binding

TBF #300 round R1b. Spec: SPEC-tbf-300-player-commander.md section 6 (owner decision 2026-11-26: hires allowed).
Base: `tbf/dev` with R1 merged (PR 377). Branch `feat/300-r1b-hires`.

## What was built

- The rule: `cmdr::Member` in `forever/src/host/player/TbPlayerCommanderPure.h` gained `hireOfCaller`, and the owner row is now
  `cmdr::MemberOwned`: a member passes when `Decide` allows it, or when the hire ledger's recorded hirer is the caller and
  `Decide` answered `not-yours`. `FirstNotOwned`/`OwnerOfAll` read it, so the row still walks every member, the lead included.
  Only the `not-yours` row is covered: an in-run hire keeps `in-run`, and a character that is not a host bot keeps `not-a-bot`.
- The shape: `FirstHireOutOfParty` refuses a hire in the Remote shape (`hire-in-party`, the member named), because a Remote
  party is made by leaving the lead's party and the hire lifecycle reads that departure as a dismissal (logoff and character
  deletion). The row sits after the owner row (an in-run hire still answers `in-run`) and before the ownership guard. A hire
  that the ledger no longer records for this caller is no hire at all: the owner row answers `not-yours` for it as before.
- The host: `forever/src/host/player/TbPlayerCommander.cpp` reads the fact per member with `HiredBy(caller, bot)`, which is
  `HireLifecycle::Instance().GetMaster(bot) == caller` (`runtime/HireLifecycle.h`). The current master guid is not the fact: a
  hire account is not the caller's Battle.net account, so `Decide`'s owner row answers `not-yours` for it, and the ledger's
  recorded hirer is what makes the companion the caller's for the bind.
- The rest of the bind is unchanged: the same refusal table with two rows added (`hire-ending`, then `hire-in-party`), the
  same gates (`sPlayerbotAIConfig`), the same battleground/token rules, the same `h3::ApplyMaster` writes, the same unbind
  release. A hire bound this way gets the caller as its master (already its master) and the commander entry, exactly like an
  owned alt.
- The binding's own end now spares the commander's hires (`cmd::life::ReleaseTakes(isHostBot, hiredByCommander)` in
  `TbCmdBindingLifePure.h`, read in `TbCmdBinding.cpp` with `HiredByCommander`): the in-party release took every bot of the
  party out (`ApplyPartyAction`) and cleared every released bot's master, and the hire lifecycle reads a removed hire as a
  dismissal, so the end of a binding (the lead logged out, the lead left the party, the commander left the party) would have
  logged off and deleted a paid companion. A hire of the commander is left in the party and keeps the hirer as its master;
  only the binding entry goes. A hire of another member is no bot of this binding and is taken as before.
- A saved binding never waits for a character the server no longer has (`cmd::life::DropEnded` in `TbCmdBindingLifePure.h`,
  read in `TbCmdBinding.cpp` with `CharacterGone`): no hire survives a restart (every ledger row a fresh process finds is
  deleted), so a saved row whose lead was a hire would otherwise stay pending forever and answer `already-bound` to every
  later bind. The host reads the character cache - loaded from the `characters` table at startup, kept current by every
  create and delete - and a pending row whose saved lead is gone is expired: the record and the saved row are erased at once.
  A gone member only drops itself from the row; a member that is merely offline keeps the restore's retry path.
- The character cache is not the only end fact (`HireLifecycle::HireEnded` in `runtime/HireLifecycle.h`, read in
  `TbCmdBinding.cpp` beside `CharacterGone`): a dismissal writes the durable 'dismissed' mark and queues the deletion, but
  the deletion can be deferred or abandoned - a session that never closes, an unreadable auction or guild query, a guild the
  companion leads - and the character stays in the cache. The lifecycle remembers every recorded end in memory
  (`m_ended`, filled by `QueueDeletion`, which every dismissal and the restart's ledger recovery go through) and answers from
  it, so the restore expires such a row too, without a ledger query per tick. The lifecycle test pins that the answer reads the
  remembered ends and never the cache.
- A hire whose end is already queued is refused before any write (`Member::pendingDismissal` and `FirstEndingHire` in
  `TbPlayerCommanderPure.h`, `HireLifecycle::IsDismissalPending` read in `TbPlayerCommander.cpp`): a companion removed from
  its group is queued for dismissal, and the drain re-reads the hire record, never the group, so it deletes the companion on a
  later tick whatever party it stands in by then. A removal, a regroup and an in-party bind inside that window would be
  followed by the deletion. The refusal is `hire-ending`, naming the companion, in both shapes and before `hire-in-party`.

## Tests

- `forever/tools/test_player_commander.cpp` (standalone g++, `-I forever/src -I .`): 381 checks, 0 failed.
  - Failing case `remote_bind_refuses_the_callers_hire`: a Remote party whose second member is a hired companion
    (`verdict == NotYours`, `hireOfCaller`) answers `hire-in-party` naming it, and the hired lead does too. Fails on the
    commit that added the hire fact: there the Remote bind was accepted.
  - `bind_accepts_the_callers_hire_inparty`: the same companion binds in the `inparty` shape, lead and member.
  - `remote_bind_refuses_a_delisted_hire`: a companion the ledger no longer records for this caller (the dismissal drained)
    is refused `not-yours`, so the window between the queued dismissal and its drain never binds it.
  - `hire_does_not_cover_other_rows_or_other_hirers`: a hired member inside a running run still answers `in-run` naming it,
    and another player's hire still answers `not-yours`.
  - `bind_refuses_a_hire_that_is_already_ending`: a hire of the caller with its dismissal queued answers `hire-ending`
    naming it in the in-party shape (member and lead) and in the Remote shape, ahead of `hire-in-party`; a hire of another
    player with a queued end is still `not-yours`.
  - The R1 cases are unchanged.
- `forever/tools/test_player_commander_wiring.py`: 23 tests green. New pins: the pure rule covers only the not-yours row, the
  hire row follows the owner row and precedes the ownership guard, the host sets `hireOfCaller` from `HiredBy`, `HiredBy`
  reads the ledger (`GetMaster`, the caller's guid) with the include, the release spares the commander's hires (both the
  party kick and the master clear consult `L::ReleaseTakes`), and the host reads `IsDismissalPending` after the hire fact
  with the `hire-ending` row between `FirstNotOwned` and `FirstHireOutOfParty`. Mutations `hire-fact-dropped`,
  `ending-hire-bound` and `remote-hire-accepted` turn the unit test red; all mutations are caught.
- `forever/tools/cmd_binding_life_check.cpp`: 229 checks, 0 failed. New cases `TestBindReleaseTakes` (`L::ReleaseTakes`
  takes a host bot, never the commander's hire, and never a real player) and `TestDropEnded` (a gone lead ends the row, a
  gone member drops only itself, a member merely offline stays, and the pruned row still restores).
- `forever/tools/test_cmd_p2_wiring.py`: 26 tests green. New pin: the pending-row prune reads the character cache (never a
  per-tick query), runs only for an unrestored row and before the commander's own presence is read, and `ExpireRow` erases
  both the record and the saved row; the ended set adds the hire lifecycle's remembered ends, which the lifecycle test pins
  as in-memory and never from the character cache. Mutations `gone-lead-still-waits` and `gone-member-kept` turn the pure
  check red.
- `forever/tools/test_hire_lifecycle_wiring.py`: green. New pins: `HireEnded` and `IsDismissalPending` are defined, every
  recorded end is remembered (`m_ended.insert`), `HireEnded` answers from that set, and the lifecycle never reads
  `sCharacterCache`.

## Docs

`docs/play/commands/commander.md` (player section: hires accepted as yours, the `inparty` note and the `hire-in-party`
refusal, the `hire-ending` refusal for a companion already leaving, the restart expiry including a hire whose character
outlived it, the refusal table), `docs/play/commands/README.md` (the row), `forever/docs/TB-COMMANDS.md` (section 1a row).

## Build

`TORTOISEBOTS_SLICE1=ON`: `TbPlayerCommander.cpp` and `TbCmdBinding.cpp` compile. `TORTOISEBOTS_SLICE1=OFF`: both compile to
their stubs as before. `tbf-premerge` gate: see the report.

## Live check (owed, not run here)

1. Non-GM account, `AiPlayerbot.RemoteCommander = 1`, `AiPlayerbot.DungeonSelfClear = 1`, hires enabled. Hire one companion
   (`.bot hire`), keep it in the party, promote the tank, bind `inparty` naming every bot: the ok line counts the hire.
2. With the same hire as the party's lead and the caller outside it, `.bot commander bind <that lead>` answers
   `hire-in-party` naming it, and nothing is written.
3. A second non-GM account's `.bot commander bind <that lead>` answers `not-yours`/`foreign-bot` naming the hire.
4. `.bot commander unbind`, then `.bot commander status` answers `not-bound`.
5. With `TortoiseBots.Commander.KeepBindings = 1`, bind an `inparty` group whose lead is a hire, restart the server, log back
   in: the companion is deleted with the restart, the saved row is expired (one info line), and `.bot commander bind` of a
   fresh group is accepted rather than answered `already-bound`. Repeat with the companion's deletion stuck (give it an
   auction listing before the restart): the row still expires, because the lifecycle recorded the end while the character
   remains.
6. Remove a bound companion from the party and bind the party again in the same moment (before the dismissal runs): the
   answer is `hire-ending` naming it, and nothing is written.
7. Binds of the caller's own characters (R1's live check) still answer as before.

## Limits

- Hire bind transitions (`HireLifecycle::BeginCommand`/`ConfirmCommand`/`EndCommand`, the bound-hire sweep) are not wired:
  leaving the party of a hire ends the hire (the departure rule dismisses it), so the Remote shape refuses a hire outright
  (`hire-in-party`). The `inparty` binding works while the caller stays in the party, and the binding's own end no longer
  takes the hire out of it (above). Documented in commander.md.
- Round R2's order-time check is not here yet; it reads the same `hireOfCaller` fact when it lands.
