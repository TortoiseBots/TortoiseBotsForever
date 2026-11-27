-- Test fixture: spawn rows the core removes again after inserting them.
DELETE FROM `creature` WHERE `guid` BETWEEN 21300020 AND 21300020 AND `id` = 255001 OR `guid` = 21300021;
DELETE FROM `creature` WHERE `map` = 3001 AND `id` = 261809;
