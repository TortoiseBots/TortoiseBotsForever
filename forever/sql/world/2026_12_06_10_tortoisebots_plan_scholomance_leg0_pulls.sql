-- scholomance leg 0: groups 4-7 are one pull.
--
-- Their four spawns stand 2.35-8.44 yd apart in one room (map 289 spawns 20049004, 20049011,
-- 20048849, 20049005), and the four pull rows all used the same approach stand at 224.2 48.1 with
-- radius 5. Pulling group 4 woke groups 5-7, so the party re-pulled packs it was already fighting
-- and wiped at step 12. No stand is 15 yd clear of the neighbouring pack while still pulling its
-- own: the room is pulled as one row at the spawns' centroid, with the plan's own cc_priority
-- (10470) and kill_first (10471) on the extras. The approach move at seq 9 stays.
--
-- The row also carries the stand-pull flag (8192, param 0 = the run leader's default patrol clearance): the tank
-- pulls from the seq 9 approach stand (224.2 48.1) once one of the room's units is in its shot, and never walks
-- in. Without it the run leader's `pullback` walked the tank to 8.6 yd of the centroid whenever
-- AiPlayerbot.DungeonRunAutoCc was 0 (the conf.dist default) and woke the units 18-25 yd north too (groups 8 and 9,
-- rows 18 and 20: 8 joiners, wipe, scholo-897e); with AutoCc 1 the opening polymorph from the stand drew only
-- the linked four (scholo-897d). The flag makes the opening the same whatever the key says.
--
-- Idempotent: keyed by (plan, leg, seq); the merged step's unit rows are rewritten.
-- Amended in place while PR #910 is unmerged (re-applying it is safe); once merged, add a newer migration instead.

START TRANSACTION;
DELETE FROM `ai_dungeon_step_unit` WHERE `plan` = 'scholomance' AND `leg` = 0 AND `seq` BETWEEN 10 AND 16;
UPDATE `ai_dungeon_step` SET `x` = 240.669, `y` = 49.871, `z` = 115.791, `radius` = 6.000,
`entries` = '10471,10470,10499', `param` = 0, `flags` = 8192,
`comment` = 'pull group 4'
WHERE `plan` = 'scholomance' AND `leg` = 0 AND `seq` = 10 AND `kind` = 'pull';
DELETE FROM `ai_dungeon_step` WHERE `plan` = 'scholomance' AND `leg` = 0 AND `seq` BETWEEN 11 AND 16;
INSERT INTO `ai_dungeon_step_unit` (`plan`, `leg`, `seq`, `idx`, `entry`, `x`, `y`, `z`, `role`, `comment`) VALUES
('scholomance', 0, 10, 0, 10471, 240.778, 45.354, 115.791, 'pack', ''),
('scholomance', 0, 10, 1, 10499, 241.602, 48.399, 115.791, 'pack', ''),
('scholomance', 0, 10, 2, 10470, 241.015, 52.071, 115.791, 'pack', ''),
('scholomance', 0, 10, 3, 10471, 239.281, 53.659, 115.791, 'pack', '');
COMMIT;
