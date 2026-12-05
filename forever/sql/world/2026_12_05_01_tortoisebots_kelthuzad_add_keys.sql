-- Kel'Thuzad is untargetable during phase one, so only the engaged adds can activate these rows.
DELETE FROM `ai_boss_tactic` WHERE `map`=533 AND `kind`='kill_first'
 AND `target_entry` IN (16427,16429,16428,16441)
 AND (`boss_entry`=15990 OR `boss_entry`=`target_entry`);
INSERT INTO `ai_boss_tactic`
(`map`, `boss_entry`, `kind`, `target_entry`, `spell_id`, `priority`, `param`, `burn_order`, `hp_min`, `hp_max`,
 `tactic_mode`, `window_s`, `cycle_spell`, `cycle_s`, `spot_x`, `spot_y`, `spot_z`, `healers`, `comment`) VALUES
(533, 16427, 'kill_first', 16427, 0, 1, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Kel''Thuzad: Soldiers of the Frozen Wastes 16427 first'),
(533, 16429, 'kill_first', 16429, 0, 2, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Kel''Thuzad: Soul Weavers 16429 second'),
(533, 16428, 'kill_first', 16428, 0, 3, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Kel''Thuzad: Unstoppable Abominations 16428 third'),
(533, 16441, 'kill_first', 16441, 0, 4, 0, '', 0, 100, '', 7, 0, 0, 0, 0, 0, 0,
 'Kel''Thuzad: Guardians of Icecrown 16441 last');
