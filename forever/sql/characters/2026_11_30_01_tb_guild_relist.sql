-- Guild relist ledger: one row per auction-house surplus a guild order posted.
--
-- An order that buys more than it needs splits the surplus and posts it back
-- at the auction house; the sale gold or the returned stack arrives by mail
-- later, often after the order is gone. The row keeps that guild-funded value
-- attached to the guild until the bank gets it.
--
-- `seq` numbers the rows of one bot. `state` is 0 posted, 1 claimed (a mail is
-- being taken and `claim_mail` names it) and 2 received (the value is in the
-- bot's hands, `held_gold`/`held_count` wait for the bank trip). `bid` is 0
-- for a commodity posting; `buyout` is the whole stack's buyout; `deposit` is
-- what the auction house charged for the posting.
--
-- Idempotent: CREATE TABLE IF NOT EXISTS.

CREATE TABLE IF NOT EXISTS `tortoise_bots_guild_relist` (
  `bot_guid` int unsigned NOT NULL,
  `seq` int unsigned NOT NULL,
  `guild_id` int unsigned NOT NULL,
  `item_id` int unsigned NOT NULL,
  `count` int unsigned NOT NULL,
  `unit_price` int unsigned NOT NULL,
  `bid` int unsigned NOT NULL DEFAULT '0',
  `buyout` int unsigned NOT NULL DEFAULT '0',
  `deposit` int unsigned NOT NULL DEFAULT '0',
  `posted_at` int unsigned NOT NULL,
  `expires_at` int unsigned NOT NULL DEFAULT '0',
  `state` tinyint unsigned NOT NULL DEFAULT '0',
  `claim_mail` int unsigned NOT NULL DEFAULT '0',
  `held_gold` int unsigned NOT NULL DEFAULT '0',
  `held_count` int unsigned NOT NULL DEFAULT '0',
  PRIMARY KEY (`bot_guid`, `seq`),
  KEY `guild_id` (`guild_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
