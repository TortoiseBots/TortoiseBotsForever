-- The resist-gear hold names the boss it was armed for (TBF #20): `boss_entry` is the listed creature entry whose
-- resistance school the set went on for, so the release asks about that boss and its school instead of any listed boss
-- on the raid map. The module's own CREATE already writes the column; this file upgrades a table made by
-- forever/sql/characters/2026_11_24_11_tb_resist_hold.sql.
--
-- Idempotent, and independent of the state migration: the ALTER runs only when the table exists without the column, it
-- adds nothing but this column, and a second run finds the column and does nothing.

SET @tb_resist_table := (SELECT COUNT(*) > 0 FROM information_schema.TABLES
  WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'tortoise_bots_resist_hold');
SET @tb_resist_boss := (SELECT COUNT(*) = 0 FROM information_schema.COLUMNS
  WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'tortoise_bots_resist_hold' AND COLUMN_NAME = 'boss_entry');

SET @s := IF(@tb_resist_table AND @tb_resist_boss,
  'ALTER TABLE `tortoise_bots_resist_hold` ADD COLUMN `boss_entry` int unsigned NOT NULL DEFAULT 0 AFTER `school`',
  'DO 0');
PREPARE stmt FROM @s;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;
