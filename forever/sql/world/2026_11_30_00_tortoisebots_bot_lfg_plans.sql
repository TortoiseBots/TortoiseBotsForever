-- The plans bot LFG crews may form from (TBF #550, host/TbHostBotLfg.cpp). A row means the plan has a full bot-only
-- clear and the band a real player must be in to join the crew.
--
-- min_level/max_level are the LFT bands of TortoiseBots' LftDungeonRangePolicy.h for the same dungeon; teams is
-- 1 Alliance, 2 Horde, 3 both. The plans are the ones this world ships in ai_dungeon_plan; scarlet_graveyard is left out
-- because its newest run paused on the event-only Scorn.
--
-- Its own table, so a plan re-export (DELETE and INSERT of the ai_dungeon_plan row) never clears it. Read at startup and
-- on `.reload config`; idempotent. Never edit this file once applied; add a newer migration.

CREATE TABLE IF NOT EXISTS `ai_bot_lfg_plan` (
  `plan` varchar(32) NOT NULL,
  `min_level` tinyint unsigned NOT NULL DEFAULT 10,
  `max_level` tinyint unsigned NOT NULL DEFAULT 60,
  `teams` tinyint unsigned NOT NULL DEFAULT 3,
  `comment` varchar(255) NOT NULL DEFAULT '',
  PRIMARY KEY (`plan`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb3;

REPLACE INTO `ai_bot_lfg_plan` (`plan`, `min_level`, `max_level`, `teams`, `comment`) VALUES
('blackfathom_deeps', 22, 31, 3, 'full clear'),
('blackrock_depths', 54, 60, 3, 'full clear'),
('deadmines', 16, 24, 3, 'full clear'),
('dire_maul_east', 55, 60, 3, 'full clear'),
('dire_maul_north', 57, 60, 3, 'full clear'),
('gnomeregan', 28, 37, 3, 'full clear'),
('lower_blackrock_spire', 55, 60, 3, 'full clear'),
('maraudon_orange', 43, 51, 3, 'full clear'),
('maraudon_purple', 45, 52, 3, 'full clear'),
('ragefire_chasm', 13, 19, 2, 'full clear; Horde only (Orgrimmar)'),
('razorfen_downs', 35, 44, 3, 'full clear'),
('razorfen_kraul', 29, 36, 3, 'full clear'),
('scarlet_armory', 34, 42, 3, 'full clear'),
('scarlet_library', 32, 40, 3, 'full clear'),
('scholomance', 58, 60, 3, 'full clear'),
('shadowfang_keep', 20, 28, 3, 'full clear'),
('stormwind_stockade', 23, 32, 1, 'full clear; Alliance only (Stormwind)'),
('stratholme_live', 58, 60, 3, 'full clear'),
('wailing_caverns', 16, 25, 3, 'full clear');
