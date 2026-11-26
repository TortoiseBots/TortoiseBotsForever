-- Pool lineages on ForeverCore (TBF #299): the lineage intent of a pool character claim.
--
-- `tb_pool_character` is written before the core's character creation. When the claim is a lineage alt, the columns name the
-- level 60 that rolled it and the founder of its line, so a crash between the confirmed character and its
-- `tortoise_bots_lineage` row is finished by the reconciliation at the next start. 0 = an ordinary pool character.
--
-- Existing rows take the 0 default: an ordinary pool character. The module's own CREATE TABLE IF NOT EXISTS carries the
-- columns too, so a fresh database needs no migration.
--
-- Idempotent: the columns are added once, asked from information_schema first (MySQL has no ADD COLUMN IF NOT EXISTS).

SET @tb_have_parent := (SELECT COUNT(*) FROM information_schema.COLUMNS
  WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'tb_pool_character' AND COLUMN_NAME = 'lineage_parent');

SET @s := IF(@tb_have_parent = 0,
  'ALTER TABLE `tb_pool_character`
     ADD COLUMN `lineage_parent` int unsigned NOT NULL DEFAULT ''0'' AFTER `last_logout`,
     ADD COLUMN `lineage_founder` int unsigned NOT NULL DEFAULT ''0'' AFTER `lineage_parent`',
  'DO 0');
PREPARE stmt FROM @s;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;

-- A rerun that stopped between the two columns (only possible by hand): add the missing one.
SET @tb_have_founder := (SELECT COUNT(*) FROM information_schema.COLUMNS
  WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'tb_pool_character' AND COLUMN_NAME = 'lineage_founder');
SET @s := IF(@tb_have_founder = 0,
  'ALTER TABLE `tb_pool_character` ADD COLUMN `lineage_founder` int unsigned NOT NULL DEFAULT ''0'' AFTER `lineage_parent`',
  'DO 0');
PREPARE stmt FROM @s;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;
