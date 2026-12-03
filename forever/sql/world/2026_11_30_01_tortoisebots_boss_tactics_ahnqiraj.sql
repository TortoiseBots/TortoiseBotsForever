-- Ahn'Qiraj Temple (map 531) boss rows for the shared raid-tactics engine (issue #538).
--
-- Creature entries come from the ForeverCore world DB: Fankriss the Unyielding 15510 and Viscidus 15299 are the two
-- encounter bosses here, and the entries their scripts summon are Spawn of Fankriss 15630, Vekniss Hatchling 15962,
-- Glob of Viscidus 15667 and Viscidus Trigger 15922 (src/server/scripts/Custom/Classic/instances/temple_of_ahnqiraj/
-- classic_boss_fankriss.cpp and classic_boss_viscidus.cpp). Ossirian is Ruins of Ahn'Qiraj (map 509) and is not in
-- this file.
--
-- Spell ids: Mortal Wound 25646 is the Fankriss script's SPELL_FANKRISS_MORTAL_WOUND and is present in the client DB2
-- (forever/data/waterys/tactic-spells.csv). The Viscidus rows name no spell: Poison Shock 25993, the self-cast area
-- blast a ranged keep-distance would answer, is absent from the client DB2, so it is not listed here. Toxin 25989 is
-- a ground cloud, and the universal `react` hazard rows answer ground clouds when AiPlayerbot.RaidReactions is on; no
-- boss row can express a dynamic object.
--
-- Seats anchor at the boss's own world.creature spawn. Fankriss' seats sit on the script's pullCentre
-- (-8074.88/1193.64/-92.11, classic_boss_fankriss.cpp) with the melee line behind the boss; Viscidus' seats ring
-- his spawn (-8000.18/928.60/-51.90, the temple_of_ahnqiraj plan's boss step). The globs merge at
-- -7993.956/926.309 (classic_boss_viscidus.cpp), 6.6 yd east of it, inside the melee ring's reach. The z is
-- the floor from the shipped temple_of_ahnqiraj plan steps and the boss spawn; the mover probes the ground, and a
-- seat it cannot reach is given up after three attempts (BossStandPolicy.h StandSeatGivenUp).
--
-- Idempotent: the map's tactic and stand rows are deleted, then inserted. Tables from
-- 2026_11_20_00_tortoisebots_plans.sql and 2026_11_21_30_tortoisebots_boss_tactics_rfc.sql. Never edit this file once
-- applied; add a newer migration.

DELETE FROM `ai_boss_tactic` WHERE `map` = 531;
DELETE FROM `ai_boss_stand` WHERE `map` = 531;

INSERT INTO `ai_boss_tactic`
(`map`, `boss_entry`, `kind`, `target_entry`, `spell_id`, `priority`, `param`, `burn_order`, `hp_min`, `hp_max`,
 `tactic_mode`, `window_s`, `cycle_spell`, `cycle_s`, `spot_x`, `spot_y`, `spot_z`, `healers`, `comment`) VALUES
-- Fankriss: the Spawn worms are the spawn tank's pickup and the raid's focus; the hatchlings from the web follow.
(531, 15510, 'kill_first', 15630, 0, 1, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Fankriss: Spawn of Fankriss 15630 first'),
(531, 15510, 'kill_first', 15962, 0, 2, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Fankriss: Vekniss Hatchling 15962 from the web next'),
-- The spare tank waits on the pull centre for a Spawn and picks it up; it never waits at the tunnel mouths.
(531, 15510, 'tank_post', 15630, 0, 1, 30, '', 0, 100, '', 120, 0, 0, -8074.88, 1193.64, -92.11, 0,
 'Fankriss: off-tank post at the pull centre picks up Spawn of Fankriss 15630'),
-- Five Mortal Wound stacks turn the boss over to the other tank: the classic threshold and the legacy knob's default.
(531, 15510, 'swap_on_aura', 0, 25646, 5, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Fankriss: tanks trade the boss at five Mortal Wound 25646 stacks'),
-- The rear stack: non-tanks stay behind the boss so the Spawn path stays in front of the tank.
(531, 15510, 'behind', 0, 0, 0, 12, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Fankriss: non-tanks stay out of the front 12 yd (rear stack)'),
-- Viscidus: the globs that carry the shatter are the damage dealers' focus, and the ranged raid spaces out for the
-- poison volleys. The toxin cloud is a ground hazard the `react` rows answer, and the boss's dynamic melee reach is
-- not expressible as a row.
(531, 15299, 'kill_first', 15667, 0, 1, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Viscidus: Glob of Viscidus 15667 first while the boss is shattered'),
(531, 15299, 'spread', 0, 0, 0, 10, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Viscidus: ranged keep 10 yd apart for Poison Bolt Volley 25991');

INSERT INTO `ai_boss_stand`
(`map`, `boss_entry`, `anchor`, `anchor_x`, `anchor_y`, `anchor_r`, `role`, `window_spell`, `aura`, `side`, `seq`,
 `x`, `y`, `z`, `dx`, `dy`, `slots`, `hold_ms`, `release_anchor`, `window_signal`, `comment`) VALUES
-- Fankriss: the main tank at the pull centre, the melee line behind the boss, ranged and healers behind them.
(531, 15510, 1, -8074.88, 1193.64, 25, 'tank', 0, 0, 0, 0, -8065.88, 1193.64, -92.11, 0, 0, 1, 8000, 0, 'cast',
 'Fankriss: main tank at the pull centre'),
(531, 15510, 1, -8074.88, 1193.64, 25, 'melee', 0, 0, 0, 0, -8082.88, 1193.64, -92.11, 0, 0, 1, 8000, 0, 'cast',
 'Fankriss: rear melee stack'),
(531, 15510, 1, -8074.88, 1193.64, 25, 'melee', 0, 0, 0, 1, -8082.40, 1190.90, -92.11, 0, 0, 1, 8000, 0, 'cast',
 'Fankriss: rear melee stack'),
(531, 15510, 1, -8074.88, 1193.64, 25, 'melee', 0, 0, 0, 2, -8082.40, 1196.38, -92.11, 0, 0, 1, 8000, 0, 'cast',
 'Fankriss: rear melee stack'),
(531, 15510, 1, -8074.88, 1193.64, 25, 'melee', 0, 0, 0, 3, -8081.01, 1188.50, -92.11, 0, 0, 1, 8000, 0, 'cast',
 'Fankriss: rear melee stack'),
(531, 15510, 1, -8074.88, 1193.64, 25, 'melee', 0, 0, 0, 4, -8081.01, 1198.78, -92.11, 0, 0, 1, 8000, 0, 'cast',
 'Fankriss: rear melee stack'),
(531, 15510, 1, -8074.88, 1193.64, 25, 'melee', 0, 0, 0, 5, -8078.88, 1186.71, -92.11, 0, 0, 1, 8000, 0, 'cast',
 'Fankriss: rear melee stack'),
(531, 15510, 1, -8074.88, 1193.64, 25, 'ranged', 0, 0, 0, 0, -8092.88, 1193.64, -92.11, 0, 0, 1, 8000, 0, 'cast',
 'Fankriss: ranged behind the melee stack'),
(531, 15510, 1, -8074.88, 1193.64, 25, 'ranged', 0, 0, 0, 1, -8090.47, 1184.64, -92.11, 0, 0, 1, 8000, 0, 'cast',
 'Fankriss: ranged behind the melee stack'),
(531, 15510, 1, -8074.88, 1193.64, 25, 'ranged', 0, 0, 0, 2, -8090.47, 1202.64, -92.11, 0, 0, 1, 8000, 0, 'cast',
 'Fankriss: ranged behind the melee stack'),
(531, 15510, 1, -8074.88, 1193.64, 25, 'ranged', 0, 0, 0, 3, -8092.27, 1198.30, -92.11, 0, 0, 1, 8000, 0, 'cast',
 'Fankriss: ranged behind the melee stack'),
(531, 15510, 1, -8074.88, 1193.64, 25, 'healer', 0, 0, 0, 0, -8094.88, 1193.64, -92.11, 0, 0, 1, 8000, 0, 'cast',
 'Fankriss: healer seat behind the ranged'),
(531, 15510, 1, -8074.88, 1193.64, 25, 'healer', 0, 0, 0, 1, -8091.26, 1182.17, -92.11, 0, 0, 1, 8000, 0, 'cast',
 'Fankriss: healer seat behind the ranged'),
(531, 15510, 1, -8074.88, 1193.64, 25, 'healer', 0, 0, 0, 2, -8091.26, 1205.11, -92.11, 0, 0, 1, 8000, 0, 'cast',
 'Fankriss: healer seat behind the ranged'),
-- Viscidus: the main tank at the boss, a melee ring around it for the frozen phase, ranged and healers at distance.
(531, 15299, 1, -8000.18, 928.60, 25, 'tank', 0, 0, 0, 0, -8000.18, 928.60, -51.90, 0, 0, 1, 8000, 0, 'cast',
 'Viscidus: main tank at the boss'),
(531, 15299, 1, -8000.18, 928.60, 25, 'melee', 0, 0, 0, 0, -7992.18, 928.60, -51.90, 0, 0, 1, 8000, 0, 'cast',
 'Viscidus: melee ring at melee reach'),
(531, 15299, 1, -8000.18, 928.60, 25, 'melee', 0, 0, 0, 1, -7996.18, 935.53, -51.50, 0, 0, 1, 8000, 0, 'cast',
 'Viscidus: melee ring at melee reach'),
(531, 15299, 1, -8000.18, 928.60, 25, 'melee', 0, 0, 0, 2, -8004.18, 935.53, -51.50, 0, 0, 1, 8000, 0, 'cast',
 'Viscidus: melee ring at melee reach'),
(531, 15299, 1, -8000.18, 928.60, 25, 'melee', 0, 0, 0, 3, -8008.18, 928.60, -51.90, 0, 0, 1, 8000, 0, 'cast',
 'Viscidus: melee ring at melee reach'),
(531, 15299, 1, -8000.18, 928.60, 25, 'melee', 0, 0, 0, 4, -8004.18, 921.67, -52.00, 0, 0, 1, 8000, 0, 'cast',
 'Viscidus: melee ring at melee reach'),
(531, 15299, 1, -8000.18, 928.60, 25, 'melee', 0, 0, 0, 5, -7996.18, 921.67, -52.00, 0, 0, 1, 8000, 0, 'cast',
 'Viscidus: melee ring at melee reach'),
(531, 15299, 1, -8000.18, 928.60, 25, 'ranged', 0, 0, 0, 0, -7982.18, 928.60, -51.50, 0, 0, 1, 8000, 0, 'cast',
 'Viscidus: ranged 18 yd from the boss'),
(531, 15299, 1, -8000.18, 928.60, 25, 'ranged', 0, 0, 0, 1, -8000.18, 946.60, -49.60, 0, 0, 1, 8000, 0, 'cast',
 'Viscidus: ranged 18 yd from the boss'),
(531, 15299, 1, -8000.18, 928.60, 25, 'ranged', 0, 0, 0, 2, -8018.18, 928.60, -51.50, 0, 0, 1, 8000, 0, 'cast',
 'Viscidus: ranged 18 yd from the boss'),
(531, 15299, 1, -8000.18, 928.60, 25, 'ranged', 0, 0, 0, 3, -8000.18, 910.60, -52.30, 0, 0, 1, 8000, 0, 'cast',
 'Viscidus: ranged 18 yd from the boss'),
(531, 15299, 1, -8000.18, 928.60, 25, 'healer', 0, 0, 0, 0, -7986.04, 942.74, -50.00, 0, 0, 1, 8000, 0, 'cast',
 'Viscidus: healer 20 yd from the boss'),
(531, 15299, 1, -8000.18, 928.60, 25, 'healer', 0, 0, 0, 1, -8014.32, 942.74, -49.80, 0, 0, 1, 8000, 0, 'cast',
 'Viscidus: healer 20 yd from the boss'),
(531, 15299, 1, -8000.18, 928.60, 25, 'healer', 0, 0, 0, 2, -8014.32, 914.46, -52.40, 0, 0, 1, 8000, 0, 'cast',
 'Viscidus: healer 20 yd from the boss');
