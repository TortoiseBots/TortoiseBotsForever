-- The item instances a dungeon run gave to its bots (item-leg skip, spec D7): the crash ledger for
-- AiPlayerbot.DungeonRunGiveItems. One row per given item instance: `item_guid` is the exact item the run created
-- (written before the bot holds it; a failed write refuses the give), `guid` the bot and `item` the entry. The take-back
-- at done, stop, a bot leaving or a real player joining destroys exactly that instance (never the bot's own copy) and
-- deletes the row; a server crash or restart mid-run leaves the row, and the bot's login cleanup destroys the instance
-- and deletes the row.

CREATE TABLE IF NOT EXISTS `ai_run_given_item` (
  `item_guid` int unsigned NOT NULL,
  `guid` int unsigned NOT NULL,
  `item` int unsigned NOT NULL,
  PRIMARY KEY (`item_guid`),
  KEY `idx_guid` (`guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8;
