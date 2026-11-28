-- TortoiseBots on ForeverCore: guild-order unspent gold refund ledger.
--
-- Holds unspent guild gold owed by a bot when an order or cancelled stub is
-- replaced before the bot reaches a guild banker, so the refund pass still
-- repays the guild without blocking a new order.
--
-- Idempotent: CREATE TABLE IF NOT EXISTS.

CREATE TABLE IF NOT EXISTS `tortoise_bots_guild_order_refund` (
  `bot_guid` int unsigned NOT NULL,
  `guild_id` int unsigned NOT NULL,
  `gold_owed` int unsigned NOT NULL DEFAULT '0',
  `updated_at` bigint unsigned NOT NULL DEFAULT '0',
  PRIMARY KEY (`bot_guid`, `guild_id`),
  KEY `idx_guild` (`guild_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
