---
id: play-boss-tactics
title: Boss Tactics
category: play
summary: Per-boss rules for the classic five-mans (interrupt, kill first, stay behind, avoid a blast), the stand seats that move a party to ground the boss cannot sweep, and Onyxia's Lair air phase.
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
starts and stops with each encounter. Onyxia's Lair is the first raid with an implemented encounter (the air phase
below); the other raids have their strategy shell and no boss rows yet.

## What a party sees

- **Interrupt**: a bot with an interrupt known and ready answers a listed boss cast (a heal, a nuke, a fear).
- **Kill first**: damage dealers switch to the listed add while it is engaged; explicit orders still win.
- **Stay behind**: a non-tank outside melee leaves the boss's front cone/marked radius.
- **Avoid cast**: a bot inside a listed blast's radius walks out of it while the cast runs.
- **Stand seat**: the healer and casters walk to seats around the boss's anchor; a tank row keeps the tank at the
  boss. A seat is given up after three refused moves, and the bot falls back to its ordinary reach.

## Which dungeons and raids have rows

| Dungeon | Map | Tactic rows | Stand rows |
|:---|:---|:---|:---|
| Ragefire Chasm | 389 | 6 | 1 (tank) |
| Wailing Caverns | 43 | 18 | — |
| The Deadmines | 36 | 7 | 45 |
| Uldaman | 70 | 17 | 24 |
| Zul'Farrak | 209 | 8 | 9 |
| Scholomance | 289 | 8 | 37 |
| Stratholme | 329 | 8 | 11 |
| Onyxia's Lair | 249 | 2 | — |

A map without a row plays exactly as before. The five-mans' rows are
`forever/sql/world/2026_11_29_00_tortoisebots_boss_tactics_five_mans.sql`; RFC's and WC's are their own migrations,
and Onyxia's Lair's are `forever/sql/world/2026_11_30_00_tortoisebots_boss_tactics_onyxia.sql`.
Every row's boss entry and spell id is ForeverCore's own world data (verified against the client DB2 and the world
`smart_scripts`/classic scripts); a spell ForeverCore does not carry is not listed.

## The tables

`ai_boss_tactic` keys a rule by map and the boss the bot is fighting:

| Column | Meaning |
|:---|:---|
| `kind` | `interrupt`, `kill_first`, `behind` or `avoid_cast` |
| `target_entry` | the add or caster the rule is about; 0 = the boss itself |
| `spell_id` | interrupt/avoid_cast: the spell |
| `priority` | kill_first: lower is killed first |
| `param` | behind/avoid_cast: the radius in yards |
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
- The bot is on a map with rows (the five-mans, or a raid such as Onyxia's Lair; a map without rows pays nothing).
- The bot has the `boss tactics` strategy in combat, which the dungeon strategy adds on that map.

`.tb run start` tours also set it. `AiPlayerbot.BossStandWholeRaid` (default 0) widens "in the fight" to both sides
in combat, so a threat wipe does not cost a bot its seat.

## The shared raid kinds

The shared raid kinds read the same table: `spread`, `tank_post`, `hold_kill`, `one_at_a_time`, `linked_death`,
`threat_successor`, `swap_on_aura`, `taunt_after_cast`, `dispel_priority`, `burn_mana`, `ranged_only`, `use_object`,
`heal_reserve`, `gate_hold`, `seek_*` (cloud and gather), `carrier` and the protection potion. A GameMaster turns them on with
`AiPlayerbot.DungeonTactics = 1` (or a commanded group), like the five-man rows.

## Onyxia's Lair

Onyxia's Lair is map 249 and Onyxia is ForeverCore's 10184. Entering the lair arms `onyxia's lair`; engaging her arms
`raid boss fight`, and the fight strategy drops when she dies, the raid wipes or the bot leaves. The encounter follows
her three phases:

- **Ground (100-65% and 40-0%)**: ordinary combat. A GameMaster driving the test path keeps the `onyxia ground` action
  in charge with `.tb onyxia <bot> ground <boss-guid> <tank>`; the fight strategy adds nothing there and does not
  duplicate that path.
- **Air (65-40%)**: the core marks the flight with the Hover aura 17131 (and the usual `IsFlying()` transition). While
  she hovers:
  - **Deep Breath**: on the warning (she stands still with no target for the 5 s cast) every bot runs to the nearest of
    the two safe pockets on its own side of the breath lane. The lane comes from the breath spell or from the direction
    she faces; a bot already inside the 5 yd pocket holds.
  - **Whelps**: the AoE-capable ranged damage dealers (hunter, mage, warlock, shaman, druid) take the nearest live
    whelp (11262) within 40 yd, and keep it against the generic re-pick. A whelp standing inside an egg's trigger
    circle is left alone.
  - **Eggs**: a bot inside the 12 yd danger circle of an unbroken Onyxia Egg (176511: a 10 yd trap plus margin) walks
    out to the nearest cave mouth before the trap hatches whelps.
  - **Boss duty**: ranged damage dealers that are not on the whelp crew put Onyxia back as their target; melee cannot
    reach her in the air and keep to the adds.
- **Landing**: the Hover aura goes and the air rows stand down; ground behaviour resumes.

`AiPlayerbot.OnyxiaWhelpsAndEggs` (default 1) gates the whelp and egg work. The two rows the encounter carries are
`spread` (9 yd, Fireball splash) behind `AiPlayerbot.DungeonRunBossSpread` and `ranged_only` (10 yd up) behind
`AiPlayerbot.DungeonRunRangedOnly`.

No stand rows ship for the lair: the safe pockets depend on the breath lane the core picks at cast time, so they are
computed by the fight rows instead of being a static `ai_boss_stand` set.

The GameMaster test path still works on top of the same state: `.tb onyxia <bot> observe <boss-guid>` follows the
phases in the log, `.tb onyxia <bot> ground <boss-guid> <tank>` drives the ground phase, and `status`/`off` report or
forget it.

## Not on ForeverCore yet

The other raids' boss rows (they arrive per raid), `add_crew`, pull gates, the seek walk-out and meet ladder, spread
ring slots, and the `BossStandEvents`/`BossStandOutranksBreathDodge` read-outs.

## Checks

- `forever/tools/test_boss_tactics_data.py` holds the RFC and WC rows to their exported facts.
- `forever/tools/test_boss_tactics_five_mans.py` holds the five-mans' spell ids to the Forever data, makes every
  shipped five-man plan boss have a row, and checks every stand row the table would load.
- `tools/test_onyxia_air_policy.cpp` covers the phase switch, the Deep Breath lane and safe pocket, the whelp crew,
  the egg step-out and the boss duty, and holds the lair's world rows.
- `tools/test_boss_stand_reader.cpp` seats a multi-bot set, slides a window into its hold and releases it, and
  `tools/test_boss_stand_policy.cpp` covers the seat planner.
