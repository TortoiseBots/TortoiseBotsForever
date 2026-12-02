---
id: play-boss-tactics
title: Boss Tactics
category: play
summary: Per-boss rules for the classic five-mans, Molten Core and Blackwing Lair (interrupt, kill first, stay behind, avoid a blast, spread, run out) and the stand seats that move a party to ground the boss cannot sweep.
tags: [guide, dungeon, boss, tactics]
relates_to:
  - play-dungeons-and-raids
  - play-dungeon-run-leader
  - play-dungeon-reference
---

# Boss Tactics

Boss tactics are per-boss rows read once at startup, applied by a bot that has the opt-in `boss tactics` strategy in
combat. They run on the classic five-mans and on the Molten Core and Blackwing Lair bosses below. The raid rule engine
arms a bot's raid strategy on entering Molten Core, Blackwing Lair, Naxxramas, Ahn'Qiraj, Zul'Gurub or Onyxia's Lair,
and the shared boss-fight strategy starts and stops with each encounter that carries rows. Molten Core's and Blackwing
Lair's rows ship now; the other raids' rows arrive with their own tickets, so a raid without rows still runs no rule.

## What a party sees

- **Interrupt**: a bot with an interrupt known and ready answers a listed boss cast (a heal, a nuke, a fear).
- **Kill first**: damage dealers switch to the listed add while it is engaged; explicit orders still win. An add more
  than 40 yards away is not worth the run, and of two adds at the same priority the one chewing on a healer comes first.
- **Stay behind**: a non-tank outside melee leaves the boss's front cone/marked radius.
- **Avoid cast**: a bot inside a listed blast's radius walks out of it while the cast runs. A tank the caster is on
  holds position unless `AiPlayerbot.DungeonRunAvoidCastAll` is on, which sends every role out. A worn blast
  (Baron Geddon's Inferno) sends every role out regardless.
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

Molten Core and Blackwing Lair have rows:
`forever/sql/world/2026_11_30_00_tortoisebots_boss_tactics_molten_core.sql` and
`forever/sql/world/2026_11_30_01_tortoisebots_boss_tactics_blackwing_lair.sql`.

| Raid | Map | Tactic rows | Stand rows | What runs |
|:---|:---|:---|:---|:---|
| Molten Core | 409 | 8 | 11 | Magmadar, Garr, Shazzrah, Golemagg, Baron Geddon |
| Blackwing Lair | 469 | 8 | — | Razorgore, Vaelastrasz, Broodlord, Chromaggus and Nefarian |

### Molten Core

- **Magmadar 11982**: his Lava Bomb 19411 (the cast his script makes on this core) drops a 5 yd fire patch, game object
  177704, at a random target: ranged keep 10 yd apart so one patch never covers two, and the generic step-away leaves
  the patch. 19411 is not a fire-school spell, so the row asks for no potion.
- **Garr 12057**: the Firesworn 12099 are paced one at a time and cleared before Garr while one is near.
- **Shazzrah 12264**: Arcane Explosion 19712 is interrupted, and ranged keep 26 yd apart (a 20 yd blast).
- **Golemagg the Incinerator 11988**: the main tank holds the donor camp, healers the midpoint, and ranged the two
  Core Rager spawns; the fire potion row names Magma Splash 13880 (his 13879 aura).
- **Baron Geddon 12056**: a Living Bomb 20475 carrier runs 10 yd clear. While he wears Inferno 19695 every bot, tanks
  included, keeps 20 yd from where he stands now (an `avoid_cast` row in mode `aura`), wherever he was pulled to: a bot
  inside 22 yd breaks off its cast or walk and takes the navmesh exit that keeps it least long in the blast (rings at 23,
  26 and 30 yd, every direction; a walk carrying it deeper is stopped when no exit exists), and no
  reach, Charge, Intercept, spread step, seat walk or Living Bomb runout whose route ends in or passes through the blast
  is taken until the aura ends (a reach to him, melee or ranged, waits the 8 s out). Near his spawn
  melee, ranged and healers prefer the seats 24-34 yd out (held 1 s after the 8 s aura). Each seat slot is measured
  from his current position, and one nearer than 24 yd is no seat. A bot without a clear seat (a crowded side, or the
  boss off his spawn) takes the radial walk-out instead.

Known gaps in Molten Core, deliberately not faked:

- Garr's donor AoE-off multiplier has no rule kind; the Firesworn pacing above is the add control that is expressible.
- Golemagg's Magma Splash back-off starts at 20 aura stacks (and stops in the burn phase); no kind reads a stack count,
  so the spread keeps members apart instead.
- Magmadar's donor "ranged stand 31 yd from the boss" is a distance from the boss, not a spacing; the spread row only
  keeps the ranged raid apart.
- Lava Bomb and the Firesworn death explosions are game-object/triggered damage, not boss casts; the generic hazard
  step-away and the heal triage cover them, not a rule row.

### Blackwing Lair

- **Razorgore the Untamed 12435**: non-tanks stay out of the 15 yd Cleave front, ranged keep 15 yd apart for War
  Stomp, and a ranged bot outside the cone inside 15 yd backs off. The orb's Possess phase stops the back-off.
- **Vaelastrasz the Corrupt 13020**: a Burning Adrenaline 23620 carrier runs 30 yd clear of the group, except the tank
  he is fighting: that carrier holds until another tank takes him (a Burning Adrenaline `away` row and the generic bomb
  runout, read again when the run starts; other bombs still run). A carrier he turns to mid-run stops where it is, also once its runout has outlasted the reaction that started it.
- **Broodlord Lashlayer 12017**: non-tanks stay out of the Cleave front within 18 yd, and a ranged non-victim inside
  18 yd steps out (Blast Wave).
- **Suppression room**: a rogue with Stealth and Disarm Trap walks to each ready suppression device 179784 and
  disarms it. The sequence is the raid strategy's, not a table row; a party without such a rogue runs nothing.
- **Chromaggus 14020**: a bot carrying Brood Affliction: Bronze 23170 uses Hourglass Sand (item 19183). The answer is
  the raid strategy's; the boss carries no row.
- **Nefarian 11583**: the corrupted stoneskin, healing stream and windfury totems (14663, 14664, 14666) are killed
  before the corrupted infernals 14668, and a mage carrying Wild Magic 23410 casts Ice Block. The fire nova totem
  14662 is left out because the core despawns it on its first update.

Known gaps in Blackwing Lair, deliberately not faked:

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
| `kind` | `interrupt`, `kill_first`, `behind` or `avoid_cast` on the five-mans; a raid may also use `spread`, `hold_kill`, `one_at_a_time`, `flee_on_aura` and the other raid kinds below |
| `target_entry` | the add or caster the rule is about; 0 = the boss itself |
| `spell_id` | interrupt/avoid_cast/flee_on_aura: the spell; spread: the splash the potion school comes from |
| `priority` | kill_first: lower is killed first; spread: a role mask for the protection potion (15 = every role) |
| `param` | behind/avoid_cast: the radius in yards; spread: the spacing; flee_on_aura: the clear distance |
| `tactic_mode` | the kind's mode word; avoid_cast: `all` (tanks leave the cast too) or `aura` (the blast is up while the caster wears `spell_id`, centred on where it stands, and every bot leaves it) |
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

**Where the keys go.** Every `AiPlayerbot.*` key, the raid knobs `AiPlayerbot.DungeonRunBossSpread`, `AiPlayerbot.DungeonRunBossProtectionPotion`, `AiPlayerbot.DungeonRunRaid`, `AiPlayerbot.DungeonRunRaidBossRules`, `AiPlayerbot.RaidReactions` and `AiPlayerbot.DungeonRunAuraTactics` included,
is read only from `aiplayerbot.conf` (next to `worldserver.conf`, or the file `AiPlayerbot.ConfigFile` names). A line in
`worldserver.conf.d/*.conf` sets nothing for the bots. See [How configuration works](../server/configuration.md).

## Raids

The shared raid kinds read the same table: `spread`, `tank_post`, `hold_kill`, `one_at_a_time`, `linked_death`,
`threat_successor`, `swap_on_aura`, `taunt_after_cast`, `dispel_priority`, `burn_mana`, `ranged_only`, `use_object`,
`heal_reserve`, `gate_hold`, `seek_*` (cloud and gather), `carrier` and the protection potion. A GameMaster turns the
table on with `AiPlayerbot.DungeonTactics = 1` (or a commanded group), like the five-man rows.

The optional kinds keep their own keys, off by default:

- `AiPlayerbot.DungeonRunBossSpread` (0) — the `spread` seats and spacing, including Shazzrah's 26 yd and
  Razorgore's 15 yd.
- `AiPlayerbot.DungeonRunBossProtectionPotion` (0) — a live `spread` row's fire/shadow/nature potion for the roles its
  `priority` masks. Molten Core's three fire rows ask every role for a Greater Fire Protection Potion.
- `AiPlayerbot.DungeonRunAuraTactics` (0) — `flee_on_aura`, so Baron Geddon's Living Bomb and Vaelastrasz's Burning
  Adrenaline carriers run out.
- `AiPlayerbot.BossStandWholeRaid` (0) — the stand seats' "in the fight" test, described above.

`hold_kill`, `one_at_a_time` and `interrupt` need no separate key. Stand seats need none either beyond the boss tactics
switch.

`behind`, `kill_first` and the Blackwing Lair strategy's suppression, sand, Ice Block and step-out rows need no
separate key either.

A pull wait (the join delay before damage dealers attack) never holds the raid's safety answers: a carrier's runout,
Broodlord's step-out and the Hourglass Sand run even while the bot waits to attack.

## Reading the log

Every rule that acts writes one `FiveMan tactic bot=<name> map=<id> rule=<rule> target=<entry>` line to the
worldserver log. The interrupt, kill-first, behind, avoid-cast and stand rules write one line each time they act. The
raid moves that run every tick add a detail tail. They write at most one line per bot and rule every 5 seconds:

| `rule=` | What moved | Tail |
| :--- | :--- | :--- |
| `spread` | a ranged bot stepping off its nearest member for a `spread` row (Magmadar, Shazzrah, Golemagg, Geddon) | `near_yd`, `near`, `spacing`, `step_yd` |
| `raid-spread` | the raid-survival spread reaction (`AiPlayerbot.RaidReactions`) | `near_yd`, `near`, `radius`, `step_yd` |
| `step-out` | a BWL ranged bot stepping away from Razorgore or Broodlord Lashlayer | `boss_yd`, `want_yd`, `step_yd` |
| `flee-on-aura` | a `flee_on_aura` carrier running clear (Living Bomb 20475, Burning Adrenaline) | `spell`, `radius`, `step_yd` |
| `bomb-runout` | the raid bomb runout reaction for the same carriers | `spell`, `radius` |
| `boss-pos` | where a boss with rows stands while its rules evaluate, one line per boss every 5 seconds | `x`, `y`, `z`, `hp`, `victim`, `bot_yd` |
| `hold-kill` | a DPS bot leaving a `hold_kill` boss alone while its adds live (Garr while a Firesworn lives): `skip` when a free bot passes him over, `switch` or `drop` when the hold action takes it off him | `skip`, `switch kill-first=<entry>`, `switch nearest=<entry>`, `drop` |
| `one-at-a-time` | a DPS bot holding off a `one_at_a_time` add that is not the pick (Garr's Firesworn, which erupt on death) | `held pick=<guid key>` |
| `gate-hold` | a DPS bot sparing a `gate_hold` subject at its health gate | `skip` |

When several bots stand on one point (after a teleport, for example), each spread step sends each bot in its own
direction. Before, they all took the same direction and landed on one spot again.

## Not on ForeverCore yet

The other five raids' boss rows (Naxxramas, Ahn'Qiraj ruins and temple, Zul'Gurub and Onyxia's Lair) arrive with
their own tickets, along with `add_crew`, pull gates, the seek walk-out and meet ladder, spread ring slots, and the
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
- `forever/tools/test_raid_tactic_logs.py` checks that the raid moves above write their throttled line and that both
  spread steps send stacked bots in their own directions. `tools/test_combat_spread_policy.cpp` spreads four bots
  from one point, and `tools/test_boss_tactics_policy.cpp` checks the 5-second throttle.
- `tools/test_boss_stand_reader.cpp` seats a multi-bot set, slides a window into its hold and releases it, and
  `tools/test_boss_stand_policy.cpp` covers the seat planner.
