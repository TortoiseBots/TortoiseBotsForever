---
id: play-boss-tactics
title: Boss Tactics
category: play
summary: Per-boss rules for the classic five-mans and the raids (interrupt, kill first, stay behind, avoid a blast) and the stand seats that move a party to ground the boss cannot sweep.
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
starts and stops with each encounter. Ahn'Qiraj ships the first raid rows; the other raids keep the fight switch and
fire no rule until their rows land.

## What a party sees

- **Interrupt**: a bot with an interrupt known and ready answers a listed boss cast (a heal, a nuke, a fear).
- **Kill first**: damage dealers switch to the listed add while it is engaged; explicit orders still win. An add more
  than 40 yards away is not worth the run, and of two adds at the same priority the one chewing on a healer comes first.
- **Stay behind**: a non-tank outside melee leaves the boss's front cone/marked radius.
- **Avoid cast**: a bot inside a listed blast's radius walks out of it while the cast runs. A tank the caster is on
  holds position unless `AiPlayerbot.DungeonRunAvoidCastAll` is on, which sends every role out.
- **Charmed ally**: while a creature charms a party member, the party's area spells and harmful bolts skip that member
  (`AiPlayerbot.DungeonRunCharmYield`).
- **Escape**: a non-tank victim of a boss that cannot be taunted uses its own way out (Feign Death, Vanish, Ice Block,
  Divine Shield), or a paladin puts Hand of Protection on it (`AiPlayerbot.DungeonRunImmuneBossVictimEscape`).
- **Stand seat**: the healer and casters walk to seats around the boss's anchor; a tank row keeps the tank at the
  boss. A seat is given up after three refused moves, and the bot falls back to its ordinary reach.
- **One mover at a time**: with any of `DungeonRunTankPost`, `DungeonRunTankPostHealers`, `DungeonRunSeekAura`,
  `DungeonRunBossSpread` or `DungeonRunAuraTactics` on, a bot obeys one boss mover per tick, in this order: survival
  (freeze, flee, avoid cast, step behind), tank post, post healer, gather (until the buff lands), the walk to its
  kill-first pick when that pick is out of reach from its seat, its seat, the spread. A lower mover waits instead of
  walking the bot back (`ai/playerbot/BossMovementOwnerPolicy.h`). All five off: each mover acts as before.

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
| Ahn'Qiraj Temple | 531 | 7 | 28 |

A map without a row plays exactly as before. The five-mans' rows are
`forever/sql/world/2026_11_29_00_tortoisebots_boss_tactics_five_mans.sql`; RFC's and WC's are their own migrations.
Ahn'Qiraj's rows are `forever/sql/world/2026_11_30_01_tortoisebots_boss_tactics_ahnqiraj.sql`. Every row's boss entry
and spell id is ForeverCore's own world data (verified against the client DB2 and the world `smart_scripts`/classic
scripts); a spell ForeverCore does not carry is not listed. Fankriss' Mortal Wound 25646 is a client-DB2 spell the
classic script casts. Viscidus' self-cast Poison Shock 25993 is cast by the script but absent from the client DB2, so no
row names it; Toxin 25989 is a ground cloud, not a boss cast, and the `react` rows answer it.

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
- The bot is on a five-man map with rows (a map without rows pays nothing).
- The bot has the `boss tactics` strategy in combat, which the dungeon strategy adds on that map.

`.tb run start` tours also set it. `AiPlayerbot.BossStandWholeRaid` (default 0) widens "in the fight" to both sides
in combat, so a threat wipe does not cost a bot its seat.

## Raids

The shared raid kinds read the same table: `spread`, `tank_post`, `hold_kill`, `one_at_a_time`, `linked_death`,
`threat_successor`, `swap_on_aura`, `taunt_after_cast`, `dispel_priority`, `burn_mana`, `ranged_only`, `use_object`,
`heal_reserve`, `gate_hold`, `seek_*` (cloud and gather), `carrier` and the protection potion. A GameMaster turns them on with
`AiPlayerbot.DungeonTactics = 1` (or a commanded group), like the five-man rows. The raid rule kinds keep their own
opt-in keys, off by default: `AiPlayerbot.DungeonRunAuraTactics` (the aura holds and the swap window),
`AiPlayerbot.DungeonRunTankSwap` (the swap itself), `AiPlayerbot.DungeonRunTankPost` (the posts),
`AiPlayerbot.DungeonRunBossSpread`, `AiPlayerbot.DungeonRunLinkedDeath`, `AiPlayerbot.DungeonRunSeekAura` and
`AiPlayerbot.RaidReactions` (the ground-cloud dodge). Kill-first, behind and the stand seats need only `DungeonTactics`.

A `spread` row names who joins it: the ranged damage dealers always, the healers only when its `tactic_mode` is
`with_healers` (a healer is decided by its role, whatever its class), never melee or tanks. Each bot keeps the spacing
from the other members of that join set. A `tank_post` row names its tank by `priority` (0 the main tank, 1 the first
assist); when a tank swap puts that tank on the boss, it keeps the boss and the post passes to the main tank the swap
relieved, and back again on the next swap.

Ahn'Qiraj uses them for: Fankriss' Spawn of Fankriss focus and Vekniss Hatchling order, the off-tank post that waits at
the pull centre for a Spawn (after a five-stack swap the tank now on Fankriss keeps him and the other tank takes the
post), the five-stack Mortal Wound swap between the tanks, and the rear stand that keeps the tank
on the boss with melee, ranged and healers stacked behind it; and Viscidus' Glob of Viscidus focus when it shatters, the
ranged spacing (healers out: they keep their own seat), and the seat ring that holds melee at the boss and ranged and healers at distance. The toxin cloud that
the Viscidus trigger places is a ground hazard: `AiPlayerbot.RaidReactions` on makes the `react` rows walk a bot out of
it. The rows do not express everything TortoiseBots' Fankriss and Viscidus code did: the Fankriss control crew that
chains crowd control on the focus Spawn and the no-area-damage rule while Fankriss is engaged, and Viscidus' frost-hit
counter with the rank-one Frostbolt, the melee ring that follows the shrinking boss and the retreat that reads its live
melee reach, stay out until their own movement rules land. The static seat ring and the hazard dodge are what runs today.

## Not on ForeverCore yet

The other raids' boss rows (they arrive per raid), `add_crew`, pull gates, the seek walk-out and meet ladder, spread
ring slots, and the `BossStandEvents`/`BossStandOutranksBreathDodge` read-outs.

## Checks

- `forever/tools/test_boss_tactics_data.py` holds the RFC and WC rows to their exported facts.
- `forever/tools/test_boss_tactics_five_mans.py` holds the five-mans' spell ids to the Forever data, makes every
  shipped five-man plan boss have a row, and checks every stand row the table would load.
- `forever/tools/test_boss_tactics_ahnqiraj.py` does the same for the Fankriss and Viscidus rows, refuses the absent
  Poison Shock spell id, and keeps the melee, ranged and healer seats at their distances.
- `tools/test_boss_stand_reader.cpp` seats a multi-bot set, slides a window into its hold and releases it, and
  `tools/test_boss_stand_policy.cpp` covers the seat planner.
