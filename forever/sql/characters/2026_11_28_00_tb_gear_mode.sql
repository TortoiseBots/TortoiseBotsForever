-- Remembered gear mode per bot: how the bot was last geared.
--
-- One row per bot set by `.tb gear set`, `.bot autogear` or a hire provisioning pass. `tier` 1.. is the curated hire
-- kit; `tier` 0 is the random pool, and `ilvl_cap` is the item-level cap that pass ran under (0 = none). An explicit
-- spec or talent change refits the recorded mode, and `ilvl_cap` also keeps the equipment audit from putting an
-- above-cap piece back on after a restart. The row is removed with the character.
--
-- Loaded once at startup and kept in memory; written only by a gear pass. Never edit this file once applied.

CREATE TABLE IF NOT EXISTS `tortoise_bots_gear_mode` (
  `guid` int unsigned NOT NULL,
  `tier` tinyint unsigned NOT NULL DEFAULT 0,
  `ilvl_cap` int unsigned NOT NULL DEFAULT 0,
  `updated` int unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8;
