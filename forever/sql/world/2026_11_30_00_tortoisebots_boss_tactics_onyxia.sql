-- Onyxia's Lair (map 249) boss rows for the shared raid rule layer (issue #536).
--
-- Onyxia is ForeverCore's 10184: `creature_template.ScriptName = classic_boss_onyxia` (the script the test realm's
-- world DB names) and her spawn is (-4.8689, -217.171, -86.7104). The Onyxian Whelp is 11262, the Onyxia Egg game
-- object 176511 and the Hover aura 17131. The air-phase movement itself is the module's Onyxia fight rows
-- (`forever/src/slice/SliceOnyxia.cpp`): the safe pockets are relative to the breath lane, which the core chooses at
-- cast time, so no static `ai_boss_stand` seat can express them and this raid ships no stand rows.
--
-- The two rows below are the parts of the encounter the shared kinds carry:
--   * spread: the ranged raid keeps 9 yd apart (Onyxia's Fireball 18392 splashes 8 yd); behind
--     AiPlayerbot.DungeonRunBossSpread.
--   * ranged_only: while she hovers about 20 yd above the floor (phase 2), a melee bot cannot reach her and leaves her
--     to the ranged damage dealers; the row holds from 10 yd up. Behind AiPlayerbot.DungeonRunRangedOnly.
-- Neither kind reads spell_id, so no spell that ForeverCore does not cast is named here.
--
-- Idempotent: the two rows are deleted, then inserted. The tables come from
-- 2026_11_20_00_tortoisebots_plans.sql (ai_boss_tactic) and 2026_11_21_30_tortoisebots_boss_tactics_rfc.sql
-- (ai_boss_stand). Never edit this file once applied; add a newer migration.

DELETE FROM `ai_boss_tactic` WHERE `map` = 249 AND `boss_entry` = 10184 AND `kind` IN ('spread', 'ranged_only');

INSERT INTO `ai_boss_tactic`
(`map`, `boss_entry`, `kind`, `target_entry`, `spell_id`, `priority`, `param`, `comment`) VALUES
(249, 10184, 'spread', 0, 0, 0, 9, 'Onyxia: ranged keep 9 yd apart, Fireball 18392 splashes 8 yd'),
(249, 10184, 'ranged_only', 0, 0, 0, 10, 'Onyxia: while she hovers, melee leaves her to the ranged (phase 2)');
