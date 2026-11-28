-- Classic 1.60 (Forever): the fixture instances. Ruins of Lordaeron (map 2999, levels 55-60) is entered through a
-- server-side area trigger; The Shaper's Terrace (map 3001) through a client teleport; Krol'dok Stronghold (map 3039)
-- has an area trigger whose action is not a teleport; Excavation Site: Wetlands (map 2998) through a game object.
-- Test fixture only. No sniff, and the landing spots are INFERRED.
INSERT INTO `instance_template` (`map`,`parent`,`script`) VALUES
(2999,0,'classic_instance_ruins_of_lordaeron'),
(3001,0,'classic_instance_shapers_terrace'),
(3039,0,'classic_instance_kroldok_stronghold'),
(2998,0,''),
(36,0,'classic_instance_deadmines');

INSERT INTO `world_safe_locs` (`ID`,`MapID`,`LocX`,`LocY`,`LocZ`,`Facing`,`Comment`) VALUES
(1104100,2999,1804.15,149.174,70.399,4.65,'Ruins of Lordaeron - entrance inside'),
(1104101,0,1804.86,184.847,70.4,1.542,'Ruins of Lordaeron - exit outside'),
(1104200,3001,-5800,-1280,-6.7,0,'The Shaper\'s Terrace - landing'),
(1104300,3039,0,0,0,0,'Krol\'dok Stronghold - landing');

INSERT INTO `areatrigger_teleport` (`ID`,`PortLocID`,`Name`) VALUES
(10556,1104200,'The Shaper''s Terrace - entrance');

INSERT INTO `areatrigger_template_actions` (`AreaTriggerId`,`IsCustom`,`ActionType`,`ActionParam`,`TargetType`) VALUES
(300,1,2,1104100,5),
(301,1,2,1104101,5),
(302,1,3,1104300,5);

INSERT INTO `areatrigger_create_properties` (`Id`,`IsCustom`,`AreaTriggerId`,`IsAreatriggerCustom`) VALUES
(300,1,300,1),
(301,1,301,1),
(302,1,302,1);

INSERT INTO `areatrigger` (`SpawnId`,`AreaTriggerCreatePropertiesId`,`IsCustom`,`MapId`,`SpawnDifficulties`,`PosX`,`PosY`,`PosZ`,`Orientation`,`ScriptName`,`Comment`) VALUES
(5,300,1,0,'0',1804.4,180.0,70.4,0,'','Ruins of Lordaeron - dungeon entrance'),
(6,301,1,2999,'1',1804.5,162.0,70.4,0,'','Ruins of Lordaeron - dungeon exit'),
(12,302,1,0,'0',0,0,0,0,'','Krol''dok Stronghold - an action that is not a teleport');

-- guid,id,map: Witherfang twice on 2999, twice on map 0 and twice on another instance map (only the 2999 rows count);
-- Rath'mael once; Grox three times, two of them deleted by the next file; Nanaya once on 3001, deleted by it.
INSERT INTO `creature` (`guid`,`id`,`map`) VALUES
(21300000,250483,2999),
(21300001,250483,2999),
(21300002,250483,0),
(21300003,250483,0),
(21300004,250657,2999),
(21300005,250483,3001),
(21300006,250483,3001),
(21300020,255001,3039),
(21300021,255001,3039),
(21300022,255001,3039),
(21300030,261809,3001);
-- the same shape without a column list (canonical TrinityCore order)
REPLACE INTO `creature` VALUES (21300009,250657,2999,0,0,'1');
-- the modifier the core's own migrations use
INSERT IGNORE INTO `creature` (`guid`,`id`,`map`) VALUES
(21300050,250483,2999);
-- a template row with no column list either: the entry is Grox (map 3039), and he becomes a SmartAI boss
REPLACE INTO `creature_template` VALUES (255001,'Grox','SmartAI','');

INSERT INTO `smart_scripts` (`entryorguid`,`source_type`,`id`,`comment`) VALUES
(250657,0,0,'Rath''mael - Player in range - Attackable'),
(250483,0,0,'Witherfang - In Combat - Cast 1 on Victim');

UPDATE `creature_template` SET `AIName` = 'SmartAI', `ScriptName` = '' WHERE `entry` IN (250483,250657,256035);
UPDATE `creature_template` SET `AIName` = '', `ScriptName` = 'classic_boss_nanaya' WHERE `entry` = 261809;
