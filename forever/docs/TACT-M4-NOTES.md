# Tactical orders, round M4: `cmd cc` for the whole party

Issue TortoiseBots/TortoiseBotsForever#131, round M4 of `TACTICAL-ORDERS-SPEC.md` (D12, D13), stacked on M3. No core change, no
legacy source edit, no new config key, no kit change (the crowd-control kits are #123's: this round calls their strategy and actions).

## What it does

`.tb cmd cc <mark> <guid>` with no bot named picks the bot and the family from the run's own crowd-control table, then runs the same
`h8::ApplyCcOrder` as `.tb cc` and the run's `cc` verb. `.tb cmd cc clear` with no bot clears every bound bot. Both work without a
dungeon run: before this round `IssueOrder` answered `unsupported` for `cc` when no run stood behind the order.

Grammar (D13, `TbRunOrdersPure.h` `ParseOrder`):

| Text | Parsed |
|---|---|
| `cc moon <guid>` | pick, any family |
| `cc moon <guid> polymorph` | pick, family `polymorph` |
| `cc moon <guid> Mmage` | the bot `Mmage` (not a family word) |
| `cc moon <guid> Mmage polymorph` | unchanged (the run's form) |
| `cc moon <guid> none` | the bot named `none`; a bot named like a family uses `cc moon <guid> <bot> none` |
| `cc clear` | clear every bound bot; the answer is `party <n>` and, when a bot could not be cleared, `failed=<names>` (Codex review) |
| `cc clear <bot> [<mark> <guid>]` | unchanged |

The unit word of both verbs is read like pull and attack: a run handle or the 32-hex guid text (`targetToken`), so a commander can type
what `.tb state` prints. Before this round only a numeric handle parsed.

## The pick (`TbTacticsPure.h` `PickCcBot`, `TbTactics.cpp` `PickCcPlayer`)

Over every (bot, family row) pair of `DungeonRun::kRunCc` the best pair wins: tier A before S before R, then the table order, then the
party order. A pair qualifies when the row is an `autoPick` row, `CcFits(family, creatureType)` holds (an unread type fits polymorph
only), the bot carries the `cc` strategy in its combat kit and knows a rank of the spell (the run's spell tables, `Player::HasSpell`),
and `ai::CcPermissions` of the owner (`h8::CcDeniedForOwner`) does not deny the family's kind. A `prePull` row (Sap) needs the target
and the bot out of combat. No pick: `no-cc-bot` with `name:reason;...` (`dead`, `no-cc-kit`, `no-fitting-spell`, `denied`,
`in-combat`). Answer on success: `result=bot:<name> 1 family=<token>`.

## Run bookkeeping

`DoCc` and `DoCcClear` take the run pointer: `DropPendingCc` and `CcOwnedRecord`/`CcOwnedForget` run only with a run behind the order.
`test_g8_wiring.py` pins follow (`rec->ccOwned`).

## Files

* `forever/src/host/TbTacticsPure.h`: `CcCandidate`, `CcPick`, `CcFamilyFromToken`, `PickCcBot` (it now includes the policy header).
* `forever/src/host/TbTactics.{h,cpp}`: `PickCcPlayer` (live facts: alive, combat, `cc` strategy, known families, deny mask) and its
  engine-not-built twin.
* `forever/src/host/run/TbRunOrdersPure.h`: `ParseOrder` cc forms, the usage text.
* `forever/src/host/run/TbRunOrders.cpp`: `DoCc`, `DoCcClear`, the two `IssueOrder` cases.
* `forever/src/host/cmd/TbCmdOrders.cpp`: the missing-verb list names `cc`.
* `forever/docs/TB-COMMANDS.md`: section 23 "Whole-party cc (M4)".
* Tests: `forever/tools/test_run_orders.cpp`, `test_tactics_pure.cpp`, `test_tactics_wiring.py`, `test_g8_wiring.py` (pins).

## Tests

Failing first: `test_run_orders.cpp` (`cc moon 77` was `invalid`, `cc clear` was `invalid`, a 32-hex guid did not parse) and
`test_tactics_pure.cpp` (no `PickCcBot`). Mutations (`TACTICS_MUTATE=1`): the prePull rule dropped, the deny filter dropped, `none`
treated as a family (pure and parse), cc refused again without a run, the run bookkeeping unguarded, the pick call dropped, `cc clear`
limited to one bot, the host deny read dropped.
