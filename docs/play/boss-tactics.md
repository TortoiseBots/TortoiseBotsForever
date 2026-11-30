---
id: play-boss-tactics
title: Boss Tactics
category: play
summary: Per-boss rules for the classic five-mans and Molten Core (interrupt, kill first, stay behind, avoid a blast, spread, run out) and the stand seats that move a party to ground the boss cannot sweep.
tags: [guide, dungeon, boss, tactics]
relates_to:
  - play-dungeons-and-raids
  - play-dungeon-run-leader
  - play-dungeon-reference
---

# Boss Tactics

Boss tactics are per-boss rows read once at startup, applied by a bot that has the opt-in `boss tactics` strategy in
combat. They run on the classic five-mans and on Molten Core's five bosses below. The raid rule engine arms a bot's
raid strategy on entering Molten Core, Blackwing Lair, Naxxramas, Ahn'Qiraj, Zul'Gurub or Onyxia's Lair, and the shared
boss-fight strategy starts and stops with each encounter that carries rows. Molten Core's rows ship now; the other
raids' rows arrive with their own tickets, so a raid without rows still runs no rule.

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

Molten Core's five bosses are the first raid rows:
`forever/sql/world/2026_11_30_00_tortoisebots_boss_tactics_molten_core.sql`.

| Raid | Map | Tactic rows | Stand rows | What runs |
|:---|:---|:---|:---|:---|
| Molten Core | 409 | 8 | 11 | Magmadar, Garr, Shazzrah, Golemagg, Baron Geddon |

- **Magmadar 11982**: ranged keep 20 yd apart and the fire-protection-potion row names Lava Breath 19272. His Lava
  Bomb is game object 177704, a 5 yd damaging trap the generic step-away already handles.
- **Garr 12057**: the Firesworn 12099 are paced one at a time and cleared before Garr while one is near.
- **Shazzrah 12264**: Arcane Explosion 19712 is interrupted, and ranged keep 26 yd apart (a 20 yd blast).
- **Golemagg the Incinerator 11988**: the main tank holds the donor camp, healers the midpoint, and ranged the two
  Core Rager spawns; the fire potion row names Magma Splash 13880 (his 13879 aura).
- **Baron Geddon 12056**: a Living Bomb 20475 carrier runs 10 yd clear, and while he wears Inferno 19695 melee, ranged
  and healers take seats 24-34 yd out until 1 s after the 8 s aura ends.

Known gaps in those five, deliberately not faked:

- Garr's donor AoE-off multiplier has no rule kind; the Firesworn pacing above is the add control that is expressible.
- Golemagg's Magma Splash back-off starts at 20 aura stacks (and stops in the burn phase); no kind reads a stack count,
  so the spread keeps members apart instead.
- Magmadar's donor "ranged stand 31 yd from the boss" is a distance from the boss, not a spacing; the spread row only
  keeps the ranged raid apart.
- Inferno is an instant self aura with a 1 s periodic trigger, not a cast, so it is a stand window on the aura rather
  than an `avoid_cast` row. A tank stand row only seats a tank that already holds the boss in melee, so it cannot pull
  the tank out; the tank stays in the blast.
- Lava Bomb and the Firesworn death explosions are game-object/triggered damage, not boss casts; the generic hazard
  step-away and the heal triage cover them, not a rule row.

## The tables

`ai_boss_tactic` keys a rule by map and the boss the bot is fighting:

| Column | Meaning |
|:---|:---|
| `kind` | `interrupt`, `kill_first`, `behind` or `avoid_cast` on the five-mans; a raid may also use `spread`, `hold_kill`, `one_at_a_time`, `flee_on_aura` and the other raid kinds below |
| `target_entry` | the add or caster the rule is about; 0 = the boss itself |
| `spell_id` | interrupt/avoid_cast/flee_on_aura: the spell; spread: the splash the potion school comes from |
| `priority` | kill_first: lower is killed first; spread: a role mask for the protection potion (15 = every role) |
| `param` | behind/avoid_cast: the radius in yards; spread: the spacing; flee_on_aura: the clear distance |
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
`heal_reserve`, `gate_hold`, `seek_*` (cloud and gather), `carrier` and the protection potion. A GameMaster turns the
table on with `AiPlayerbot.DungeonTactics = 1` (or a commanded group), like the five-man rows.

The optional kinds keep their own keys, off by default:

- `AiPlayerbot.DungeonRunBossSpread` (0) — the `spread` seats and spacing, including Shazzrah's 26 yd.
- `AiPlayerbot.DungeonRunBossProtectionPotion` (0) — a live `spread` row's fire/shadow/nature potion for the roles its
  `priority` masks. Molten Core's three fire rows ask every role for a Greater Fire Protection Potion.
- `AiPlayerbot.DungeonRunAuraTactics` (0) — `flee_on_aura`, so Baron Geddon's Living Bomb carrier runs out.
- `AiPlayerbot.BossStandWholeRaid` (0) — the stand seats' "in the fight" test, described above.

`hold_kill`, `one_at_a_time` and `interrupt` need no separate key. Stand seats need none either beyond the boss tactics
switch.

## Not on ForeverCore yet

The other six raids' boss rows (Blackwing Lair, Naxxramas, Ahn'Qiraj ruins and temple, Zul'Gurub and Onyxia's Lair)
arrive with their own tickets, along with `add_crew`, pull gates, the seek walk-out and meet ladder, spread ring slots,
and the `BossStandEvents`/`BossStandOutranksBreathDodge` read-outs.

## Checks

- `forever/tools/test_boss_tactics_data.py` holds the RFC and WC rows to their exported facts.
- `forever/tools/test_boss_tactics_five_mans.py` holds the five-mans' spell ids to the Forever data, makes every
  shipped five-man plan boss have a row, and checks every stand row the table would load.
- `forever/tools/test_boss_tactics_molten_core.py` holds Molten Core's rows to the Forever creature and spell data,
  the kind constraints and the seats, and checks the page lists the raid.
- `tools/test_molten_core_tactics.cpp` loads the shipped rows, arms the fight switch for the five bosses, and covers
  the Lava Bomb step-away, Living Bomb runout, spread/potion rows and the Golemagg and Inferno seats.
- `tools/test_boss_stand_reader.cpp` seats a multi-bot set, slides a window into its hold and releases it, and
  `tools/test_boss_stand_policy.cpp` covers the seat planner.
