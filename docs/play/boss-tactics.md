---
id: play-boss-tactics
title: Boss Tactics
category: play
summary: Per-boss rules for the classic five-mans (interrupt, kill first, stay behind, avoid a blast), the stand seats that move a party to ground the boss cannot sweep, and Ossirian's crystal in Ruins of Ahn'Qiraj.
tags: [guide, dungeon, boss, tactics]
relates_to:
  - play-dungeons-and-raids
  - play-dungeon-run-leader
  - play-dungeon-reference
---

# Boss Tactics

Boss tactics are per-boss rows read once at startup, applied by a bot that has the opt-in `boss tactics` strategy in
combat. They run on the classic five-mans below. The raid rule engine is in the build too: a bot entering Molten Core,
Blackwing Lair, Naxxramas, Ahn'Qiraj, Zul'Gurub or Onyxia's Lair arms that raid's strategy, and a boss-fight strategy
starts and stops with each encounter. Ruins of Ahn'Qiraj carries the first raid row, Ossirian's crystal; the other
raids arm their strategy and wait for their own rows.

## What a party sees

- **Interrupt**: a bot with an interrupt known and ready answers a listed boss cast (a heal, a nuke, a fear).
- **Kill first**: damage dealers switch to the listed add while it is engaged; explicit orders still win.
- **Stay behind**: a non-tank outside melee leaves the boss's front cone/marked radius.
- **Avoid cast**: a bot inside a listed blast's radius walks out of it while the cast runs.
- **Stand seat**: the healer and casters walk to seats around the boss's anchor; a tank row keeps the tank at the
  boss. A seat is given up after three refused moves, and the bot falls back to its ordinary reach.
- **Use object**: on Ruins of Ahn'Qiraj one damage dealer runs to the ready crystal nearest Ossirian and uses it
  while his Strength aura is up; the tank holding him walks him into range. The runner takes the next crystal when
  Strength returns, so the weakness can be reapplied through the fight.

## Which dungeons have rows

| Dungeon | Map | Tactic rows | Stand rows |
|:---|:---|:---|:---|
| Ragefire Chasm | 389 | 6 | 1 (tank) |
| Wailing Caverns | 43 | 18 | — |
| The Deadmines | 36 | 7 | 45 |
| Uldaman | 70 | 17 | 24 |
| Zul'Farrak | 209 | 8 | 9 |
| Scholomance | 289 | 8 | 37 |
| Stratholme | 329 | 8 | 11 |
| Zul'Gurub | 309 | — (strategy skeleton) | — |
| Ruins of Ahn'Qiraj | 509 | 1 (Ossirian's crystal) | — |

A map without a row runs no rule. Zul'Gurub arms its strategy on entry and takes its per-boss rows with the fight
tickets. The five-mans' rows are
`forever/sql/world/2026_11_29_00_tortoisebots_boss_tactics_five_mans.sql`; RFC's and WC's are their own migrations,
and the AQ20 row is `2026_11_30_00_tortoisebots_boss_tactics_zg_aq20.sql`. Every row's boss entry and spell id is
ForeverCore's own world data (verified against the client DB2 and the world `smart_scripts`/classic scripts); a spell
ForeverCore does not carry is not listed.

## The tables

`ai_boss_tactic` keys a rule by map and the boss the bot is fighting:

| Column | Meaning |
|:---|:---|
| `kind` | `interrupt`, `kill_first`, `behind`, `avoid_cast`, or one of the raid kinds below |
| `target_entry` | the add or caster the rule is about; 0 = the boss itself; use_object: the game object |
| `spell_id` | interrupt/avoid_cast: the spell; use_object: the boss aura that calls for a click |
| `priority` | kill_first: lower is killed first; use_object: the clicker role (0 free DPS, 1 healer, 2 non-tank) |
| `param` | behind/avoid_cast: the radius in yards; use_object: the boss's click range |
| `hp_min`, `hp_max`, `bot_aura` | optional gates (boss health band, an aura a bot must carry) |

`ai_boss_stand` is the seat set. One anchor (the boss's stop point, with the radius the boss is "at" it) holds,
per role and window, up to two sides of points:

| Column | Meaning |
|:---|:---|
| `role` | `tank`, `melee`, `ranged` or `healer` |
| `side`, `seq` | which side of the boss's lane the point is on and its order there |
| `x`,`y`,`z` | the point; `slots` bots sit on it in a line 9 yards apart |
| `window_spell`, `aura` | the point applies only while the boss casts this spell / wears this aura |
| `hold_ms`, `release_anchor` | a window seat outlives the cast up to this long, unless the boss reaches the far anchor |
| `window_signal` | `cast` (a cast-time spell) or `stopped_no_target` (a triggered cast leaves this state) |

A bot takes the side of the lane it stands on and the nearest free point there, never crossing the lane for a seat;
the party computes the same plan because the assignment is a pure function of positions. A side with more bots than
seats leaves the extra bot unseated (it keeps the reactive dodge).

## Turning it on

Bots run boss tactics when all of these hold:

- `AiPlayerbot.DungeonTactics` is on (default 1), or the bot is in a group a remote commander has bound.
- The bot is on a five-man or raid map with rows (a map without rows pays nothing).
- The bot has the `boss tactics` strategy in combat, which the dungeon strategy adds on that map.

`.tb run start` tours also set it. `AiPlayerbot.BossStandWholeRaid` (default 0) widens "in the fight" to both sides
in combat, so a threat wipe does not cost a bot its seat.

## Raids

Entering Zul'Gurub (map 309) arms the `zul'gurub` strategy; leaving drops it. Ruins of Ahn'Qiraj (map 509) does the
same with `ruins of ahn'qiraj`, and the shared per-encounter fight strategy starts and stops with each raid boss.
Zul'Gurub is the transition skeleton: the strategy arms and per-boss rows hook into it later.

Ossirian's crystal is a `use_object` row. It is due while Strength of Ossirian is on him and 38 seconds after a click
otherwise; the runner is the free damage dealer nearest the crystal within 200 yards of him. The tank Ossirian is on
drags him to the crystal, and the click waits until he stands within 25 yards (the core's own crystal check) and
still. The click strips Strength and applies a weakness; the runner takes the next crystal when the aura returns.

The other shared kinds read the same table: `spread`, `tank_post`, `hold_kill`, `one_at_a_time`, `linked_death`,
`threat_successor`, `swap_on_aura`, `taunt_after_cast`, `dispel_priority`, `burn_mana`, `ranged_only`,
`heal_reserve`, `gate_hold`, `seek_*` (cloud and gather), `carrier` and the protection potion. A GameMaster turns the
raid strategies on or off with `.bot strategy +zul'gurub` and `.bot strategy +ruins of ahn'qiraj` (or `-` to drop
one); the map switch arms it again on the next entry. `AiPlayerbot.DungeonTactics` (default 1) gates the whole layer,
and each raid kind also has its own key: the crystal needs `AiPlayerbot.DungeonRunUseObject` (default 1).

## Not on ForeverCore yet

Raid boss rows for the other raids (they arrive per raid; Zul'Gurub's strategy is the skeleton so far), `add_crew`,
pull gates, the seek walk-out and meet ladder, spread ring slots, and the `BossStandEvents`/`BossStandOutranksBreathDodge`
read-outs.

## Checks

- `forever/tools/test_boss_tactics_data.py` holds the RFC and WC rows to their exported facts.
- `forever/tools/test_boss_tactics_five_mans.py` holds the five-mans' spell ids to the Forever data, makes every
  shipped five-man plan boss have a row, and checks every stand row the table would load.
- `forever/tools/test_boss_tactics_zg_aq20.py` holds Ossirian's crystal row to Forever's boss, game-object and spell
  data, checks the row's shape, and shows a re-apply leaves one row; it also holds Zul'Gurub to the skeleton.
- `tools/test_use_object_policy.cpp` runs the crystal's click, attempts and tank anchor, and
  `tools/test_raid_strategy_policy.cpp` holds maps 309 and 509 to their strategies and the enter/leave switch.
- `tools/test_boss_stand_reader.cpp` seats a multi-bot set, slides a window into its hold and releases it, and
  `tools/test_boss_stand_policy.cpp` covers the seat planner.
