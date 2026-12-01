# Behaviour baselines (#278): bot deaths, trips and items next to the players' shares

Spec: `specs/SPEC-tbf-278-behaviour-baselines.md`. Branch `feat/278-behaviour-baselines` from `tbf/dev` 30b5943df.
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
| Bot share = count(kind) / sum of the group's *wired* kinds | A kind outside the counted set (`summon`, `portal`) must not dilute the shares. |
| A kind is judged only from 50 events in its group | A share from a handful of deaths says nothing. |
| Far off = 10 points of share, or (for a kind players use at 5 %+) below a third / above triple | Named in the spec; both rules required, the absolute one catches kinds under the 5 % floor. |
| A death's cause is read in the order environment → player → inside an instance → monster | Matches the published categories, with "dungeons and raids" read as "died inside an instance", so a player kill in a dungeon stays "other players". |
| A death with no known killer is counted apart (`unknown_deaths`), not as a monster | The engine has no attacker to name; guessing would inflate the monster share. |
| Counted bot = no active player master and not in a battleground | The engine's own rule for its death count, so the tally measures the pool and hired bots without a player at the keys. |
| A hearth counts when the cast starts | The csv counts trips, not completed teleports; a fight that interrupts it is not subtracted. |
| Items: flags first, then the action name, then the consumable subclasses (bandage 7, elixir 2) | One place (the successful `UseItemInternal`) sees every bagged use; flasks, scrolls and protection potions are not a published kind and are dropped. |
| Free meals (item cheat) count as the meal kind and separately (`cheat_meals`) | They are still a meal, but not an item taken from a bag. |
| A combined meal is one food and one drink | The cheat paths add both auras; each aura counts as the kind it restores (`24005` food, `24355` drink), so neither kind is doubled and neither is lost. |
| The use check counts from the switch, not from world uptime | A key turned on two hours into the world would otherwise report every potion "missing" the moment it starts; the block carries `counted_s` so the page shows the same clock. |
| The tally is in memory for the process, lost on restart, not reset by a reload, resumed when the key goes 0 → 1 | Persistence and a reset command are follow-ups; a long test session is what the issue needs. |
| The store runs only in the engine build | Every event hook is engine-only (`forever/SLICE-W4.txt` plus the slice host); with `TORTOISEBOTS_SLICE1=OFF` the key is ignored, no block is sent and no use check can fire from a tally nothing feeds. |
| The block is optional in `SERVER_INFO`; no protocol bump | Same as `pool_census`: an older daemon ignores it. |

## Hooks (one call each, listed flat in engine files)

| Event | File | Anchor |
| :--- | :--- | :--- |
| Death | `ai/playerbot/PlayerbotAI.cpp`, `PlayerbotAI::UpdateAI` | After `deathHandled_ = true;`, before `StopMoving()` (the last killer is still set there) |
| The killer feed that death hook reads | `forever/src/host/TbHostBehaviourFeed.cpp`, called from `TbScripts.cpp` `tortoisebots_unit` | `OnUnitDeath` records the killer and `OnDamage` the last attacker for a bot (`PlayerbotAI::SetLastKiller` / `NoteDamager`), the calls the removed host adapter used to make; without them every death is "no known killer". The unit script cannot include the AI itself (TbScripts compiles in both builds, the AI only in the slice build), so the feed is a slice host call |
| Flight | `ai/playerbot/strategy/actions/MoveToTravelTargetAction.cpp`, `RpgSubActions.cpp` (`RpgTaxiAction`) | Right after the `ActivateTaxiPathTo` that returned true: every taxi activation a counted bot starts is one trip. The companion route in `PlayerbotAI::UpdatePartyFlight` is not counted: its eligibility gate requires an active player master, and a master-led bot is not a counted one |
| Hearth | `ai/playerbot/strategy/actions/UseItemAction.cpp`, `UseHearthStoneAction::Execute` | Inside `if (used)`, next to `logEvent(ai, "UseHearthStoneAction", ...)` |
| Any bagged item use | `ai/playerbot/strategy/actions/UseItemAction.cpp`, `UseAction::UseItemInternal` | Inside `if (successCasts > 0)`, directly before `RESET_AI_VALUE2(uint32, "item count", itemId)` |
| Free meal | `ai/playerbot/strategy/actions/UseItemAction.h`, `DrinkAction::Execute` / `EatAction::Execute` | The six meal starts in the `HasCheat(BotCheatMask::item)` branches only: the cast, the "eat and drink at the same time" aura, and the seated-over-the-other-meal aura; each records the kind of the aura it adds (`24005` food, `24355` drink), so a combined meal is one food and one drink |

Summon and mage portal have no counting hook: the summon service answers a bot a player drives (the accept-on-group-invite
hook and `.bot summon`), and a portal is followed only by a bot with an active player master; the counted-bot rule excludes
those bots, so neither event can be counted by a bot playing on its own. Both stay in the table as `wired = false`, and the
page shows "not possible on this build" (meaning "not measured here").

## Known limits

- A player's pet or guardian that lands the killing blow has a creature entry, so its kill counts as a monster (or an instance) kill.
- A hearth interrupted by a fight still counts (documented above).
- The unknown-killer bucket is a single number; the causes in it are not split.
- Potion uses depend on what bots hold and use: the engine's potion upkeep step does not run on Forever (`TbUpkeepPure.h`
  `RunsOnForever`), so a low potion share can mean "did not use" as much as "held none".
- Pool bots walk to their destinations (`FlightErrandPolicy`), so flights are expected far below the players' 70 %.
- A bot following its master's flight is not counted (the route requires an active player master), so a party that flies together adds no trip for its bot members.
- The three findings the endpoint shows from day one, before any live run: summon and portal are not counted on this build (both
  are taken only by a master-led bot); potion counts depend on what bots hold (above); flights are expected far below because
  pool bots walk.

## Live check

The two-hour run on a test server (section 10 of the spec): the JSON, the three hourly log lines and the switch check go here once the
lead has run it.
