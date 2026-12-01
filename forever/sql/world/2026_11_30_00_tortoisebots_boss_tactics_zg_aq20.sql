-- Zul'Gurub (309) and Ruins of Ahn'Qiraj (509) boss tactics, issue #539.
--
-- Zul'Gurub is the transition skeleton only: its strategy arms and drops with the map and per-boss rows land with the
-- fight tickets. This file adds no 309 row.
--
-- Ruins of Ahn'Qiraj: Ossirian's crystal. ForeverCore already carries the encounter: creature 15339 (Ossirian the
-- Unscarred), game object 180619 (Ossirian Crystal, gameobject_template ScriptName classic_ossirian_crystal) and
-- spell 25176 (Strength of Ossirian). The core's crystal script strips Strength and applies one of the five weakness
-- debuffs when a player or bot uses a crystal within 25 yd of Ossirian, then spawns the next two crystals; the boss
-- recasts Strength 45 s after the crystal lands. Aura 25176 is the "click due" trigger, and the 38 s window re-clicks
-- when the weakness runs out before the recast.
--   window_s 38: TB's Ossirian row (20261104150000_world.sql ai_boss_tactic kind=use_object).
--   param 25: the click range, the core crystal script's own 25 yd check.
--   priority 0: a free damage dealer runs the crystal; tanks hold the boss and healers heal.
--   tank_anchor: the tank Ossirian is on walks him to the crystal, since the nearest crystal at the pull is ~124 yd from
--   his spawn.
-- Idempotent: the full key's row is deleted, then inserted. Other 509 rows are out of its scope.

DELETE FROM `ai_boss_tactic` WHERE `map` = 509 AND `boss_entry` = 15339 AND `kind` = 'use_object'
    AND `target_entry` = 180619 AND `spell_id` = 25176;

INSERT INTO `ai_boss_tactic`
(`map`,`boss_entry`,`kind`,`target_entry`,`spell_id`,`priority`,`param`,`tactic_mode`,`window_s`,`comment`) VALUES
(509,15339,'use_object',180619,25176,0,25.0,'tank_anchor',38.0,'Ossirian: a damage dealer uses the nearest crystal while Strength 25176 is up, and again when it returns (core classic_boss_ossirian)');
