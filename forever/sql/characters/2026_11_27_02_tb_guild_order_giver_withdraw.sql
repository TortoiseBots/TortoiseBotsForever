-- TortoiseBots on ForeverCore: the giver's guild withdraw-gold right at order creation.
--
-- An order draws guild bank gold only when its giver held the guild's
-- withdraw-gold rank right when the order was created; giving orders needs the
-- officer-notes right, which is not the same permission as spending the bank.
--
-- Existing rows take the 0 default: their giver's right was never recorded, so
-- they spend the bot's own gold only.
--
-- Idempotent: the column is added once, asked from information_schema first
-- (MySQL has no ADD COLUMN IF NOT EXISTS).

SET @tb_have_giver_withdraw := (SELECT COUNT(*) FROM information_schema.COLUMNS
  WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'tortoise_bots_guild_order'
    AND COLUMN_NAME = 'giver_can_withdraw');

SET @s := IF(@tb_have_giver_withdraw = 0,
  'ALTER TABLE `tortoise_bots_guild_order` ADD COLUMN `giver_can_withdraw` tinyint unsigned NOT NULL DEFAULT ''0'' AFTER `given`',
  'DO 0');
PREPARE stmt FROM @s;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;
