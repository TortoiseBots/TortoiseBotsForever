-- Naxxramas (map 533) boss rows for the shared raid-tactics engine (issue #537).
--
-- Creature entries come from the ForeverCore world DB: the eleven encounter bosses and the adds their scripts summon
-- (Stalagg 15929, Feugen 15930, Crypt Guard 16573, Corpse Scarab 16698, Spore 16286, Zombie Chow 16360, and Kel'Thuzad's
-- four add types 16427/16428/16429/16441). Spell ids come from the classic scripts this core binds,
-- src/server/scripts/Custom/Classic/instances/naxxramas/classic_boss_*.cpp: a spell the script casts is listed even where forever/data/waterys/tactic-spells.csv has no client-DB2 row (the
-- report names those ids); a spell that the script does not cast is never listed.
--
-- Seats anchor at the boss's own spawn from world.creature (Sapphiron is spawned by the birth object at
-- 3522.56/-5236.76/137.626 and has no creature row), and use the donor coordinates already carried in the boss
-- policies for the Loatheb, Thaddius and Kel'Thuzad fight spots. A seat the mover cannot reach is given up after three
-- attempts and the bot falls back to its ordinary reach (BossStandPolicy.h StandSeatGivenUp).
--
-- Idempotent: the map's tactic and stand rows are deleted, then inserted. Tables from
-- 2026_11_20_00_tortoisebots_plans.sql and 2026_11_21_30_tortoisebots_boss_tactics_rfc.sql. Never edit this file once
-- applied; add a newer migration.

DELETE FROM `ai_boss_tactic` WHERE `map` = 533;
DELETE FROM `ai_boss_stand` WHERE `map` = 533;

INSERT INTO `ai_boss_tactic`
(`map`, `boss_entry`, `kind`, `target_entry`, `spell_id`, `priority`, `param`, `burn_order`, `hp_min`, `hp_max`,
 `tactic_mode`, `window_s`, `cycle_spell`, `cycle_s`, `spot_x`, `spot_y`, `spot_z`, `healers`, `comment`) VALUES
-- Anub'Rekhan: the Crypt Guards he summons die before the boss, the Corpse Scarabs after them.
(533, 15956, 'kill_first', 16573, 0, 1, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Anub''Rekhan: Crypt Guard 16573 first (summoned by Locust Swarm 28785)'),
(533, 15956, 'kill_first', 16698, 0, 3, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Anub''Rekhan: Corpse Scarabs 16698 after the guards'),
-- Loatheb: spores die under the raid so their cloud spreads Fungal Creep; the non-tanks gather inside it.
(533, 16011, 'kill_first', 16286, 0, 1, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Loatheb: Spore 16286 first; its death leaves the Fungal Creep cloud'),
(533, 16011, 'seek_aura', 16286, 29232, 50, 5, '', 0, 100, '', 10, 29234, 20, 2877.57, -3967.00, 274.188, 0,
 'Loatheb: gather on the dying Spore for Fungal Creep 29232; spot is the tank hold. cycle 29234/20 s unused: classic_boss_loatheb never casts 29234 and summons a Spore every 13 s'),
-- Patchwerk: damage dealers stay under the highest off-tank threat, so the soakers keep second and third place.
(533, 16028, 'threat_successor', 0, 0, 0, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Patchwerk: damage dealers capped at the highest off-tank threat so the soakers hold Hateful Strike 28308'),
(533, 16028, 'tank_post', 16028, 0, 1, 10, '', 0, 100, '', 120, 0, 0, 3300.00, -3228.00, 294.24, 0,
 'Patchwerk: soak tank waits at the lane beside the main tank, then engages'),
-- Gluth: the chow never reaches him to heal, and the tanks trade the boss at five Mortal Wound stacks.
(533, 15932, 'kill_first', 16360, 0, 1, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Gluth: Zombie Chow 16360 before it reaches the boss'),
(533, 15932, 'swap_on_aura', 0, 25646, 5, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Gluth: off-tank taunts at five Mortal Wound 25646 stacks'),
-- Thaddius' two constructs must fall together: equalise their health, hold, then burn them in the same window.
(533, 15929, 'linked_death', 15930, 0, 0, 5, '15929,15930', 0, 100, '', 5, 0, 0, 0, 0, 0, 0,
 'Thaddius: Stalagg 15929 and Feugen 15930 die together'),
(533, 15930, 'linked_death', 15929, 0, 0, 5, '15930,15929', 0, 100, '', 5, 0, 0, 0, 0, 0, 0,
 'Thaddius: Feugen 15930 and Stalagg 15929 die together'),
-- Grobbulus: melee leaves the Slime Spray front; the injection carrier runs clear of the raid.
(533, 15931, 'behind', 0, 0, 0, 10, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Grobbulus: non-tanks leave the Slime Spray 28157 front cone'),
(533, 15931, 'flee_on_aura', 0, 28169, 0, 15, '', 0, 100, 'away', 7, 0, 0, 0, 0, 0, 0,
 'Grobbulus: Mutating Injection 28169 carrier runs 15 yd clear of the group'),
-- Sapphiron: the air-phase Life Drain is interrupted, and the raid spreads for the breath and blizzard.
(533, 15989, 'interrupt', 0, 28542, 0, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Sapphiron: Life Drain 28542'),
(533, 15989, 'spread', 0, 0, 0, 10, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Sapphiron: ranged keep 10 yd apart for Frost Breath 28524 and Blizzard 28560'),
-- Kel'Thuzad: soldiers before weavers before abominations before guardians; Frost Blast carriers run out.
(533, 16427, 'kill_first', 16427, 0, 1, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Kel''Thuzad: Soldiers of the Frozen Wastes 16427 first'),
(533, 16429, 'kill_first', 16429, 0, 2, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Kel''Thuzad: Soul Weavers 16429 second'),
(533, 16428, 'kill_first', 16428, 0, 3, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Kel''Thuzad: Unstoppable Abominations 16428 third'),
(533, 16441, 'kill_first', 16441, 0, 4, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Kel''Thuzad: Guardians of Icecrown 16441 last'),
-- Kel'Thuzad: a tank holds the Guardian add where it stands, then engages it. A per-boss stand row cannot do
-- this: FindBossStand only seats a tank on the unit whose victim it already holds at melee range, so a Guardian
-- seat on Kel'Thuzad's entry could only ever select his own tank.
(533, 15990, 'tank_post', 16441, 0, 1, 65, '', 0, 40, 'hold_spot', 120, 0, 0, 3746.05, -5112.74, 142.031, 2,
 'Kel''Thuzad: slot-1 tank intercepts the Guardian 16441 (hold_spot; 65-yd arrival covers the 4 window spawns; engage the nearest live one, then drag back; 2 healers within 30 yd; band 0-40%: spawn below 40%)'),
(533, 15990, 'flee_on_aura', 0, 27808, 0, 10, '', 0, 100, 'away', 7, 0, 0, 0, 0, 0, 0,
 'Kel''Thuzad: Frost Blast 27808 carrier runs 10 yd clear'),
(533, 15990, 'spread', 0, 0, 0, 10, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Kel''Thuzad: ranged keep 10 yd apart for Frost Blast 27808 and Detonate Mana 27819'),
-- Four Horsemen: their marks must never be cleansed; the rows also make each horseman a boss the fight switch sees
-- (their world templates carry no dungeon-boss flag).
(533, 16062, 'dispel_priority', 0, 28834, 0, 0, '', 0, 100, 'never', 7, 0, 0, 0, 0, 0, 0,
 'Highlord Mograine: Mark of Mograine 28834 is never dispelled'),
(533, 16063, 'dispel_priority', 0, 28835, 0, 0, '', 0, 100, 'never', 7, 0, 0, 0, 0, 0, 0,
 'Sir Zeliek: Mark of Zeliek 28835 is never dispelled'),
(533, 16064, 'dispel_priority', 0, 28832, 0, 0, '', 0, 100, 'never', 7, 0, 0, 0, 0, 0, 0,
 'Thane Korth''azz: Mark of Korth''azz 28832 is never dispelled'),
(533, 16065, 'dispel_priority', 0, 28833, 0, 0, '', 0, 100, 'never', 7, 0, 0, 0, 0, 0, 0,
 'Lady Blaumeux: Mark of Blaumeux 28833 is never dispelled');

-- Kel'Thuzad: no melee stand seat. The melee seat stood 8.3 yd from the tank seat while the encounter requires
-- 10-yd spreading (spread row above): the spread action (ACTION_EMERGENCY+1) would push the melee bot out and the
-- stand action (ACTION_EMERGENCY) would pull it straight back, oscillating forever. Melee stay on the boss through
-- the ordinary tank-victim rule instead of a fixed seat.
-- Four Horsemen: no corner stand seats. The rotation listener (FourHorsemenRotationPolicy) owns the
-- corners: it reads them off the live horsemen, which the tanks drag out of the spawn cluster. Spawn-anchored
-- seats go stale the moment a tank establishes a real corner (8-yd window on the spawn), and while the bosses
-- pile together the unconditional seats pin tanks inside overlapping mark areas. Seats return with a mechanism
-- that follows the live horsemen.
INSERT INTO `ai_boss_stand`
(`map`, `boss_entry`, `anchor`, `anchor_x`, `anchor_y`, `anchor_r`, `role`, `window_spell`, `aura`, `side`, `seq`,
 `x`, `y`, `z`, `slots`, `hold_ms`, `window_signal`, `comment`) VALUES
-- Anub'Rekhan: collapse to the room centre when Locust Swarm lands (the swarm does not move him).
(533, 15956, 1, 3272.49, -3476.27, 40, 'healer', 28785, 0, 0, 0, 3297.49, -3476.27, 287.161, 1, 8000, 'cast',
 'Anub''Rekhan: healer seat 25 yd out during Locust Swarm 28785 (never on the boss, which does not move for the cast)'),
(533, 15956, 1, 3272.49, -3476.27, 40, 'ranged', 28785, 0, 1, 0, 3297.49, -3476.27, 287.161, 1, 8000, 'cast',
 'Anub''Rekhan: ranged seat 25 yd out during Locust Swarm 28785 (never on the boss, which does not move for the cast)'),
-- Anub'Rekhan: no melee seat. Melee must stay on the boss to begin with; a stand row here would only drag a
-- retreating bot back underneath him as the damaging aura starts.
-- Heigan: no dance stand seats. During the dance Heigan teleports onto the platform and casts Plague Cloud there,
-- so platform seats would hold casters inside the cloud. The dance movement (safe sections + suppression of all
-- other movement) already positions the raid; the platform hold action covers the fight phase. Ranged/healers keep
-- no stand row here; the tank holds the boss where he stands.
(533, 15936, 1, 2793.86, -3707.38, 25, 'tank', 0, 0, 0, 0, 2793.86, -3707.38, 276.627, 1, 8000, 'cast',
 'Heigan: main tank at the boss'),
-- Loatheb: tank and ranged hold the donor spots; melee stays on the boss.
(533, 16011, 1, 2909.00, -3997.41, 12, 'tank', 0, 0, 0, 0, 2877.57, -3967.00, 274.188, 1, 8000, 'cast',
 'Loatheb: tank spot'),
(533, 16011, 1, 2909.00, -3997.41, 12, 'ranged', 0, 0, 0, 0, 2896.96, -3980.61, 274.188, 2, 8000, 'cast',
 'Loatheb: ranged spot'),
(533, 16011, 1, 2909.00, -3997.41, 12, 'healer', 0, 0, 1, 0, 2896.96, -3980.61, 274.188, 2, 8000, 'cast',
 'Loatheb: healer spot'),
(533, 16011, 1, 2909.00, -3997.41, 12, 'melee', 0, 0, 0, 0, 2905.00, -3993.00, 274.188, 1, 8000, 'cast',
 'Loatheb: melee stays on the boss'),
-- The tank walks the boss 43.7 yd to the destination above; anchor 1 stops applying 12 yd out, so the same four
-- seats are repeated on anchor 2 at the destination. The mover bridges the gap; the hold (8 s) carries the seat.
(533, 16011, 2, 2877.57, -3967.00, 12, 'tank', 0, 0, 0, 0, 2877.57, -3967.00, 274.188, 1, 8000, 'cast',
 'Loatheb: tank spot holds at the destination once the boss arrives there'),
(533, 16011, 2, 2877.57, -3967.00, 12, 'ranged', 0, 0, 0, 0, 2896.96, -3980.61, 274.188, 2, 8000, 'cast',
 'Loatheb: ranged spot holds at the destination once the boss arrives there'),
(533, 16011, 2, 2877.57, -3967.00, 12, 'healer', 0, 0, 1, 0, 2896.96, -3980.61, 274.188, 2, 8000, 'cast',
 'Loatheb: healer spot holds at the destination once the boss arrives there'),
(533, 16011, 2, 2877.57, -3967.00, 12, 'melee', 0, 0, 0, 0, 2873.57, -3962.59, 274.188, 1, 8000, 'cast',
 'Loatheb: melee stays on the boss at the destination once the boss arrives there'),
-- Patchwerk: main tank at the boss, two melee lanes, ranged and healer behind them.
(533, 16028, 1, 3308.46, -3232.08, 14, 'tank', 0, 0, 0, 0, 3308.46, -3232.08, 294.24, 1, 8000, 'cast',
 'Patchwerk: main tank at the boss'),
(533, 16028, 1, 3308.46, -3232.08, 14, 'melee', 0, 0, 0, 0, 3304.46, -3226.08, 294.24, 1, 8000, 'cast',
 'Patchwerk: soak lane west of the main tank'),
(533, 16028, 1, 3308.46, -3232.08, 14, 'melee', 0, 0, 1, 0, 3304.46, -3238.08, 294.24, 1, 8000, 'cast',
 'Patchwerk: soak lane east of the main tank'),
(533, 16028, 1, 3308.46, -3232.08, 14, 'ranged', 0, 0, 0, 0, 3293.00, -3220.00, 294.24, 2, 8000, 'cast',
 'Patchwerk: ranged west seat'),
(533, 16028, 1, 3308.46, -3232.08, 14, 'ranged', 0, 0, 1, 0, 3293.00, -3244.00, 294.24, 2, 8000, 'cast',
 'Patchwerk: ranged east seat'),
(533, 16028, 1, 3308.46, -3232.08, 14, 'healer', 0, 0, 1, 0, 3296.00, -3232.00, 294.24, 2, 8000, 'cast',
 'Patchwerk: healer seat behind the lanes'),
-- Razuvious: the tank holds him where he stands; the raid spreads around the understudies.
(533, 16061, 1, 2755.56, -3098.04, 15, 'tank', 0, 0, 0, 0, 2755.56, -3098.04, 267.86, 1, 8000, 'cast',
 'Razuvious: main tank at the boss'),
(533, 16061, 1, 2755.56, -3098.04, 15, 'melee', 0, 0, 0, 0, 2759.56, -3098.04, 267.86, 1, 8000, 'cast',
 'Razuvious: melee east seat'),
(533, 16061, 1, 2755.56, -3098.04, 15, 'melee', 0, 0, 1, 0, 2755.56, -3094.04, 267.86, 1, 8000, 'cast',
 'Razuvious: melee north seat'),
(533, 16061, 1, 2755.56, -3098.04, 15, 'ranged', 0, 0, 0, 0, 2765.56, -3088.04, 267.86, 3, 8000, 'cast',
 'Razuvious: ranged east seat'),
(533, 16061, 1, 2755.56, -3098.04, 15, 'healer', 0, 0, 1, 0, 2745.56, -3088.04, 267.86, 3, 8000, 'cast',
 'Razuvious: healer west seat'),
-- Thaddius: main tank holds the floor centre. The polarity sides have NO unconditional seats: sides are assigned geometrically without reading each bot's charge, so opposite-charge bots would keep nearby seats after a polarity change while same-charge bots stay split. Seats return with charge-aware selection.
(533, 15928, 1, 3512.19, -2928.58, 15, 'tank', 0, 0, 0, 0, 3512.19, -2928.58, 304.02, 1, 8000, 'cast',
 'Thaddius: main tank at the floor centre'),
-- Sapphiron: no fixed hide seats. Cover means standing behind an actual iceblocked player, which only the live
-- encounter knows (sapphiron hide action, EMERGENCY+6, computes real cover behind Icebolt targets); fixed room
-- coordinates cannot verify blocked line of sight and would compete with it at the same emergency priority.
-- Seats return with destinations selected from actual iceblock positions. Interrupt + spread tactic rows stay.
-- Kel'Thuzad: main tank anchor, the ranged ring and the healer spot (donor coordinates). Seats stay inside a
-- caster's range of a boss held at the anchor: one slot per point, each 20 yd out (ranged north and east, healer
-- west), so no valid seat strands a bot out of spell range. The guardian add has no stand row: FindBossStand only seats a tank on the unit whose
-- victim it already holds at melee range, so a per-boss Guardian seat could only ever select Kel'Thuzad's own
-- tank; the Guardian tank is covered by the Patchwerk-style tank_post post instead (added below).
(533, 15990, 1, 3716.38, -5106.78, 40, 'tank', 0, 0, 0, 0, 3709.19, -5104.86, 142.031, 1, 8000, 'cast',
 'Kel''Thuzad: main tank anchor'),
(533, 15990, 1, 3716.38, -5106.78, 40, 'ranged', 0, 0, 0, 0, 3716.38, -5086.78, 142.031, 1, 8000, 'cast',
 'Kel''Thuzad: ranged ring north'),
(533, 15990, 1, 3716.38, -5106.78, 40, 'ranged', 0, 0, 1, 0, 3736.38, -5106.78, 142.031, 1, 8000, 'cast',
 'Kel''Thuzad: ranged ring east'),
(533, 15990, 1, 3716.38, -5106.78, 40, 'healer', 0, 0, 0, 0, 3696.38, -5106.78, 142.031, 1, 8000, 'cast',
 'Kel''Thuzad: healer spot');
