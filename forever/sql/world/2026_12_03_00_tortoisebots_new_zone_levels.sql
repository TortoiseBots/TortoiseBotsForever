-- Zone levels (average mob level) for the Forever custom zones that had no
-- ai_playerbot_zone_level row, so TravelMgr::LoadAreaLevels can rate them like
-- the vanilla zones. Read once at start; INSERT IGNORE keeps an existing row.
--
-- Derived from the world's own content:
--   16591 Riverglades   creature spawns tagged with the zone (275 spawns; the
--                       ambience sits at 36.5-40, the quests at 22-47 mean 40.4)
--   16593 Zephras Isle  the map's 2249 spawns (mean 7.2, median 5.5; the
--                       island's quests are the level 1-15 starters)
--   16651 Shen'dralas   the zone's quests (38-45, mean 42.4) and the creatures
--                       their kill objectives point at (39.5-43); its spawns
--                       carry no zone id
--
-- Ids only: the row can never rate a different zone.

INSERT IGNORE INTO `world`.`ai_playerbot_zone_level` (`id`, `level`) VALUES
	(16591, 39),
	(16593, 7),
	(16651, 42);
