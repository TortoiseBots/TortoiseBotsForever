-- Plain contact and caster stands at the scripted arrivals of the two summoned bosses.
-- Contact seats use the arrival itself; caster seats use nearby creature spawn coordinates.
-- The tight anchor releases the stands when the boss leaves the arrival area.
-- Source coordinates and live-validation limits: forever/docs/event-boss-stands.md.
START TRANSACTION;
DELETE FROM `ai_boss_stand` WHERE `map` = 329 AND `boss_entry` IN (10808, 10439);
INSERT INTO `ai_boss_stand`
(`map`, `boss_entry`, `anchor`, `anchor_x`, `anchor_y`, `anchor_r`, `role`, `side`, `seq`, `x`, `y`, `z`, `slots`, `comment`) VALUES
(329, 10808, 1, 3614.7, -3187.64, 3, 'tank', 0, 0, 3614.7, -3187.64, 131.406, 1, 'Timmy: tank seat at scripted arrival'),
(329, 10808, 1, 3614.7, -3187.64, 3, 'melee', 0, 0, 3614.7, -3187.64, 131.406, 1, 'Timmy: melee seat at scripted arrival'),
(329, 10808, 1, 3614.7, -3187.64, 3, 'ranged', 0, 0, 3613.03, -3176.76, 132.106, 1, 'Timmy: ranged seat at nearby creature spawn'),
(329, 10808, 1, 3614.7, -3187.64, 3, 'healer', 0, 0, 3613.03, -3176.76, 132.106, 1, 'Timmy: healer seat at nearby creature spawn'),
(329, 10439, 1, 4033.009, -3404.3293, 3, 'tank', 0, 0, 4033.009, -3404.3293, 115.3554, 1, 'Ramstein: tank seat at scripted arrival'),
(329, 10439, 1, 4033.009, -3404.3293, 3, 'melee', 0, 0, 4033.009, -3404.3293, 115.3554, 1, 'Ramstein: melee seat at scripted arrival'),
(329, 10439, 1, 4033.009, -3404.3293, 3, 'ranged', 0, 0, 4012.37, -3401.48, 116.073, 1, 'Ramstein: ranged seat at nearby creature spawn'),
(329, 10439, 1, 4033.009, -3404.3293, 3, 'healer', 0, 0, 4012.37, -3401.48, 116.073, 1, 'Ramstein: healer seat at nearby creature spawn');
COMMIT;
