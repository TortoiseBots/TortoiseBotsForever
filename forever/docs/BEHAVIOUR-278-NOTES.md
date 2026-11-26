# Behaviour baselines (#278): bot deaths, trips and items next to the players' shares

Spec: `~/TortoiseBots-audit/specs/SPEC-tbf-278-behaviour-baselines.md`. Branch `feat/278-behaviour-baselines` from `tbf/dev` 30b5943df.
The player side is the published aotc data set already in the repo (`forever/data/aotc/behaviour-stats.csv`, PR #271).

## What it is

The module counts three things the bots do — deaths by cause, trips and items used — and compares each kind's share with the
players' published share. The counters live in memory (one fixed 3 x 8 tally under one mutex, about 1.5 KB of JSON a minute, no
database read or write anywhere), the block rides `SERVER_INFO` once a minute, the Server tab draws three panels plus a far-off
note, and `GET /api/v1/behaviour` serves the same block. Nothing here changes what a bot does.

## Decisions

| Decision | Why |
| :--- | :--- |
| Player per mille = `pct` x 10 exactly as published, never renormalised | The site rounds; the csv sums to 99-101 % per group and the module keeps that. |
| Bot share = count(kind) / sum of the group's *wired* kinds | A kind the engine cannot produce (`summon`, `portal`) must not dilute the shares. |
| A kind is judged only from 50 events in its group | A share from a handful of deaths says nothing. |
| Far off = 10 points of share, or (for a kind players use at 5 %+) below a third / above triple | Named in the spec; both rules required, the absolute one catches kinds under the 5 % floor. |
| A death's cause is read in the order environment → player → inside an instance → monster | Matches the published categories, with "dungeons and raids" read as "died inside an instance", so a player kill in a dungeon stays "other players". |
| A death with no known killer is counted apart (`unknown_deaths`), not as a monster | The engine has no attacker to name; guessing would inflate the monster share. |
| Counted bot = no active player master and not in a battleground | The engine's own rule for its death count, so the tally measures the pool and hired bots without a player at the keys. |
| A hearth counts when the cast starts | The csv counts trips, not completed teleports; a fight that interrupts it is not subtracted. |
| Items: flags first, then the action name, then the consumable subclasses (bandage 7, elixir 2) | One place (the successful `UseItemInternal`) sees every bagged use; flasks, scrolls and protection potions are not a published kind and are dropped. |
| Free meals (item cheat) count as the meal kind and separately (`cheat_meals`) | They are still a meal, but not an item taken from a bag. |
| The tally is in memory for the process, lost on restart, not reset by a reload, resumed when the key goes 0 → 1 | Persistence and a reset command are follow-ups; a long test session is what the issue needs. |
| The block is optional in `SERVER_INFO`; no protocol bump | Same as `pool_census`: an older daemon ignores it. |

## Hooks (one call each, listed flat in engine files)

| Event | File | Anchor |
| :--- | :--- | :--- |
| Death | `ai/playerbot/PlayerbotAI.cpp`, `PlayerbotAI::UpdateAI` | After `deathHandled_ = true;`, before `StopMoving()` (the last killer is still set there) |
| Flight | `ai/playerbot/strategy/actions/MoveToTravelTargetAction.cpp` | Right after `logEvent(ai, "TaxiFlight", ...)`, reached only once `ActivateTaxiPathTo` succeeded |
| Hearth | `ai/playerbot/strategy/actions/UseItemAction.cpp`, `UseHearthStoneAction::Execute` | Inside `if (used)`, next to `logEvent(ai, "UseHearthStoneAction", ...)` |
| Any bagged item use | `ai/playerbot/strategy/actions/UseItemAction.cpp`, `UseAction::UseItemInternal` | Inside `if (successCasts > 0)`, directly before `RESET_AI_VALUE2(uint32, "item count", itemId)` |
| Free meal | `ai/playerbot/strategy/actions/UseItemAction.h`, `DrinkAction::Execute` / `EatAction::Execute` | The six meal starts in the `HasCheat(BotCheatMask::item)` branches only: the cast, the "eat and drink at the same time" aura, and the seated-over-the-other-meal aura |

Summon and mage portal have no hook: `AcceptSummonAction` has no body and the summon request packet is unported, and ForeverCore has
no bot portal-use handler. Both stay in the table as `wired = false` with that reason, and the page shows "not possible on this build".

## Known limits

- A player's pet or guardian that lands the killing blow has a creature entry, so its kill counts as a monster (or an instance) kill.
- A hearth interrupted by a fight still counts (documented above).
- The unknown-killer bucket is a single number; the causes in it are not split.
- Potion uses depend on what bots hold and use: the engine's potion upkeep step does not run on Forever (`TbUpkeepPure.h`
  `RunsOnForever`), so a low potion share can mean "did not use" as much as "held none".
- Pool bots walk to their destinations (`FlightErrandPolicy`), so flights are expected far below the players' 70 %.
- The three findings the endpoint shows from day one, before any live run: summon and portal are not possible on this build; potion
  counts depend on what bots hold (above); flights are expected far below because pool bots walk.

## Live check

The two-hour run on a test server (section 10 of the spec): the JSON, the three hourly log lines and the switch check go here once the
lead has run it.
