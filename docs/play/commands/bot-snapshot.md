---
id: play-commands-bot-snapshot
title: Bot Snapshot
category: play
summary: The GameMaster read-out that answers what a bot has — class, spec, level, every spent talent, and every worn item with its item level, required level, quality, stats, enchant id and source — without changing the bot.
tags: [commands, diagnostics, talents, gear, benchmarks]
relates_to:
  - play-commands
  - play-commands-roster-and-hiring
  - play-commands-bot-panel
---

# Bot Snapshot

`.tb snapshot` answers, as data, what a bot has: class, spec and level; every spent talent; and every worn item with the
item level, required level, quality, stats and enchant id. It exists so a tool can judge bots against what real players
have — talents by level, gear realism, stat priority, enchants — without opening the bot's character or changing anything.

Nothing is written: no talent point is spent, no item is equipped, no config is reset. The command is read-only and may be
run on a live bot, in combat or not.

## Usage

```
.tb snapshot <bot> [#token]
.tb snapshot party [leader] [limit=<1-10>] [page=<n>] [#token]
```

`party` with no leader follows the same rule as `.tb state`: the bots bound to the caller. A caller may snapshot a bot it
owns or one in a party it leads; the console may read any bot. Another player's character is never a target — the command
reads bots only — and the answer carries no name it was not allowed to read.

A page holds at most ten bots: `limit=` (default five) and `page=` (from 1) walk a large party, and the end line says
whether another page follows. A single bot answers on page 1. A reply is also bounded as a whole — at most 700 records in
all, the `bot` lines included — so a bot whose talent config holds more can never flood the session: the reply then stops
adding bots, `bots=` counts the ones it showed, the end line counts every record left out (`omitted=`) and says `trunc=yes`
when that happened (`omitted=0 trunc=no` otherwise), and each `bot` line counts only the rows that follow it.

## The answer

`snapshot-begin`, then per bot one `bot` line, its `talent` lines and its `item` lines, then `snapshot-end`.

- `bot name= class= spec= spec_src= level= talents= items=`
- `talent bot= id= kind= spell= rank= max= tab= name=` — `id` is the talent's id (or the trait node id for a talent the
  old talent table has no row for), `kind` says which of the two (`talent` or `node`) so a tool never confuses them,
  `spell` the rank-1 spell id, `rank` the points spent, `max` the talent's maximum, `tab` the tree (0-2, empty outside the
  three trees) and `name` the spell's name.
- `item bot= slot= item= ilvl= req= quality= enchant= temp= bonus= stats= source=` — `slot` is the equipment slot (0-18),
  `item` the item id, `req` the required level, `enchant` the permanent enchant's id (`0` when none), `temp` the
  temporary enchant's id (an oil or a poison, `0` when none), `bonus` the random bonus-list id the item was rolled from
  (`0` when none), `stats` the item's own `<type>:<value>` pairs (the game's stat numbering: `3` agility, `4` strength,
  `5` intellect, `6` spirit, `7` stamina, `41` healing, `42` spell damage, `45` spell power) and `source` where the item
  came from. `spec_src` is `bot` when the bot picked that spec and `class` when the class fallback answers for it.

The item level, required level, quality and stats are the worn item's own, as the game shows them: a piece with a random
suffix or a bonus list reports what that piece has, never its base template.

```
snapshot-begin #b1
bot name=Mtank class=warrior spec=arms spec_src=bot level=19 talents=3 items=4
talent bot=Mtank id=127 kind=talent spell=772 rank=3 max=3 tab=0 name=Improved%20Rend
talent bot=Mtank id=130 kind=talent spell=16462 rank=1 max=5 tab=0 name=Deflection
item bot=Mtank slot=0 item=1029 ilvl=30 req=0 quality=2 enchant=0 temp=0 bonus=0 stats=5:5;7:6 source=spawn
item bot=Mtank slot=4 item=6502 ilvl=25 req=20 quality=2 enchant=0 temp=0 bonus=0 stats=3:2;7:3 source=unknown
snapshot-end count=5 records=5 bots=1 matched=1 page=1 limit=5 more=no omitted=0 trunc=no target=Mtank #b1
```

`source` says what the module knows, and never guesses. Only the generated spawn kit is tracked: `spawn` is the piece the
kit put in that slot on a fresh pool spawn or a level-up top-up and that is still there — matched by the item itself, so a
same-entry replacement in that slot answers `unknown` again. Loot, a vendor purchase, an item given by a player and a piece
worn since an earlier session answer `unknown`.

The full command table, with every key and refusal, is `forever/docs/TB-COMMANDS.md` (section 25).

## How it relates to the other read-outs

`.tb state` is the live picture of what a bot is doing (health, target, movement, strategies) and carries the spec name and
the worn item ids; `.tb gear show` is the equipment metric (resistances and a spec score); `.tb talents` spends free points
and prints a summary. `.tb snapshot` is the one read-out that carries the whole static picture — talents with their ranks,
and items with their level, quality, stats and enchant — in one bounded, pageable reply for a tool to read.
