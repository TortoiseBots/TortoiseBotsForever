---
id: play-boss-tactics
title: Boss Tactics
category: play
summary: Per-boss rules for the classic five-mans and the raid rows of Molten Core, Blackwing Lair, Naxxramas, Ahn'Qiraj Temple and Onyxia's Lair (interrupt, kill first, stay behind, avoid a blast, spread, run out), the stand seats that move a party to ground the boss cannot sweep, Ossirian's crystal in Ruins of Ahn'Qiraj, and Onyxia's air phase.
tags: [guide, dungeon, boss, tactics]
relates_to:
  - play-dungeons-and-raids
  - play-dungeon-run-leader
  - play-dungeon-reference
---

# Boss Tactics

Boss tactics are per-boss rows read once at startup, applied by a bot that has the opt-in `boss tactics` strategy in
combat. They run on the classic five-mans, Molten Core, Blackwing Lair, Naxxramas and Ahn'Qiraj Temple, with Ossirian's
crystal in Ruins of Ahn'Qiraj and Onyxia's Lair air phase below. The raid rule engine arms a bot's raid strategy on
entering Molten Core, Blackwing Lair, Naxxramas, Ahn'Qiraj, Zul'Gurub or Onyxia's Lair, and the shared boss-fight
strategy starts and stops with each encounter that carries rows. Molten Core's, Blackwing Lair's, Naxxramas',
Ahn'Qiraj Temple's, Ruins of Ahn'Qiraj's and Onyxia's Lair's rows ship now; Zul'Gurub is the strategy skeleton and the
other raids' rows arrive with their own tickets, so a raid without rows still runs no rule.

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
- **Step out**: a ranged bot backs away from a boss's 15-18 yd self blast (Razorgore's War Stomp, Broodlord's Blast
  Wave) without the boss's victim moving.
- **Suppression room**: a rogue with Stealth and Disarm Trap sneaks to each suppression device and disarms it. A party
  without such a rogue runs no suppression row and simply walks the room.
- **Hourglass sand**: a bot carrying Brood Affliction: Bronze uses its Hourglass Sand.
- **Class call**: Nefarian's corrupted totems are killed before the corrupted infernals, and a mage carrying Wild
  Magic casts Ice Block.
- **Stand seat**: the healer and casters walk to seats around the boss's anchor; a tank row keeps the tank at the
  boss. A seat is given up after three refused moves, and the bot falls back to its ordinary reach.
- **Use object**: on Ruins of Ahn'Qiraj one damage dealer runs to the ready crystal nearest Ossirian and uses it
  while his Strength aura is up; the tank holding him walks him into range. The runner takes the next crystal when
  Strength returns, so the weakness can be reapplied through the fight.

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
| Molten Core | 409 | 8 | 11 |
| Blackwing Lair | 469 | 8 | — |
| Onyxia's Lair | 249 | 2 | — |
| Naxxramas | 533 | 24 | 61 |
| Ahn'Qiraj Temple | 531 | 7 | 28 |
| Zul'Gurub | 309 | — (strategy skeleton) | — |
| Ruins of Ahn'Qiraj | 509 | 1 (Ossirian's crystal) | — |

A map without a row plays exactly as before. The five-mans' rows are
`forever/sql/world/2026_11_29_00_tortoisebots_boss_tactics_five_mans.sql`; RFC's and WC's are their own migrations.
The raids' rows are `forever/sql/world/2026_11_30_00_tortoisebots_boss_tactics_molten_core.sql`,
`forever/sql/world/2026_11_30_01_tortoisebots_boss_tactics_blackwing_lair.sql`,
`forever/sql/world/2026_11_30_00_tortoisebots_boss_tactics_onyxia.sql`,
`forever/sql/world/2026_11_30_00_tortoisebots_boss_tactics_naxxramas.sql`,
`forever/sql/world/2026_11_30_01_tortoisebots_boss_tactics_ahnqiraj.sql` and
`forever/sql/world/2026_11_30_00_tortoisebots_boss_tactics_zg_aq20.sql`.
Every row's boss entry and spell id is ForeverCore's own world data (verified against the client DB2 and the world
`smart_scripts`/classic scripts); a spell ForeverCore does not carry is not listed. Four Naxx spell ids are cast by the
core scripts without a client-DB2 row in `forever/data/waterys/tactic-spells.csv` (Loatheb 29232/29234, Heigan 29350,
Sapphiron 28524); they are in the rows because the script casts them. Viscidus' self-cast Poison Shock 25993 is cast by
the script but absent from the client DB2, so no row names it; Toxin 25989 is a ground cloud, not a boss cast, and the
`react` rows answer it.

## Which raids have rows

Molten Core, Blackwing Lair, Naxxramas, Ahn'Qiraj Temple and Onyxia's Lair are the first raids with rows. Per-boss
detail:

### Molten Core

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

### Blackwing Lair

- **Razorgore the Untamed 12435**: non-tanks stay out of the 15 yd Cleave front, ranged keep 15 yd apart for War
  Stomp, and a ranged bot outside the cone inside 15 yd backs off. The orb's Possess phase stops the back-off.
- **Vaelastrasz the Corrupt 13020**: a Burning Adrenaline 23620 carrier runs 30 yd clear of the group.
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

### Naxxramas

- **Anub'Rekhan**: the Crypt Guard 16573 is killed before the Corpse Scarabs 16698, and centre seats open on Locust
  Swarm 28785.
- **Heigan**: healer and ranged platform seats while the dance window is open (stopped with no target, Plague Cloud
  29350).
- **Loatheb**: kill the Spore 16286 and `seek_aura` gathers on Fungal Creep 29232; tank, ranged, healer and melee seats.
- **Razuvious**: tank, melee, ranged and healer seats (no rule row; the boss is dungeon-boss flagged).
- **Patchwerk**: `threat_successor` caps damage dealers at the highest off-tank threat, with one `tank_post` soak lane
  and main-tank, soak and ranged seats.
- **Gluth**: Zombie Chow 16360 kill-first, and `swap_on_aura` at five Mortal Wound 25646 stacks.
- **Thaddius**: Stalagg 15929 and Feugen 15930 die together (`linked_death`, 5%); seats on both polarity sides and the
  centre.
- **Grobbulus**: non-tanks leave the Slime Spray 28157 front, and a Mutating Injection 28169 carrier runs 15 yd out.
- **Sapphiron**: interrupt Life Drain 28542, spread 10 yd, and air-phase hide seats keyed on the Life Drain cast window.
- **Kel'Thuzad**: kill order 16427 → 16429 → 16428 → 16441, Frost Blast 27808 runout, spread and the tank, ranged and
  healer seats.
- **Four Horsemen**: one `dispel_priority` `never` row per mark (28832–28835) so the fight switch sees each horseman,
  and a corner seat set per horseman.

The rows do not move a bot along a scripted path or pick a side from a charge. Heigan's section walk, Thaddius'
polarity side by charge and balcony descent, Sapphiron hiding behind an ice block, Razuvious' mind control of an
understudy, and Patchwerk's legacy soaker stances stay out until their own movement rules land; the seats and the
hazard dodge are what run today. The rules use the same opt-in keys as the rest of the table; the universal `react`
rows still cover the room hazards, bomb carriers, spread and the Four Horsemen mark rotation when
`AiPlayerbot.RaidReactions` is on.

### Ahn'Qiraj Temple

- **Fankriss the Unyielding 15510**: the Spawn of Fankriss 15630 is the kill-first focus and Vekniss Hatchlings 15962
  come next; an off-tank post waits at the pull centre for a Spawn; the tanks swap at five Mortal Wound 25646 stacks;
  the rear stand keeps the tank on the boss with melee, ranged and healers stacked behind it.
- **Viscidus 15299**: damage dealers switch to the Glob of Viscidus 15667 when it shatters, ranged keep 10 yd apart,
  and the seat ring holds melee at the boss with ranged and healers at distance.

The toxin cloud the Viscidus trigger places is a ground hazard: `AiPlayerbot.RaidReactions` on makes the `react` rows
walk a bot out of it. The Fankriss control crew that chains crowd control on the focus Spawn, the no-area-damage rule
while Fankriss is engaged, and Viscidus' frost-hit counter with the rank-one Frostbolt, the melee ring that follows the
shrinking boss and the retreat that reads its live melee reach stay out until their own movement rules land. The static
seat ring and the hazard dodge are what run today. The tank post needs a second tank in the raid.

### Zul'Gurub

Entering Zul'Gurub (map 309) arms the `zul'gurub` strategy; leaving drops it. There are no per-boss rows yet: the
strategy is the transition skeleton and the boss rules hook into it with their own tickets.

### Ruins of Ahn'Qiraj

Ossirian the Unscarred 15339 carries a `use_object` row for his crystal 180619. It is due while Strength of Ossirian
25176 is on him and 38 seconds after a click otherwise; the runner is the free damage dealer nearest the crystal within
200 yards of him. The tank Ossirian is on drags him to the crystal, and the click waits until he stands within 25 yards
(the core's own crystal check) and still. The click strips Strength and applies a weakness; the runner takes the next
crystal when the aura returns. `AiPlayerbot.DungeonRunUseObject` (default 1) gates the click. The other Ruins bosses
have no rows yet.

## The tables

`ai_boss_tactic` keys a rule by map and the boss the bot is fighting:

| Column | Meaning |
|:---|:---|
| `kind` | `interrupt`, `kill_first`, `behind` or `avoid_cast` on the five-mans; a raid may also use `spread`, `hold_kill`, `one_at_a_time`, `flee_on_aura` and the other raid kinds below |
| `target_entry` | the add or caster the rule is about; 0 = the boss itself; use_object: the game object |
| `spell_id` | interrupt/avoid_cast/flee_on_aura: the spell; spread: the splash the potion school comes from; use_object: the boss aura that calls for a click |
| `priority` | kill_first: lower is killed first; spread: a role mask for the protection potion (15 = every role); use_object: the clicker role (0 free DPS, 1 healer, 2 non-tank) |
| `param` | behind/avoid_cast: the radius in yards; spread: the spacing; flee_on_aura: the clear distance; use_object: the boss's click range |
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
- The bot is on a map with rows (the five-mans or a raid such as Molten Core, Blackwing Lair, Ruins of Ahn'Qiraj or
  Onyxia's Lair; a map without rows pays nothing).
- The bot has the `boss tactics` strategy in combat, which the dungeon strategy adds on that map.

`.tb run start` tours also set it. `AiPlayerbot.BossStandWholeRaid` (default 0) widens "in the fight" to both sides
in combat, so a threat wipe does not cost a bot its seat.

## The shared raid kinds

The shared raid kinds read the same table: `spread`, `tank_post`, `hold_kill`, `one_at_a_time`, `linked_death`,
`threat_successor`, `swap_on_aura`, `taunt_after_cast`, `dispel_priority`, `burn_mana`, `ranged_only`, `use_object`,
`heal_reserve`, `gate_hold`, `seek_*` (cloud and gather), `carrier` and the protection potion. A GameMaster turns the
table on with `AiPlayerbot.DungeonTactics = 1` (or a commanded group), like the five-man rows, and can also turn one
raid's strategy on or off with `.bot strategy +zul'gurub`, `+ruins of ahn'qiraj` and the rest (or `-` to drop one); the
map switch arms it again on the next entry.

The optional kinds keep their own keys, off by default:

- `AiPlayerbot.DungeonRunBossSpread` (0) — the `spread` seats and spacing: Shazzrah's 26 yd and Razorgore's 15 yd.
- `AiPlayerbot.DungeonRunBossProtectionPotion` (0) — a live `spread` row's fire/shadow/nature potion for the roles its
  `priority` masks. Molten Core's three fire rows ask every role for a Greater Fire Protection Potion.
- `AiPlayerbot.DungeonRunAuraTactics` (0) — `flee_on_aura`: Baron Geddon's Living Bomb carrier and Vaelastrasz's
  Burning Adrenaline carrier run out.
- `AiPlayerbot.DungeonRunUseObject` (1) — the `use_object` click, on by default: Ossirian's crystal.
- `AiPlayerbot.BossStandWholeRaid` (0) — the stand seats' "in the fight" test, described above.

`hold_kill`, `one_at_a_time`, `interrupt`, `behind` and `kill_first` need no separate key. Stand seats need none
either beyond the boss tactics switch. The Blackwing Lair strategy's suppression, sand, Ice Block and step-out rows
also run without a per-kind key.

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

Zul'Gurub's per-boss rows and the other Ruins of Ahn'Qiraj bosses arrive per raid, along with
`add_crew`, pull gates, the seek walk-out and meet ladder, spread ring slots, and the
`BossStandEvents`/`BossStandOutranksBreathDodge` read-outs.

## Checks

- `forever/tools/test_boss_tactics_data.py` holds the RFC and WC rows to their exported facts.
- `forever/tools/test_boss_tactics_five_mans.py` holds the five-mans' spell ids to the Forever data, makes every
  shipped five-man plan boss have a row, and checks every stand row the table would load.
- `forever/tools/test_boss_tactics_molten_core.py` holds Molten Core's rows to the Forever creature and spell data,
  the kind constraints and the seats, and checks the page lists the raid.
- `tools/test_molten_core_tactics.cpp` loads the shipped rows, arms the fight switch for the five bosses, and covers
  the Lava Bomb step-away, Living Bomb runout, spread/potion rows and the Golemagg and Inferno seats.
- `forever/tools/test_boss_tactics_blackwing_lair.py` holds the BWL rows to the core scripts' ability and add data and
  checks the code answers the rows cannot express.
- `tools/test_blackwing_lair_policy.cpp` feeds the BWL rows through the table and checks the raid's decisions.
- `tools/test_onyxia_air_policy.cpp` covers the phase switch, the Deep Breath lane and safe pocket, the whelp crew,
  the egg step-out and the boss duty, and holds the lair's world rows.
- `forever/tools/test_boss_tactics_naxxramas.py` does the same for the Naxxramas rows, covers every listed encounter,
  and replays the loader's row checks.
- `forever/tools/test_boss_tactics_ahnqiraj.py` does the same for the Fankriss and Viscidus rows, refuses the absent
  Poison Shock spell id, and keeps the melee, ranged and healer seats at their distances.
- `forever/tools/test_boss_tactics_zg_aq20.py` holds Ossirian's crystal row to Forever's boss, game-object and spell
  data, checks the row's shape, and shows a re-apply leaves one row; it also holds Zul'Gurub to the skeleton.
- `tools/test_use_object_policy.cpp` runs the crystal's click, attempts and tank anchor, and
  `tools/test_raid_strategy_policy.cpp` holds maps 309 and 509 to their strategies and the enter/leave switch.
- `tools/test_boss_stand_reader.cpp` seats a multi-bot set, slides a window into its hold and releases it, and
  `tools/test_boss_stand_policy.cpp` covers the seat planner.
