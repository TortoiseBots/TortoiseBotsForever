-- Blackwing Lair (map 469) boss rows for the shared raid-tactics engine.
--
-- Creature entries and spell ids are ForeverCore's own data: the five bosses are world DB
-- creature_template rows (Razorgore 12435, Vaelastrasz 13020, Broodlord 12017, Chromaggus 14020,
-- Nefarian 11583) and the spell ids are the constants the classic scripts cast
-- (src/server/scripts/Custom/Classic/instances/blackwing_lair) with a client DB2 row
-- (Spell.db2 1.60.1 build 70399):
--   * Razorgore: Cleave 19632 (frontal), War Stomp 24375 (15 yd self blast).
--   * Vaelastrasz: Burning Adrenaline 23620 (the aura that kills the carrier).
--   * Broodlord Lashlayer: Cleave 15284 (frontal).
--   * Nefarian: the shaman call's corrupted totems 14663/14664/14666 and the warlock call's
--     corrupted infernals 14668. The corrupted Fire Nova Totem 14662 is left out: the classic
--     script despawns it on its first update.
--
-- The shared layer's kinds only: behind, spread, flee_on_aura and kill_first. What the layer
-- cannot express lives in the raid strategy (forever/src/slice/SliceBlackwingLair.cpp) and is
-- named in docs/play/boss-tactics.md: the suppression-room sapper sequence, Razorgore's and
-- Broodlord's distance-from-the-boss back-off, Chromaggus' hourglass sand and Nefarian's
-- Wild Magic Ice Block.
--
-- Idempotent: only the eight primary keys inserted below are deleted first, so operator-authored
-- rows for the same bosses (other kinds, spells, targets or health bands) are left alone.
-- ai_boss_tactic comes from 2026_11_20_00_tortoisebots_plans.sql.
-- Never edit this file once applied; add a newer migration.

DELETE FROM `ai_boss_tactic` WHERE `map` = 469 AND `boss_entry` = 12435 AND `kind` = 'behind' AND `target_entry` = 0 AND `spell_id` = 0 AND `hp_min` = 0 AND `hp_max` = 100;
DELETE FROM `ai_boss_tactic` WHERE `map` = 469 AND `boss_entry` = 12435 AND `kind` = 'spread' AND `target_entry` = 0 AND `spell_id` = 24375 AND `hp_min` = 0 AND `hp_max` = 100;
DELETE FROM `ai_boss_tactic` WHERE `map` = 469 AND `boss_entry` = 13020 AND `kind` = 'flee_on_aura' AND `target_entry` = 0 AND `spell_id` = 23620 AND `hp_min` = 0 AND `hp_max` = 100;
DELETE FROM `ai_boss_tactic` WHERE `map` = 469 AND `boss_entry` = 12017 AND `kind` = 'behind' AND `target_entry` = 0 AND `spell_id` = 0 AND `hp_min` = 0 AND `hp_max` = 100;
DELETE FROM `ai_boss_tactic` WHERE `map` = 469 AND `boss_entry` = 11583 AND `kind` = 'kill_first' AND `target_entry` = 14663 AND `spell_id` = 0 AND `hp_min` = 0 AND `hp_max` = 100;
DELETE FROM `ai_boss_tactic` WHERE `map` = 469 AND `boss_entry` = 11583 AND `kind` = 'kill_first' AND `target_entry` = 14664 AND `spell_id` = 0 AND `hp_min` = 0 AND `hp_max` = 100;
DELETE FROM `ai_boss_tactic` WHERE `map` = 469 AND `boss_entry` = 11583 AND `kind` = 'kill_first' AND `target_entry` = 14666 AND `spell_id` = 0 AND `hp_min` = 0 AND `hp_max` = 100;
DELETE FROM `ai_boss_tactic` WHERE `map` = 469 AND `boss_entry` = 11583 AND `kind` = 'kill_first' AND `target_entry` = 14668 AND `spell_id` = 0 AND `hp_min` = 0 AND `hp_max` = 100;

INSERT INTO `ai_boss_tactic`
(`map`, `boss_entry`, `kind`, `target_entry`, `spell_id`, `priority`, `param`, `tactic_mode`, `comment`) VALUES
(469, 12435, 'behind', 0, 0, 0, 15, '', 'Razorgore: Cleave 19632 is a 15 yd frontal half-circle; non-tanks stay behind'),
(469, 12435, 'spread', 0, 24375, 0, 15, '', 'Razorgore: War Stomp 24375 is a 15 yd self blast; ranged keep 15 yd apart'),
(469, 13020, 'flee_on_aura', 0, 23620, 0, 30, 'away', 'Vaelastrasz: Burning Adrenaline 23620 carrier runs 30 yd clear of the raid'),
(469, 12017, 'behind', 0, 0, 0, 18, '', 'Broodlord Lashlayer: Cleave 15284 is frontal; non-tanks stay behind within 18 yd'),
(469, 11583, 'kill_first', 14663, 0, 1, 0, '', 'Nefarian: Corrupted Stoneskin Totem 14663 first'),
(469, 11583, 'kill_first', 14664, 0, 1, 0, '', 'Nefarian: Corrupted Healing Stream Totem 14664 first'),
(469, 11583, 'kill_first', 14666, 0, 1, 0, '', 'Nefarian: Corrupted Windfury Totem 14666 first'),
(469, 11583, 'kill_first', 14668, 0, 2, 0, '', 'Nefarian: Corrupted Infernal 14668 after the totems');
