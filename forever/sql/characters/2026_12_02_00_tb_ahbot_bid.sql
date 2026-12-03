-- TortoiseBots on ForeverCore: the auction-house buyer's bid settlements (TBF #622).
--
-- The buyer's journal (`tortoise_bots_ahbot_buyout`, created by 2026_11_27_00_tb_ahbot_buyout.sql) holds one row
-- per settlement. Bid settlements share it, so a lost connection or a restart can finish a bid from the database the
-- same way a buyout is finished. This file adds the `kind` column (0 = buyout, 1 = bid); rows written before it
-- existed are buyouts, which is what the default makes them.
--
-- The module adds the column itself (asked from information_schema first) when the buyer first needs the journal,
-- so a server whose updater did not apply this file still works when its database user may alter tables. Copy the
-- folder to <SourceDirectory>/sql/tortoisebots/characters/ with the `updates_include` row
-- ('$/sql/tortoisebots/characters', 'RELEASED'), see forever/sql/README.md.
--
-- Idempotent: the ALTER runs only when the column is missing, and the CREATE covers a database that has no journal
-- at all (the same text as the module's own statement).

CREATE TABLE IF NOT EXISTS `tortoise_bots_ahbot_buyout` (
  `auction_id` bigint unsigned NOT NULL,
  `house_id` int unsigned NOT NULL,
  `kind` tinyint unsigned NOT NULL DEFAULT 0,
  `seller_guid` bigint unsigned NOT NULL,
  `buyer_guid` bigint unsigned NOT NULL,
  `bidder_guid` bigint unsigned NOT NULL DEFAULT 0,
  `refund` bigint unsigned NOT NULL DEFAULT 0,
  `total` bigint unsigned NOT NULL,
  `buyout_price` bigint unsigned NOT NULL,
  `deposit` bigint unsigned NOT NULL,
  `item_entry` int unsigned NOT NULL,
  `item_count` int unsigned NOT NULL,
  `pet_species` int unsigned NOT NULL DEFAULT 0,
  `item_context` tinyint unsigned NOT NULL DEFAULT 0,
  `bonus_ids` varchar(255) NOT NULL DEFAULT '',
  `item_guids` text NOT NULL,
  `created_at` timestamp NOT NULL DEFAULT CURRENT_TIMESTAMP,
  PRIMARY KEY (`auction_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

SET @tb_ahbot_bid_col := (SELECT COUNT(*) = 0 FROM information_schema.COLUMNS
  WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'tortoise_bots_ahbot_buyout' AND COLUMN_NAME = 'kind');
SET @tb_ahbot_bid_sql := IF(@tb_ahbot_bid_col,
  'ALTER TABLE `tortoise_bots_ahbot_buyout` ADD COLUMN `kind` tinyint unsigned NOT NULL DEFAULT 0 AFTER `auction_id`',
  'SELECT 1');
PREPARE tb_ahbot_bid_stmt FROM @tb_ahbot_bid_sql;
EXECUTE tb_ahbot_bid_stmt;
DEALLOCATE PREPARE tb_ahbot_bid_stmt;
