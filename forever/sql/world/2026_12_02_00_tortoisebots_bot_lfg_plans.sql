-- The plans the server-formed bot LFG crews may use. A row means the plan has a full bot-only clear and the band a
-- real player must be in to join the crew.
--
-- min_level/max_level are the level bands the Classic Group Finder shows for the dungeon (forever/src/host/
-- TbGroupFinderPure.h); a plan with several wings uses its own wing. teams is 1 Alliance, 2 Horde, 3 both. The plans are
-- the ones this world ships in ai_dungeon_plan; scarlet_graveyard is left out because its newest run paused on the
-- event-only Scorn.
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
('blackfathom_deeps', 20, 27, 3, 'full clear'),
('blackrock_depths', 48, 58, 3, 'full clear'),
('deadmines', 17, 26, 3, 'full clear'),
('dire_maul_east', 54, 60, 3, 'full clear'),
('dire_maul_north', 54, 60, 3, 'full clear'),
('gnomeregan', 24, 34, 3, 'full clear'),
('lower_blackrock_spire', 50, 60, 3, 'full clear'),
('maraudon_orange', 42, 52, 3, 'full clear'),
('maraudon_purple', 42, 52, 3, 'full clear'),
('ragefire_chasm', 13, 18, 2, 'full clear; Horde only (Orgrimmar)'),
('razorfen_downs', 33, 43, 3, 'full clear'),
('razorfen_kraul', 25, 35, 3, 'full clear'),
('scarlet_armory', 32, 42, 3, 'full clear'),
('scarlet_library', 29, 39, 3, 'full clear'),
('scholomance', 55, 60, 3, 'full clear'),
('shadowfang_keep', 22, 30, 3, 'full clear'),
('stormwind_stockade', 22, 30, 1, 'full clear; Alliance only (Stormwind)'),
('stratholme_live', 55, 60, 3, 'full clear'),
('wailing_caverns', 17, 24, 3, 'full clear');
