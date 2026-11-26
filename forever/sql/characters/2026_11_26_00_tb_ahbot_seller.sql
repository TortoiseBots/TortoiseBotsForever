-- TortoiseBots on ForeverCore: the auction-house seller registry (TBF #304).
--
-- One row per seller character: the character, the dedicated seller account it lives on and its faction. The
-- characters never log in; they exist so a listing shows a seller name and the core has a mailbox to deliver
-- a sale to. `guid` matches characters.guid (bigint on this core); `faction` is the character's own faction
-- (`alliance`/`horde`), and the neutral house takes either.
--
-- The module runs this same CREATE TABLE IF NOT EXISTS itself, once, when the seller first looks for its
-- characters. A server whose characters-database user may not create tables needs this file applied (copy the
-- folder to <SourceDirectory>/sql/tortoisebots/characters/ with the `updates_include` row
-- ('$/sql/tortoisebots/characters', 'RELEASED'), see forever/sql/README.md) for the registry rows; without it
-- the seller still works from the characters on its account, but the dashboard cannot list the sellers.
--
-- Idempotent: CREATE TABLE IF NOT EXISTS, no ALTER, no row is touched.

CREATE TABLE IF NOT EXISTS `tortoise_bots_ahbot_seller` (
  `guid` bigint unsigned NOT NULL,
  `account_id` int unsigned NOT NULL,
  `faction` enum('alliance','horde') NOT NULL,
  `created_at` timestamp NOT NULL DEFAULT CURRENT_TIMESTAMP,
  PRIMARY KEY (`guid`),
  KEY `idx_tortoise_bots_ahbot_seller_account` (`account_id`),
  KEY `idx_tortoise_bots_ahbot_seller_faction` (`faction`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
