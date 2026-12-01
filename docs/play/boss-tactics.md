---
id: play-boss-tactics
title: Boss Tactics
category: play
summary: Per-boss rules for the classic five-mans and Blackwing Lair (interrupt, kill first, stay behind, avoid a blast, spread, run out) and the stand seats that move a party to ground the boss cannot sweep.
tags: [guide, dungeon, boss, tactics]
relates_to:
  - play-dungeons-and-raids
  - play-dungeon-run-leader
  - play-dungeon-reference
---

# Boss Tactics

Boss tactics are per-boss rows read once at startup, applied by a bot that has the opt-in `boss tactics` strategy in
combat. They run on the classic five-mans and on Blackwing Lair's bosses below. The raid rule engine arms a bot's raid
strategy on entering Molten Core, Blackwing Lair, Naxxramas, Ahn'Qiraj, Zul'Gurub or Onyxia's Lair, and the shared
boss-fight strategy starts and stops with each encounter. Blackwing Lair's rows ship now; the other raids' rows arrive
with their own tickets, so a raid without rows still runs no rule.

## What a party sees

- **Interrupt**: a bot with an interrupt known and ready answers a listed boss cast (a heal, a nuke, a fear).
- **Kill first**: damage dealers switch to the listed add while it is engaged; explicit orders still win.
- **Stay behind**: a non-tank outside melee leaves the boss's front cone/marked radius.
- **Avoid cast**: a bot inside a listed blast's radius walks out of it while the cast runs.
- **Step out**: a ranged bot backs away from a boss's 15-18 yd self blast (Razorgore's War Stomp, Broodlord's Blast
  Wave) without the boss's victim moving.
- **Suppression room**: a rogue with Stealth and Disarm Trap sneaks to each suppression device and disarms it. A party
  without such a rogue runs no suppression row and simply walks the room.
- **Hourglass sand**: a bot carrying Brood Affliction: Bronze uses its Hourglass Sand.
- **Class call**: Nefarian's corrupted totems are killed before the corrupted infernals, and a mage carrying Wild
  Magic casts Ice Block.
- **Stand seat**: the healer and casters walk to seats around the boss's anchor; a tank row keeps the tank at the
  boss. A seat is given up after three refused moves, and the bot falls back to its ordinary reach.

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

A map without a row plays exactly as before. The five-mans' rows are
`forever/sql/world/2026_11_29_00_tortoisebots_boss_tactics_five_mans.sql`; RFC's and WC's are their own migrations.
Every row's boss entry and spell id is ForeverCore's own world data (verified against the client DB2 and the world
`smart_scripts`/classic scripts); a spell ForeverCore does not carry is not listed.

## Which raids have rows

Blackwing Lair is the first raid with rows:
`forever/sql/world/2026_11_30_01_tortoisebots_boss_tactics_blackwing_lair.sql`.

| Raid | Map | Tactic rows | Stand rows | What runs |
|:---|:---|:---|:---|:---|
| Blackwing Lair | 469 | 8 | — | Razorgore, Vaelastrasz, Broodlord, Chromaggus and Nefarian |

- **Razorgore the Untamed 12435**: non-tanks stay out of the 15 yd Cleave front, ranged keep 15 yd apart for War
  Stomp, and a ranged bot outside the cone inside 15 yd backs off. The orb's Possess phase stops the back-off.
- **Vaelastrasz the Corrupt 13020**: a Burning Adrenaline 23620 carrier runs 30 yd clear of the group, except the tank he is fighting: that carrier holds until another tank takes him (a Burning Adrenaline `away` row and the generic bomb runout, read again when the run starts; other bombs still run).
- **Broodlord Lashlayer 12017**: non-tanks stay out of the Cleave front within 18 yd, and a ranged non-victim inside
  18 yd steps out (Blast Wave).
- **Suppression room**: a rogue with Stealth and Disarm Trap walks to each ready suppression device 179784 and
  disarms it. The sequence is the raid strategy's, not a table row; a party without such a rogue runs nothing.
- **Chromaggus 14020**: a bot carrying Brood Affliction: Bronze 23170 uses Hourglass Sand (item 19183). The answer is
  the raid strategy's; the boss carries no row.
- **Nefarian 11583**: the corrupted stoneskin, healing stream and windfury totems (14663, 14664, 14666) are killed
  before the corrupted infernals 14668, and a mage carrying Wild Magic 23410 casts Ice Block. The fire nova totem
  14662 is left out because the core despawns it on its first update.

Known gaps in this raid, deliberately not faked:

- Razorgore's off-tank hold/engage and the egg-phase add control have no row kind; the row engine handles the cone and
  the ranged spacing only.
- Chromaggus' breath and affliction handling beyond the bronze sand (line of sight, the other four afflictions) has
  no row kind yet.
- A ranged bot holds its distance only from Razorgore and Broodlord; the other bosses' distance rules are the
  generic AI's.

## The tables

`ai_boss_tactic` keys a rule by map and the boss the bot is fighting:

| Column | Meaning |
|:---|:---|
| `kind` | `interrupt`, `kill_first`, `behind` or `avoid_cast` on the five-mans; a raid may also use `spread`, `flee_on_aura` and the other raid kinds below |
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
- The bot is on a map with rows (a five-man or a raid map; a map without rows pays nothing).
- The bot has the `boss tactics` strategy in combat, which the dungeon strategy adds on that map.

`.tb run start` tours also set it. `AiPlayerbot.BossStandWholeRaid` (default 0) widens "in the fight" to both sides
in combat, so a threat wipe does not cost a bot its seat.

## Raids

The shared raid kinds read the same table: `spread`, `tank_post`, `hold_kill`, `one_at_a_time`, `linked_death`,
`threat_successor`, `swap_on_aura`, `taunt_after_cast`, `dispel_priority`, `burn_mana`, `ranged_only`, `use_object`,
`heal_reserve`, `gate_hold`, `seek_*` (cloud and gather), `carrier` and the protection potion. A GameMaster turns them on with
`AiPlayerbot.DungeonTactics = 1` (or a commanded group), like the five-man rows.

The optional kinds keep their own keys, off by default:

- `AiPlayerbot.DungeonRunAuraTactics` (0) — `flee_on_aura`, so Vaelastrasz's Burning Adrenaline carrier runs out.
- `AiPlayerbot.DungeonRunBossSpread` (0) — the `spread` spacing, so Razorgore's ranged raid keeps 15 yd apart.
- `AiPlayerbot.BossStandWholeRaid` (0) — the stand seats' "in the fight" test, described above.

`behind`, `kill_first` and the Blackwing Lair strategy's suppression, sand, Ice Block and step-out rows need no
separate key.

## Not on ForeverCore yet

The other six raids' boss rows (Molten Core, Naxxramas, Ahn'Qiraj ruins and temple, Zul'Gurub and Onyxia's Lair)
arrive with their own tickets, along with `add_crew`, pull gates, the seek walk-out and meet ladder, spread ring
slots, and the `BossStandEvents`/`BossStandOutranksBreathDodge` read-outs.

## Checks

- `forever/tools/test_boss_tactics_data.py` holds the RFC and WC rows to their exported facts.
- `forever/tools/test_boss_tactics_five_mans.py` holds the five-mans' spell ids to the Forever data, makes every
  shipped five-man plan boss have a row, and checks every stand row the table would load.
- `forever/tools/test_boss_tactics_blackwing_lair.py` holds the BWL rows to the core scripts' ability and add data and
  checks the code answers the rows cannot express.
- `tools/test_blackwing_lair_policy.cpp` feeds the BWL rows through the table and checks the raid's decisions.
- `tools/test_boss_stand_reader.cpp` seats a multi-bot set, slides a window into its hold and releases it, and
  `tools/test_boss_stand_policy.cpp` covers the seat planner.
