-- Naxxramas (map 533) boss rows for the shared raid-tactics engine (issue #537).
--
-- Creature entries come from the ForeverCore world DB: the eleven encounter bosses and the adds their scripts summon
-- (Stalagg 15929, Feugen 15930, Crypt Guard 16573, Corpse Scarab 16698, Spore 16286, Zombie Chow 16360, and Kel'Thuzad's
-- four add types 16427/16428/16429/16441). Spell ids come from src/server/scripts/Northrend/Naxxramas: a spell the
-- script casts on this core is listed even where forever/data/waterys/tactic-spells.csv has no client-DB2 row (the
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
 `tactic_mode`, `window_s`, `cycle_spell`, `cycle_s`, `spot_x`, `spot_y`, `spot_z`, `comment`) VALUES
-- Anub'Rekhan: the Crypt Guards he summons die before the boss, the Corpse Scarabs after them.
(533, 15956, 'kill_first', 16573, 0, 1, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0,
 'Anub''Rekhan: Crypt Guard 16573 first (summoned by Locust Swarm 28785)'),
(533, 15956, 'kill_first', 16698, 0, 3, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0,
 'Anub''Rekhan: Corpse Scarabs 16698 after the guards'),
-- Loatheb: spores die under the raid so their cloud spreads Fungal Creep; the non-tanks gather inside it.
(533, 16011, 'kill_first', 16286, 0, 1, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0,
 'Loatheb: Spore 16286 first; its death leaves the Fungal Creep cloud'),
(533, 16011, 'seek_aura', 16286, 29232, 50, 5, '', 0, 100, '', 10, 29234, 20, 2877.57, -3967.00, 274.188,
 'Loatheb: gather on the dying Spore for Fungal Creep 29232 (spawn cast 29234); spot is the tank hold'),
-- Patchwerk: damage dealers stay under the highest off-tank threat, so the soakers keep second and third place.
(533, 16028, 'threat_successor', 0, 0, 0, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0,
 'Patchwerk: damage dealers capped at the highest off-tank threat so the soakers hold Hateful Strike 28308'),
(533, 16028, 'tank_post', 16028, 0, 1, 10, '', 0, 100, '', 120, 0, 0, 3300.00, -3228.00, 294.24,
 'Patchwerk: soak tank waits at the lane beside the main tank, then engages'),
-- Gluth: the chow never reaches him to heal, and the tanks trade the boss at five Mortal Wound stacks.
(533, 15932, 'kill_first', 16360, 0, 1, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0,
 'Gluth: Zombie Chow 16360 before it reaches the boss'),
(533, 15932, 'swap_on_aura', 0, 25646, 5, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0,
 'Gluth: off-tank taunts at five Mortal Wound 25646 stacks'),
-- Thaddius' two constructs must fall together: equalise their health, hold, then burn them in the same window.
(533, 15929, 'linked_death', 15930, 0, 0, 5, '15929,15930', 0, 100, '', 5, 0, 0, 0, 0, 0,
 'Thaddius: Stalagg 15929 and Feugen 15930 die together'),
(533, 15930, 'linked_death', 15929, 0, 0, 5, '15930,15929', 0, 100, '', 5, 0, 0, 0, 0, 0,
 'Thaddius: Feugen 15930 and Stalagg 15929 die together'),
-- Grobbulus: melee leaves the Slime Spray front; the injection carrier runs clear of the raid.
(533, 15931, 'behind', 0, 0, 0, 10, '', 0, 100, '', 7, 0, 0, 0, 0, 0,
 'Grobbulus: non-tanks leave the Slime Spray 28157 front cone'),
(533, 15931, 'flee_on_aura', 0, 28169, 0, 15, '', 0, 100, 'away', 7, 0, 0, 0, 0, 0,
 'Grobbulus: Mutating Injection 28169 carrier runs 15 yd clear of the group'),
-- Sapphiron: the air-phase Life Drain is interrupted, and the raid spreads for the breath and blizzard.
(533, 15989, 'interrupt', 0, 28542, 0, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0,
 'Sapphiron: Life Drain 28542'),
(533, 15989, 'spread', 0, 0, 0, 10, '', 0, 100, '', 7, 0, 0, 0, 0, 0,
 'Sapphiron: ranged keep 10 yd apart for Frost Breath 28524 and Blizzard 28560'),
-- Kel'Thuzad: soldiers before weavers before abominations before guardians; Frost Blast carriers run out.
(533, 16427, 'kill_first', 16427, 0, 1, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0,
 'Kel''Thuzad: Soldiers of the Frozen Wastes 16427 first'),
(533, 16429, 'kill_first', 16429, 0, 2, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0,
 'Kel''Thuzad: Soul Weavers 16429 second'),
(533, 16428, 'kill_first', 16428, 0, 3, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0,
 'Kel''Thuzad: Unstoppable Abominations 16428 third'),
(533, 16441, 'kill_first', 16441, 0, 4, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0,
 'Kel''Thuzad: Guardians of Icecrown 16441 last'),
-- Kel'Thuzad: a tank holds the Guardian add where it stands, then engages it. A per-boss stand row cannot do
-- this: FindBossStand only seats a tank on the unit whose victim it already holds at melee range, so a Guardian
-- seat on Kel'Thuzad's entry could only ever select his own tank.
(533, 15990, 'tank_post', 16441, 0, 1, 10, '', 0, 100, '', 120, 0, 0, 3746.05, -5112.74, 142.031,
 'Kel''Thuzad: tank holds the Guardian of Icecrown 16441 at its spawn, then engages'),
(533, 15990, 'flee_on_aura', 0, 27808, 0, 10, '', 0, 100, 'away', 7, 0, 0, 0, 0, 0,
 'Kel''Thuzad: Frost Blast 27808 carrier runs 10 yd clear'),
(533, 15990, 'spread', 0, 0, 0, 10, '', 0, 100, '', 7, 0, 0, 0, 0, 0,
 'Kel''Thuzad: ranged keep 10 yd apart for Frost Blast 27808 and Detonate Mana 27819'),
-- Four Horsemen: their marks must never be cleansed; the rows also make each horseman a boss the fight switch sees
-- (their world templates carry no dungeon-boss flag).
(533, 16062, 'dispel_priority', 0, 28834, 0, 0, '', 0, 100, 'never', 7, 0, 0, 0, 0, 0,
 'Highlord Mograine: Mark of Mograine 28834 is never dispelled'),
(533, 16063, 'dispel_priority', 0, 28835, 0, 0, '', 0, 100, 'never', 7, 0, 0, 0, 0, 0,
 'Sir Zeliek: Mark of Zeliek 28835 is never dispelled'),
(533, 16064, 'dispel_priority', 0, 28832, 0, 0, '', 0, 100, 'never', 7, 0, 0, 0, 0, 0,
 'Thane Korth''azz: Mark of Korth''azz 28832 is never dispelled'),
(533, 16065, 'dispel_priority', 0, 28833, 0, 0, '', 0, 100, 'never', 7, 0, 0, 0, 0, 0,
 'Lady Blaumeux: Mark of Blaumeux 28833 is never dispelled');

INSERT INTO `ai_boss_stand`
(`map`, `boss_entry`, `anchor`, `anchor_x`, `anchor_y`, `anchor_r`, `role`, `window_spell`, `aura`, `side`, `seq`,
 `x`, `y`, `z`, `slots`, `hold_ms`, `window_signal`, `comment`) VALUES
-- Anub'Rekhan: collapse to the room centre when Locust Swarm lands (the swarm does not move him).
(533, 15956, 1, 3272.49, -3476.27, 40, 'healer', 28785, 0, 0, 0, 3272.49, -3476.27, 287.161, 8, 8000, 'cast',
 'Anub''Rekhan: healer centre seat during Locust Swarm 28785'),
(533, 15956, 1, 3272.49, -3476.27, 40, 'ranged', 28785, 0, 1, 0, 3272.49, -3476.27, 287.161, 8, 8000, 'cast',
 'Anub''Rekhan: ranged centre seat during Locust Swarm 28785'),
(533, 15956, 1, 3272.49, -3476.27, 40, 'melee', 28785, 0, 0, 0, 3274.49, -3476.27, 287.161, 8, 8000, 'cast',
 'Anub''Rekhan: melee centre seat during Locust Swarm 28785'),
-- Heigan: the ranged and healers hold the platform while he is in the dance (stopped, no target, Plague Cloud up).
(533, 15936, 1, 2793.86, -3707.38, 25, 'healer', 29350, 29350, 0, 0, 2794.26, -3706.67, 276.54, 5, 15000,
 'stopped_no_target', 'Heigan: healer platform hold during the dance (Plague Cloud 29350)'),
(533, 15936, 1, 2793.86, -3707.38, 25, 'ranged', 29350, 29350, 1, 0, 2794.26, -3706.67, 276.54, 5, 15000,
 'stopped_no_target', 'Heigan: ranged platform hold during the dance (Plague Cloud 29350)'),
(533, 15936, 1, 2793.86, -3707.38, 25, 'tank', 0, 0, 0, 0, 2793.86, -3707.38, 276.627, 1, 8000, 'cast',
 'Heigan: main tank at the boss'),
-- Loatheb: tank and ranged hold the donor spots; melee stays on the boss.
(533, 16011, 1, 2909.00, -3997.41, 12, 'tank', 0, 0, 0, 0, 2877.57, -3967.00, 274.188, 1, 8000, 'cast',
 'Loatheb: tank spot'),
(533, 16011, 1, 2909.00, -3997.41, 12, 'ranged', 0, 0, 0, 0, 2896.96, -3980.61, 274.188, 4, 8000, 'cast',
 'Loatheb: ranged spot'),
(533, 16011, 1, 2909.00, -3997.41, 12, 'healer', 0, 0, 1, 0, 2896.96, -3980.61, 274.188, 4, 8000, 'cast',
 'Loatheb: healer spot'),
(533, 16011, 1, 2909.00, -3997.41, 12, 'melee', 0, 0, 0, 0, 2905.00, -3993.00, 274.188, 6, 8000, 'cast',
 'Loatheb: melee stays on the boss'),
-- The tank walks the boss 43.7 yd to the destination above; anchor 1 stops applying 12 yd out, so the same four
-- seats are repeated on anchor 2 at the destination. The mover bridges the gap; the hold (8 s) carries the seat.
(533, 16011, 2, 2877.57, -3967.00, 12, 'tank', 0, 0, 0, 0, 2877.57, -3967.00, 274.188, 1, 8000, 'cast',
 'Loatheb: tank spot holds at the destination once the boss arrives there'),
(533, 16011, 2, 2877.57, -3967.00, 12, 'ranged', 0, 0, 0, 0, 2896.96, -3980.61, 274.188, 4, 8000, 'cast',
 'Loatheb: ranged spot holds at the destination once the boss arrives there'),
(533, 16011, 2, 2877.57, -3967.00, 12, 'healer', 0, 0, 1, 0, 2896.96, -3980.61, 274.188, 4, 8000, 'cast',
 'Loatheb: healer spot holds at the destination once the boss arrives there'),
(533, 16011, 2, 2877.57, -3967.00, 12, 'melee', 0, 0, 0, 0, 2905.00, -3993.00, 274.188, 6, 8000, 'cast',
 'Loatheb: melee stays on the boss at the destination once the boss arrives there'),
-- Patchwerk: main tank at the boss, two melee lanes, ranged and healer behind them.
(533, 16028, 1, 3308.46, -3232.08, 14, 'tank', 0, 0, 0, 0, 3308.46, -3232.08, 294.24, 1, 8000, 'cast',
 'Patchwerk: main tank at the boss'),
(533, 16028, 1, 3308.46, -3232.08, 14, 'melee', 0, 0, 0, 0, 3304.46, -3226.08, 294.24, 4, 8000, 'cast',
 'Patchwerk: soak lane west of the main tank'),
(533, 16028, 1, 3308.46, -3232.08, 14, 'melee', 0, 0, 1, 0, 3304.46, -3238.08, 294.24, 4, 8000, 'cast',
 'Patchwerk: soak lane east of the main tank'),
(533, 16028, 1, 3308.46, -3232.08, 14, 'ranged', 0, 0, 0, 0, 3293.00, -3220.00, 294.24, 4, 8000, 'cast',
 'Patchwerk: ranged west seat'),
(533, 16028, 1, 3308.46, -3232.08, 14, 'ranged', 0, 0, 1, 0, 3293.00, -3244.00, 294.24, 4, 8000, 'cast',
 'Patchwerk: ranged east seat'),
(533, 16028, 1, 3308.46, -3232.08, 14, 'healer', 0, 0, 1, 0, 3296.00, -3232.00, 294.24, 2, 8000, 'cast',
 'Patchwerk: healer seat behind the lanes'),
-- Razuvious: the tank holds him where he stands; the raid spreads around the understudies.
(533, 16061, 1, 2755.56, -3098.04, 15, 'tank', 0, 0, 0, 0, 2755.56, -3098.04, 267.86, 1, 8000, 'cast',
 'Razuvious: main tank at the boss'),
(533, 16061, 1, 2755.56, -3098.04, 15, 'melee', 0, 0, 0, 0, 2759.56, -3098.04, 267.86, 4, 8000, 'cast',
 'Razuvious: melee east seat'),
(533, 16061, 1, 2755.56, -3098.04, 15, 'melee', 0, 0, 1, 0, 2755.56, -3094.04, 267.86, 4, 8000, 'cast',
 'Razuvious: melee north seat'),
(533, 16061, 1, 2755.56, -3098.04, 15, 'ranged', 0, 0, 0, 0, 2765.56, -3088.04, 267.86, 5, 8000, 'cast',
 'Razuvious: ranged east seat'),
(533, 16061, 1, 2755.56, -3098.04, 15, 'healer', 0, 0, 1, 0, 2745.56, -3088.04, 267.86, 3, 8000, 'cast',
 'Razuvious: healer west seat'),
-- Thaddius: the two polarity sides plus the uncharged centre (donor spots on the floor).
(533, 15928, 1, 3512.19, -2928.58, 15, 'tank', 0, 0, 0, 0, 3512.19, -2928.58, 304.02, 1, 8000, 'cast',
 'Thaddius: main tank at the floor centre'),
(533, 15928, 1, 3512.19, -2928.58, 15, 'melee', 0, 0, 0, 0, 3508.29, -2920.12, 304.02, 3, 8000, 'cast',
 'Thaddius: left melee polarity spot'),
(533, 15928, 1, 3512.19, -2928.58, 15, 'melee', 0, 0, 1, 0, 3519.74, -2931.69, 304.02, 3, 8000, 'cast',
 'Thaddius: right melee polarity spot'),
(533, 15928, 1, 3512.19, -2928.58, 15, 'ranged', 0, 0, 0, 0, 3501.72, -2913.36, 304.02, 4, 8000, 'cast',
 'Thaddius: left ranged polarity spot'),
(533, 15928, 1, 3512.19, -2928.58, 15, 'ranged', 0, 0, 1, 0, 3524.32, -2936.26, 304.02, 4, 8000, 'cast',
 'Thaddius: right ranged polarity spot'),
(533, 15928, 1, 3512.19, -2928.58, 15, 'healer', 0, 0, 0, 0, 3504.68, -2936.68, 304.02, 3, 8000, 'cast',
 'Thaddius: healer centre spot'),
(533, 15928, 1, 3512.19, -2928.58, 15, 'healer', 0, 0, 1, 0, 3516.19, -2936.68, 304.02, 3, 8000, 'cast',
 'Thaddius: healer east spot'),
-- Sapphiron: the hide points sit behind the boss, away from the entrance. The window is Frost Breath 28524, the
-- cast the air phase schedules (Icebolt 28522 picks the iceblock targets alongside it); Life Drain 28542 is only
-- scheduled again on landing, so it can never open an air-phase seat.
(533, 15989, 1, 3522.56, -5236.76, 25, 'ranged', 28524, 0, 0, 0, 3517.63, -5255.50, 137.626, 6, 10000, 'cast',
 'Sapphiron: ranged hide point during the air phase (Frost Breath 28524)'),
(533, 15989, 1, 3522.56, -5236.76, 25, 'healer', 28524, 0, 1, 0, 3517.63, -5255.50, 137.626, 5, 10000, 'cast',
 'Sapphiron: healer hide point during the air phase (Frost Breath 28524)'),
(533, 15989, 1, 3522.56, -5236.76, 25, 'melee', 28524, 0, 0, 0, 3522.56, -5246.76, 137.626, 6, 10000, 'cast',
 'Sapphiron: melee hide point during the air phase (Frost Breath 28524)'),
-- Kel'Thuzad: main tank and guardian tank anchors, the ranged ring and the healer spot (donor coordinates).
-- Kel'Thuzad: main tank anchor, the ranged ring and the healer spot (donor coordinates). Seats stay inside a
-- caster's range of a boss held at the anchor: two slots per point (20 and 29 yd out), so no valid seat strands
-- a bot out of spell range. The guardian add has no stand row: FindBossStand only seats a tank on the unit whose
-- victim it already holds at melee range, so a per-boss Guardian seat could only ever select Kel'Thuzad's own
-- tank; the Guardian tank is covered by the Patchwerk-style tank_post post instead (added below).
(533, 15990, 1, 3716.38, -5106.78, 40, 'tank', 0, 0, 0, 0, 3709.19, -5104.86, 142.031, 1, 8000, 'cast',
 'Kel''Thuzad: main tank anchor'),
(533, 15990, 1, 3716.38, -5106.78, 40, 'ranged', 0, 0, 0, 0, 3716.38, -5086.78, 142.031, 2, 8000, 'cast',
 'Kel''Thuzad: ranged ring north'),
(533, 15990, 1, 3716.38, -5106.78, 40, 'ranged', 0, 0, 1, 0, 3736.38, -5106.78, 142.031, 2, 8000, 'cast',
 'Kel''Thuzad: ranged ring east'),
(533, 15990, 1, 3716.38, -5106.78, 40, 'healer', 0, 0, 0, 0, 3696.38, -5106.78, 142.031, 2, 8000, 'cast',
 'Kel''Thuzad: healer spot'),
(533, 15990, 1, 3716.38, -5106.78, 40, 'melee', 0, 0, 0, 0, 3716.38, -5100.78, 142.031, 2, 8000, 'cast',
 'Kel''Thuzad: melee spot'),
-- Four Horsemen: one corner set per horseman, taken from its own spawn; the rotation listener moves the raid between
-- them and these seats hold the raid at the corner it is fighting at.
(533, 16062, 1, 2524.32, -2951.28, 8, 'tank', 0, 0, 0, 0, 2524.32, -2951.28, 245.633, 1, 8000, 'cast',
 'Highlord Mograine: tank at his corner'),
(533, 16062, 1, 2524.32, -2951.28, 8, 'melee', 0, 0, 0, 0, 2527.32, -2951.28, 245.633, 3, 8000, 'cast',
 'Highlord Mograine: melee corner seat'),
(533, 16062, 1, 2524.32, -2951.28, 8, 'melee', 0, 0, 1, 0, 2524.32, -2948.28, 245.633, 3, 8000, 'cast',
 'Highlord Mograine: melee corner seat'),
(533, 16062, 1, 2524.32, -2951.28, 8, 'ranged', 0, 0, 0, 0, 2521.32, -2951.28, 245.633, 3, 8000, 'cast',
 'Highlord Mograine: ranged corner seat'),
(533, 16062, 1, 2524.32, -2951.28, 8, 'ranged', 0, 0, 1, 0, 2524.32, -2954.28, 245.633, 3, 8000, 'cast',
 'Highlord Mograine: ranged corner seat'),
(533, 16062, 1, 2524.32, -2951.28, 8, 'healer', 0, 0, 0, 0, 2521.32, -2948.28, 245.633, 2, 8000, 'cast',
 'Highlord Mograine: healer corner seat'),
(533, 16063, 1, 2528.79, -2948.58, 8, 'tank', 0, 0, 0, 0, 2528.79, -2948.58, 245.633, 1, 8000, 'cast',
 'Sir Zeliek: tank at his corner'),
(533, 16063, 1, 2528.79, -2948.58, 8, 'melee', 0, 0, 0, 0, 2531.79, -2948.58, 245.633, 3, 8000, 'cast',
 'Sir Zeliek: melee corner seat'),
(533, 16063, 1, 2528.79, -2948.58, 8, 'melee', 0, 0, 1, 0, 2528.79, -2945.58, 245.633, 3, 8000, 'cast',
 'Sir Zeliek: melee corner seat'),
(533, 16063, 1, 2528.79, -2948.58, 8, 'ranged', 0, 0, 0, 0, 2525.79, -2948.58, 245.633, 3, 8000, 'cast',
 'Sir Zeliek: ranged corner seat'),
(533, 16063, 1, 2528.79, -2948.58, 8, 'ranged', 0, 0, 1, 0, 2528.79, -2951.58, 245.633, 3, 8000, 'cast',
 'Sir Zeliek: ranged corner seat'),
(533, 16063, 1, 2528.79, -2948.58, 8, 'healer', 0, 0, 0, 0, 2525.79, -2945.58, 245.633, 2, 8000, 'cast',
 'Sir Zeliek: healer corner seat'),
(533, 16064, 1, 2517.33, -2959.21, 8, 'tank', 0, 0, 0, 0, 2517.33, -2959.21, 245.635, 1, 8000, 'cast',
 'Thane Korth''azz: tank at his corner'),
(533, 16064, 1, 2517.33, -2959.21, 8, 'melee', 0, 0, 0, 0, 2520.33, -2959.21, 245.635, 3, 8000, 'cast',
 'Thane Korth''azz: melee corner seat'),
(533, 16064, 1, 2517.33, -2959.21, 8, 'melee', 0, 0, 1, 0, 2517.33, -2956.21, 245.635, 3, 8000, 'cast',
 'Thane Korth''azz: melee corner seat'),
(533, 16064, 1, 2517.33, -2959.21, 8, 'ranged', 0, 0, 0, 0, 2514.33, -2959.21, 245.635, 3, 8000, 'cast',
 'Thane Korth''azz: ranged corner seat'),
(533, 16064, 1, 2517.33, -2959.21, 8, 'ranged', 0, 0, 1, 0, 2517.33, -2962.21, 245.635, 3, 8000, 'cast',
 'Thane Korth''azz: ranged corner seat'),
(533, 16064, 1, 2517.33, -2959.21, 8, 'healer', 0, 0, 0, 0, 2514.33, -2956.21, 245.635, 2, 8000, 'cast',
 'Thane Korth''azz: healer corner seat'),
(533, 16065, 1, 2520.66, -2955.36, 8, 'tank', 0, 0, 0, 0, 2520.66, -2955.36, 245.634, 1, 8000, 'cast',
 'Lady Blaumeux: tank at her corner'),
(533, 16065, 1, 2520.66, -2955.36, 8, 'melee', 0, 0, 0, 0, 2523.66, -2955.36, 245.634, 3, 8000, 'cast',
 'Lady Blaumeux: melee corner seat'),
(533, 16065, 1, 2520.66, -2955.36, 8, 'melee', 0, 0, 1, 0, 2520.66, -2952.36, 245.634, 3, 8000, 'cast',
 'Lady Blaumeux: melee corner seat'),
(533, 16065, 1, 2520.66, -2955.36, 8, 'ranged', 0, 0, 0, 0, 2517.66, -2955.36, 245.634, 3, 8000, 'cast',
 'Lady Blaumeux: ranged corner seat'),
(533, 16065, 1, 2520.66, -2955.36, 8, 'ranged', 0, 0, 1, 0, 2520.66, -2958.36, 245.634, 3, 8000, 'cast',
 'Lady Blaumeux: ranged corner seat'),
(533, 16065, 1, 2520.66, -2955.36, 8, 'healer', 0, 0, 0, 0, 2517.66, -2952.36, 245.634, 2, 8000, 'cast',
 'Lady Blaumeux: healer corner seat');
