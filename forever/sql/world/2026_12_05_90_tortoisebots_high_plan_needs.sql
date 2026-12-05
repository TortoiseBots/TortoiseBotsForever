-- These replacement routes have no item requirements; clear inherited requirements.
-- Keep the already-applied route migrations unchanged.
START TRANSACTION;
DELETE FROM `ai_dungeon_leg_need` WHERE `plan` = 'scholomance';
DELETE FROM `ai_dungeon_leg_need` WHERE `plan` = 'stratholme_live';
DELETE FROM `ai_dungeon_leg_need` WHERE `plan` = 'dire_maul_east';
DELETE FROM `ai_dungeon_leg_need` WHERE `plan` = 'dire_maul_west';
DELETE FROM `ai_dungeon_leg_need` WHERE `plan` = 'stratholme_undead';
COMMIT;
