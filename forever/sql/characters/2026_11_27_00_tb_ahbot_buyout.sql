-- TortoiseBots on ForeverCore: the auction-house buyer's buyout journal (TBF #358).
--
-- One row per listing the offline buyer started to buy out, written before the settlement transaction. A lost
-- connection can make the pinned core retry one statement on a new autocommit connection, which commits the rest of
-- a transaction one statement at a time: the auction delete (the transaction's last statement) can therefore land
-- while the seller's sold mail and the outbid bidder's refund roll back. The row is what lets the next tick, or the
-- next server start, see that from the characters database and send the missing mail again. It also carries the
-- item guids, so the bought items can be removed when the in-memory settlement is gone.
--
-- The module runs this same CREATE TABLE IF NOT EXISTS itself when the buyer first needs the journal. A server
-- whose characters-database user may not create tables needs this file applied (copy the folder to
-- <SourceDirectory>/sql/tortoisebots/characters/ with the `updates_include` row
-- ('$/sql/tortoisebots/characters', 'RELEASED'), see forever/sql/README.md); without it the buyer takes no listing.
--
-- Idempotent: CREATE TABLE IF NOT EXISTS, no ALTER, no row is touched.

CREATE TABLE IF NOT EXISTS `tortoise_bots_ahbot_buyout` (
  `auction_id` bigint unsigned NOT NULL,
  `house_id` int unsigned NOT NULL,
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
