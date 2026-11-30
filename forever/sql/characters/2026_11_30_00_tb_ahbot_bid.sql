-- TortoiseBots on ForeverCore: the auction-house buyer's journal also carries bids (TBF #622).
--
-- The journal already records every buyout the offline buyer starts. A bid is journaled the same way: one row
-- written before the auction row changes, so a lost connection or a restart can read back whether the bid landed
-- and pay the outbid bidder once. `kind` says which settlement the row is: 0 = a buyout, 1 = a bid. Existing rows
-- are buyouts, so the default is 0.
--
-- The module runs this same CREATE TABLE IF NOT EXISTS / ALTER itself when the buyer first needs the journal, and
-- works on a table created by 2026_11_27_00_tb_ahbot_buyout.sql by adding the column here. A server whose
-- characters-database user may neither create nor alter tables needs this file applied (copy the folder to
-- <SourceDirectory>/sql/tortoisebots/characters/ with the `updates_include` row
-- ('$/sql/tortoisebots/characters', 'RELEASED'), see forever/sql/README.md); without it the buyer takes no listing.
--
-- Idempotent: CREATE TABLE IF NOT EXISTS, and the column is added once, asked from information_schema first
-- (MySQL has no ADD COLUMN IF NOT EXISTS). No row is touched.

CREATE TABLE IF NOT EXISTS `tortoise_bots_ahbot_buyout` (
  `auction_id` bigint unsigned NOT NULL,
  `house_id` int unsigned NOT NULL,
  `seller_guid` bigint unsigned NOT NULL,
  `buyer_guid` bigint unsigned NOT NULL,
  `kind` tinyint unsigned NOT NULL DEFAULT 0,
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

SET @tb_have_buyout_kind := (SELECT COUNT(*) FROM information_schema.COLUMNS
  WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'tortoise_bots_ahbot_buyout'
    AND COLUMN_NAME = 'kind');

SET @s := IF(@tb_have_buyout_kind = 0,
  'ALTER TABLE `tortoise_bots_ahbot_buyout` ADD COLUMN `kind` tinyint unsigned NOT NULL DEFAULT 0 AFTER `buyer_guid`',
  'DO 0');
PREPARE stmt FROM @s;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;
