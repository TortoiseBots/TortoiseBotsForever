---
id: play-boss-tactics
title: Boss Tactics
category: play
summary: Per-boss rules for the classic five-mans (interrupt, kill first, stay behind, avoid a blast) and the raid rows and stand seats that move a party to ground the boss cannot sweep.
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
starts and stops with each encounter. Naxxramas ships the first raid rows; the other raids keep the fight switch and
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
| Naxxramas | 533 | 24 | 61 |

A map without a row plays exactly as before. The five-mans' rows are
`forever/sql/world/2026_11_29_00_tortoisebots_boss_tactics_five_mans.sql`; RFC's and WC's are their own migrations.
Naxxramas' rows are `forever/sql/world/2026_11_30_00_tortoisebots_boss_tactics_naxxramas.sql`. Every row's boss entry
and spell id is ForeverCore's own world data (verified against the client DB2 and the world `smart_scripts`/classic
scripts); a spell ForeverCore does not carry is not listed. Four Naxx spell ids are cast by the core scripts without a
client-DB2 row in `forever/data/waterys/tactic-spells.csv` (Loatheb 29232/29234, Heigan 29350, Sapphiron 28524); they
are in the rows because the script casts them.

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
opt-in keys, off by default: `AiPlayerbot.DungeonRunAuraTactics` (aura holds, flee and dispel rows),
`AiPlayerbot.DungeonRunTankSwap`, `AiPlayerbot.DungeonRunTankPost` (with `AiPlayerbot.DungeonRunTankPostHoldSpot`, a
`hold_spot` post drags its subject back to the spot), `AiPlayerbot.DungeonRunLinkedDeath`,
`AiPlayerbot.DungeonRunSeekAura` and `AiPlayerbot.DungeonRunBossSpread`. Kill-first, interrupt, behind and the stand
seats need only `DungeonTactics`.

Naxxramas uses them for: Anub'Rekhan's Crypt Guards and a centre seat during Locust Swarm; Heigan's platform hold while
he dances; Loatheb's spore kill and Fungal Creep gather, with tank and ranged seats; Patchwerk's off-tank threat cap and
soak lane; Gluth's chow kill and five-stack Mortal Wound swap; Stalagg and Feugen dying together; Grobbulus' Slime Spray
front and Mutating Injection runout; Sapphiron's Life Drain interrupt, spread and air-phase hide seats; Kel'Thuzad's add
order, Frost Blast runout, spread and the tank anchors; and the Four Horsemen's never-dispel marks with one corner set per
horseman. The universal `react` rows still cover the room hazards, bomb carriers, spread and the Four Horsemen mark
rotation when `AiPlayerbot.RaidReactions` is on.

The rows do not move a bot along a scripted path or pick a side from a charge. Heigan's section walk, Thaddius' polarity
side by charge and balcony descent, Sapphiron hiding behind an ice block, Razuvious' mind control of an understudy, and
Patchwerk's legacy soaker stances stay out until their own movement rules land; the seats and the hazard dodge are what
run today.

Known limits of the Naxxramas rows: on Loatheb every DPS kills spores, so buffed bots can kill the next spore before the
unbuffed ones reach it (no recipient coordination); and Kel'Thuzad's seats stay valid while he is within 40 yd of his
anchor, so a tank holding him off the anchor can leave a seated caster out of range (the seat holds the caster reach).

## Not on ForeverCore yet

`add_crew`, pull gates, the seek walk-out and meet ladder, spread ring slots, and the
`BossStandEvents`/`BossStandOutranksBreathDodge` read-outs.

## Checks

- `forever/tools/test_boss_tactics_data.py` holds the RFC and WC rows to their exported facts.
- `forever/tools/test_boss_tactics_five_mans.py` holds the five-mans' spell ids to the Forever data, makes every
  shipped five-man plan boss have a row, and checks every stand row the table would load.
- `forever/tools/test_boss_tactics_naxxramas.py` does the same for the Naxxramas rows, covers every listed encounter,
  and replays the loader's row checks.
- `tools/test_boss_stand_reader.cpp` seats a multi-bot set, slides a window into its hold and releases it, and
  `tools/test_boss_stand_policy.cpp` covers the seat planner.
