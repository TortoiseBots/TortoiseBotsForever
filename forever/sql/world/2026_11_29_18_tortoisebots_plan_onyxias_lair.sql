-- onyxias_lair (map 249): the Turtle-route export 20261111090100_world.sql re-derived for
-- ForeverCore by forever/tools/plan_rows_forever.py --from-steps: every unit row stands on a spawn of
-- this world (forever/data/plans/spawns-map249.tsv), the boss steps are the bosses this world has, and
-- the Turtle-only entries and legs are out. Not live-checked: treat it as a draft.
-- Tables: ai_dungeon_plan, ai_dungeon_leg, ai_dungeon_step, ai_dungeon_step_unit, ai_dungeon_boss.
-- Idempotent: one transaction per plan deletes the plan's own rows child first, then inserts them;
-- the boss table is shared by every plan on the map, so the export never deletes from it.

-- onyxias_lair: map 249, 2 legs, 35 steps, 5 pull groups, 6 unit rows
START TRANSACTION;
DELETE FROM `ai_dungeon_step_unit` WHERE `plan` = 'onyxias_lair';
DELETE FROM `ai_dungeon_step` WHERE `plan` = 'onyxias_lair';
DELETE FROM `ai_dungeon_leg` WHERE `plan` = 'onyxias_lair';
DELETE FROM `ai_dungeon_plan` WHERE `plan` = 'onyxias_lair';
INSERT INTO `ai_dungeon_plan` (`plan`, `map`, `cc_priority`, `cc_always`, `kill_first`, `source`, `comment`) VALUES
('onyxias_lair', 249, '', '', '12129', 'turtle-agent 143052b9 dungeons/onyxias_lair.json', 'plan v1, draft (re-derived for ForeverCore from the Turtle route)');
INSERT INTO `ai_dungeon_leg` (`plan`, `leg`, `name`, `comment`) VALUES
('onyxias_lair', 0, 'tunnel', 'leave (not read by the run leader yet): 12129 at -128.7 -41: the north-passage patrol Warder (guid 2593525): its line y~-34 runs 72 yd from the route (path 155 yd); 49016 at -90.2 -30.8: the north-passage Inciters (2593508, 2593511); 49017 at -230.1 -157.'),
('onyxias_lair', 1, 'onyxia', '');
INSERT INTO `ai_dungeon_step` (`plan`, `leg`, `seq`, `kind`, `entry`, `x`, `y`, `z`, `radius`, `item`, `param`, `flags`, `timeout_s`, `entries`, `comment`) VALUES
('onyxias_lair', 0, 0, 'move', 0, 30.890, -54.080, -4.650, 0, 0, 0, 0, 0, '', 'to'),
('onyxias_lair', 0, 1, 'move', 0, 30.900, -68, -5.800, 0, 0, 0, 0, 0, '', 'pull group 0 approach'),
('onyxias_lair', 0, 2, 'pull', 0, 49.820, -114.610, -24.310, 28.000, 0, 0, 0, 0, '12129', 'pull group 0'),
('onyxias_lair', 0, 3, 'move', 0, 48.800, -101.067, -23.947, 0, 0, 0, 0, 0, '', 'path'),
('onyxias_lair', 0, 4, 'move', 0, 48.000, -94.667, -24.347, 0, 0, 0, 0, 0, '', 'path'),
('onyxias_lair', 0, 5, 'move', 0, 47.200, -92.267, -25.047, 0, 0, 0, 0, 0, '', 'path'),
('onyxias_lair', 0, 6, 'move', 0, 46.400, -90.667, -25.447, 0, 0, 0, 0, 0, '', 'path'),
('onyxias_lair', 0, 7, 'move', 0, 42.667, -85.333, -25.947, 0, 0, 0, 0, 0, '', 'path'),
('onyxias_lair', 0, 8, 'move', 0, 41.333, -82.667, -25.847, 0, 0, 0, 0, 0, '', 'path'),
('onyxias_lair', 0, 9, 'move', 0, 40.000, -82.133, -25.547, 0, 0, 0, 0, 0, '', 'path'),
('onyxias_lair', 0, 10, 'move', 0, 38.400, -81.600, -25.747, 0, 0, 0, 0, 0, '', 'path'),
('onyxias_lair', 0, 11, 'move', 0, 28.533, -78.400, -28.547, 0, 0, 0, 0, 0, '', 'path'),
('onyxias_lair', 0, 12, 'move', 0, 18.933, -77.867, -25.947, 0, 0, 0, 0, 0, '', 'path'),
('onyxias_lair', 0, 13, 'move', 0, 14.667, -78.133, -25.247, 0, 0, 0, 0, 0, '', 'path'),
('onyxias_lair', 0, 14, 'move', 0, 4.000, -81.600, -24.947, 0, 0, 0, 0, 0, '', 'path'),
('onyxias_lair', 0, 15, 'move', 0, -18.133, -92.267, -30.247, 0, 0, 0, 0, 0, '', 'path'),
('onyxias_lair', 0, 16, 'move', 0, -33.050, -95.140, -36.060, 0, 0, 0, 0, 0, '', 'pull group 1 approach'),
('onyxias_lair', 0, 17, 'pull', 0, -52.970, -96.880, -38.640, 2.100, 0, 0, 0, 0, '12129', 'pull group 1'),
('onyxias_lair', 0, 18, 'move', 0, -82.400, -106.130, -35.250, 0, 0, 0, 0, 0, '', 'pull group 2 approach'),
('onyxias_lair', 0, 19, 'move', 0, -92, -112, -37.950, 0, 0, 0, 0, 0, '', 'pull group 2 approach'),
('onyxias_lair', 0, 20, 'pull', 0, -123, -130.190, -50.370, 20.000, 0, 0, 8192, 0, '12129', 'pull group 2; stand pull'),
('onyxias_lair', 0, 21, 'move', 0, -104.533, -122.133, -45.047, 0, 0, 0, 0, 0, '', 'path'),
('onyxias_lair', 0, 22, 'move', 0, -142.616, -153.210, -54.209, 0, 0, 0, 0, 0, '', 'path'),
('onyxias_lair', 0, 23, 'move', 0, -161.067, -168.267, -58.647, 0, 0, 0, 0, 0, '', 'path'),
('onyxias_lair', 0, 24, 'move', 0, -161.333, -168.533, -59.147, 0, 0, 0, 0, 0, '', 'path'),
('onyxias_lair', 0, 25, 'move', 0, -161.867, -170.667, -60.447, 0, 0, 0, 0, 0, '', 'path'),
('onyxias_lair', 0, 26, 'move', 0, -163.150, -176.310, -63.210, 0, 0, 0, 0, 0, '', 'pull group 3 approach'),
('onyxias_lair', 0, 27, 'pull', 0, -166.620, -196, -66.260, 4.200, 0, 0, 0, 0, '12129', 'pull group 3'),
('onyxias_lair', 0, 28, 'move', 0, -163.150, -176.310, -63.210, 0, 0, 0, 0, 0, '', 'pull group 4 approach'),
('onyxias_lair', 0, 29, 'move', 0, -170.900, -192.500, -66, 0, 0, 0, 0, 0, '', 'pull group 4 approach'),
('onyxias_lair', 0, 30, 'pull', 0, -198.670, -209.110, -68.800, 10.000, 0, 0, 8192, 0, '12129', 'pull group 4; stand pull'),
('onyxias_lair', 1, 0, 'move', 0, -149.460, -210.480, -66.700, 0, 0, 0, 0, 0, '', 'to'),
('onyxias_lair', 1, 1, 'move', 0, -114.730, -210.940, -72.400, 0, 0, 0, 0, 0, '', 'boss approach'),
('onyxias_lair', 1, 2, 'move', 0, -80, -211.400, -83, 0, 0, 0, 0, 0, '', 'boss approach'),
('onyxias_lair', 1, 3, 'boss', 10184, -4.869, -217.171, -86.710, 0, 0, 0, 0, 0, '', 'boss');
INSERT INTO `ai_dungeon_step_unit` (`plan`, `leg`, `seq`, `idx`, `entry`, `x`, `y`, `z`, `role`, `comment`) VALUES
('onyxias_lair', 0, 2, 0, 12129, 49.821, -114.607, -24.311, 'patrol', ''),
('onyxias_lair', 0, 17, 0, 12129, -49.930, -98.071, -38.596, 'patrol', ''),
('onyxias_lair', 0, 20, 0, 12129, -131.203, -137.470, -52.515, 'patrol', ''),
('onyxias_lair', 0, 27, 0, 12129, -170.273, -195.673, -66.443, 'patrol', ''),
('onyxias_lair', 0, 30, 0, 12129, -199.097, -209.826, -68.911, 'pack', ''),
('onyxias_lair', 1, 3, 0, 10184, -4.869, -217.171, -86.710, 'boss', '');
INSERT INTO `ai_dungeon_boss` (`map`, `entry`, `name`) VALUES
(249, 10184, '')
ON DUPLICATE KEY UPDATE `name` = IF(VALUES(`name`) <> '', VALUES(`name`), `name`);
COMMIT;
