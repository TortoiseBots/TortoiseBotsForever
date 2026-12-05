-- Corrective migration for the pre-review Naxxramas stand rows.
--
-- The old Sapphiron hide seats were windowed on Life Drain 28542, which the pinned core casts in the
-- ground phase (src/server/scripts/Custom/Classic/instances/naxxramas/classic_boss_sapphiron.cpp:
-- 56-60, 187-192). The air-phase warning is Frost Breath 28524/30101 (same file: 56-57, 203-208),
-- and cover has to be behind an actual iceblocked player (GO 181247, same file: 78), so fixed room
-- seats cannot be correct. The reviewed source already drops these seats; this migration removes the
-- three rows from an already-updated live database.
--
-- Exact keys only: no whole-map and no boss-wide delete.

DELETE FROM `ai_boss_stand` WHERE `map` = 533 AND `boss_entry` = 15989 AND `anchor` = 1
    AND `role` = 'ranged' AND `window_spell` = 28542 AND `side` = 0 AND `seq` = 0;
DELETE FROM `ai_boss_stand` WHERE `map` = 533 AND `boss_entry` = 15989 AND `anchor` = 1
    AND `role` = 'healer' AND `window_spell` = 28542 AND `side` = 1 AND `seq` = 0;
DELETE FROM `ai_boss_stand` WHERE `map` = 533 AND `boss_entry` = 15989 AND `anchor` = 1
    AND `role` = 'melee' AND `window_spell` = 28542 AND `side` = 0 AND `seq` = 0;
