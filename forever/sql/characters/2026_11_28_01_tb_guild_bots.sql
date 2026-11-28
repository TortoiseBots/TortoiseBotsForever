-- Guild bots on ForeverCore: one row per pool bot that accepted a real player's guild invite.
--
-- `owner_player_guid` / `owner_account_id` are the character that sent the invite and its game account, `guild_id` the guild the
-- bot joined. The row goes when the bot leaves that guild or the guild disbands. The table name and shape are the Turtle
-- build's, so the dashboard reads the same table on both cores. The module runs this same CREATE TABLE IF NOT EXISTS itself
-- once (forever/src/host/claim/TbClaimLifecycle.cpp), so a server that does not apply this file still works.
--
-- Idempotent: CREATE TABLE IF NOT EXISTS, no ALTER, no row is touched.

CREATE TABLE IF NOT EXISTS `tortoise_bots_claimed` (
  `bot_guid` int unsigned NOT NULL,
  `owner_account_id` int unsigned NOT NULL DEFAULT 0,
  `owner_player_guid` int unsigned NOT NULL DEFAULT 0,
  `guild_id` int unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`bot_guid`),
  KEY `guild_id` (`guild_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
