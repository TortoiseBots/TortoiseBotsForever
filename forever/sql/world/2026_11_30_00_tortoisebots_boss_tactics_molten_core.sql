-- Molten Core boss rows for Magmadar, Garr, Shazzrah, Golemagg and Baron Geddon (map 409).
--
-- Every creature entry and spell id is ForeverCore's own world data: the five bosses and the Firesworn 12099 and
-- Core Rager 11672 spawn on map 409 (creature), and the spell ids are the ones the classic scripts and SmartAI cast
-- (forever/data/boss/boss_abilities.csv, forever/data/waterys/tactic-spells.csv) with their client DB2 rows present
-- (build 70959). The fire-potion rows name fire-school spells (Spell.db2 SchoolMask 4): Living Bomb 20475 and Magma
-- Splash 13880 (the spell Golemagg's permanent 13879 aura triggers). Magmadar's row names Lava Bomb 19411, the cast
-- boss_magmadar.cpp makes at pinned ForeverCore 7509ecbf (19272 Lava Breath is never cast there: review of 9415daea2,
-- medium 2); 19411 is a dummy of school 0 (the core's own MC tactic data), so that row asks for no potion.
--
-- The shared raid layer's kinds only: spread, hold_kill, one_at_a_time, interrupt, flee_on_aura, avoid_cast and stand
-- seats. What the layer cannot express stays out rather than pretending:
--   * Lava Bomb is a game object trap (177704, spell 19428, 5 yd periodic fire) that the module's generic damaging-trap
--     step-away handles, not a boss cast.
--   * Garr's donor AoE-off multiplier has no kind; the Firesworn are paced one at a time and cleared ahead of Garr.
--   * Golemagg's Magma Splash back-off is gated on 20 aura stacks, and no kind reads a stack count; the spread keeps
--     members apart and names the fire potion instead.
--   * Inferno 19695 is an instant self aura (8 s, periodic trigger), not a cast, so its avoid_cast row is in mode
--     `aura`: while Geddon wears it every bot, tanks included, keeps 20 yd from where he stands now (he is rooted
--     wherever he starts it, not at his spawn), and no reach or Charge/Intercept walks back in. The stand seats below
--     are the preferred escape near his spawn; each slot is checked against his current position and a slot inside
--     20 yd + 4 yd margin is no seat, so a bot without a clear seat (a crowded side, a boss pulled away from the
--     anchor) takes the radial walk-out instead.
--
-- Stand seats: Golemagg's tank camp and healer midpoint are the donor's positions (GolemaggPolicy.h), the ranged seats
-- are map409 creature spawn points of the same TDB, and Geddon's Inferno seats are map409 spawn points 24 and 34 yd
-- from his spawn (the 24 yd point's first slot is inside the 24 yd clear distance even with him on his spawn, so its
-- outer slots seat instead). The Inferno rows hold for 1 s after the aura falls (hold_ms), so the raid returns as soon
-- as the blast ends.
--
-- Idempotent: only the 9 ai_boss_tactic and 11 ai_boss_stand primary keys inserted below are deleted first, so an
-- operator's own rows for these bosses (another kind, spell or health band, another anchor or seat) survive the
-- migration and a re-run (review of ad77eb43a, medium). ai_boss_tactic and ai_boss_stand come from
-- 2026_11_20_00_tortoisebots_plans.sql and 2026_11_21_30_tortoisebots_boss_tactics_rfc.sql. Never edit this file once applied; add a newer migration.

DELETE FROM `ai_boss_tactic` WHERE `map` = 409 AND `boss_entry` = 11982 AND `kind` = 'spread' AND `target_entry` = 0 AND `spell_id` = 19411 AND `hp_min` = 0 AND `hp_max` = 100;
DELETE FROM `ai_boss_tactic` WHERE `map` = 409 AND `boss_entry` = 12057 AND `kind` = 'hold_kill' AND `target_entry` = 12099 AND `spell_id` = 0 AND `hp_min` = 0 AND `hp_max` = 100;
DELETE FROM `ai_boss_tactic` WHERE `map` = 409 AND `boss_entry` = 12099 AND `kind` = 'one_at_a_time' AND `target_entry` = 0 AND `spell_id` = 0 AND `hp_min` = 0 AND `hp_max` = 100;
DELETE FROM `ai_boss_tactic` WHERE `map` = 409 AND `boss_entry` = 12264 AND `kind` = 'interrupt' AND `target_entry` = 0 AND `spell_id` = 19712 AND `hp_min` = 0 AND `hp_max` = 100;
DELETE FROM `ai_boss_tactic` WHERE `map` = 409 AND `boss_entry` = 12264 AND `kind` = 'spread' AND `target_entry` = 0 AND `spell_id` = 19712 AND `hp_min` = 0 AND `hp_max` = 100;
DELETE FROM `ai_boss_tactic` WHERE `map` = 409 AND `boss_entry` = 11988 AND `kind` = 'spread' AND `target_entry` = 0 AND `spell_id` = 13880 AND `hp_min` = 0 AND `hp_max` = 100;
DELETE FROM `ai_boss_tactic` WHERE `map` = 409 AND `boss_entry` = 12056 AND `kind` = 'spread' AND `target_entry` = 0 AND `spell_id` = 20475 AND `hp_min` = 0 AND `hp_max` = 100;
DELETE FROM `ai_boss_tactic` WHERE `map` = 409 AND `boss_entry` = 12056 AND `kind` = 'flee_on_aura' AND `target_entry` = 0 AND `spell_id` = 20475 AND `hp_min` = 0 AND `hp_max` = 100;
DELETE FROM `ai_boss_tactic` WHERE `map` = 409 AND `boss_entry` = 12056 AND `kind` = 'avoid_cast' AND `target_entry` = 0 AND `spell_id` = 19695 AND `hp_min` = 0 AND `hp_max` = 100;
DELETE FROM `ai_boss_stand` WHERE `map` = 409 AND `boss_entry` = 11988 AND `anchor` = 1 AND `role` = 'tank' AND `window_spell` = 0 AND `side` = 0 AND `seq` = 0;
DELETE FROM `ai_boss_stand` WHERE `map` = 409 AND `boss_entry` = 11988 AND `anchor` = 1 AND `role` = 'healer' AND `window_spell` = 0 AND `side` = 0 AND `seq` = 0;
DELETE FROM `ai_boss_stand` WHERE `map` = 409 AND `boss_entry` = 11988 AND `anchor` = 1 AND `role` = 'healer' AND `window_spell` = 0 AND `side` = 1 AND `seq` = 0;
DELETE FROM `ai_boss_stand` WHERE `map` = 409 AND `boss_entry` = 11988 AND `anchor` = 1 AND `role` = 'ranged' AND `window_spell` = 0 AND `side` = 0 AND `seq` = 0;
DELETE FROM `ai_boss_stand` WHERE `map` = 409 AND `boss_entry` = 11988 AND `anchor` = 1 AND `role` = 'ranged' AND `window_spell` = 0 AND `side` = 1 AND `seq` = 0;
DELETE FROM `ai_boss_stand` WHERE `map` = 409 AND `boss_entry` = 12056 AND `anchor` = 1 AND `role` = 'melee' AND `window_spell` = 0 AND `side` = 0 AND `seq` = 0;
DELETE FROM `ai_boss_stand` WHERE `map` = 409 AND `boss_entry` = 12056 AND `anchor` = 1 AND `role` = 'melee' AND `window_spell` = 0 AND `side` = 1 AND `seq` = 0;
DELETE FROM `ai_boss_stand` WHERE `map` = 409 AND `boss_entry` = 12056 AND `anchor` = 1 AND `role` = 'ranged' AND `window_spell` = 0 AND `side` = 0 AND `seq` = 0;
DELETE FROM `ai_boss_stand` WHERE `map` = 409 AND `boss_entry` = 12056 AND `anchor` = 1 AND `role` = 'ranged' AND `window_spell` = 0 AND `side` = 1 AND `seq` = 0;
DELETE FROM `ai_boss_stand` WHERE `map` = 409 AND `boss_entry` = 12056 AND `anchor` = 1 AND `role` = 'healer' AND `window_spell` = 0 AND `side` = 0 AND `seq` = 0;
DELETE FROM `ai_boss_stand` WHERE `map` = 409 AND `boss_entry` = 12056 AND `anchor` = 1 AND `role` = 'healer' AND `window_spell` = 0 AND `side` = 1 AND `seq` = 0;

INSERT INTO `ai_boss_tactic`
(`map`, `boss_entry`, `kind`, `target_entry`, `spell_id`, `priority`, `param`, `tactic_mode`, `comment`) VALUES
(409, 11982, 'spread', 0, 19411, 0, 10, '', 'Magmadar: Lava Bomb 19411 drops a 5 yd fire patch (trap 177704) at a random target; ranged keep 10 yd apart, no potion'),
(409, 12057, 'hold_kill', 12099, 0, 0, 0, '', 'Garr: damage dealers clear the Firesworn 12099 before the boss while one lives near'),
(409, 12099, 'one_at_a_time', 0, 0, 0, 0, '', 'Garr: the Firesworn 12099 die one at a time (each erupts on death)'),
(409, 12264, 'interrupt', 0, 19712, 0, 0, '', 'Shazzrah: Arcane Explosion 19712 (classic script; interruptible cast)'),
(409, 12264, 'spread', 0, 19712, 0, 26, '', 'Shazzrah: Arcane Explosion 19712 has a 20 yd radius; ranged keep 26 yd apart'),
(409, 11988, 'spread', 0, 13880, 15, 20, '', 'Golemagg: Magma Splash 13880 fire (his 13879 aura triggers it); 20 yd spread and the fire potion'),
(409, 12056, 'spread', 0, 20475, 15, 20, '', 'Baron Geddon: Living Bomb 20475 fire; ranged keep 20 yd apart and the fire potion'),
(409, 12056, 'flee_on_aura', 0, 20475, 0, 10, 'away', 'Baron Geddon: a Living Bomb 20475 carrier runs 10 yd clear of the group'),
(409, 12056, 'avoid_cast', 0, 19695, 0, 20, 'aura', 'Baron Geddon: while he wears Inferno 19695 every bot, tanks too, keeps 20 yd from where he stands');

INSERT INTO `ai_boss_stand`
(`map`, `boss_entry`, `anchor`, `anchor_x`, `anchor_y`, `anchor_r`, `role`, `aura`, `side`, `seq`, `x`, `y`, `z`,
 `dx`, `dy`, `slots`, `hold_ms`, `comment`) VALUES
(409, 11988, 1, 793.248, -998.265, 8, 'tank', 0, 0, 0, 795.731, -994.885, -207.187, 0, 0, 1, 8000, 'Golemagg: main tank camp (donor position)'),
(409, 11988, 1, 793.248, -998.265, 8, 'healer', 0, 0, 0, 821.2, -1007, -203, 0.298, 0.954, 3, 8000, 'Golemagg: healer midpoint (donor position), slots run across the ring'),
(409, 11988, 1, 793.248, -998.265, 8, 'healer', 0, 1, 0, 814.438, -973.453, -208.881, -0.76, 0.649, 3, 8000, 'Golemagg: healer seat at Ancient Core Hound 11673 spawn 32.6 yd'),
(409, 11988, 1, 793.248, -998.265, 8, 'ranged', 0, 0, 0, 783.448, -1017.07, -205.389, 0.887, -0.462, 3, 8000, 'Golemagg: ranged seat at Core Rager 11672 spawn 21.2 yd'),
(409, 11988, 1, 793.248, -998.265, 8, 'ranged', 0, 1, 0, 785.579, -974.27, -207.111, 0.952, 0.305, 3, 8000, 'Golemagg: ranged seat at Core Rager 11672 spawn 25.2 yd'),
(409, 12056, 1, 614.043, -806.284, 8, 'melee', 19695, 0, 0, 636.585, -798.426, -208.449, -0.329, 0.944, 3, 1000, 'Baron Geddon Inferno 19695: melee seat at Flameguard 11667 spawn 23.9 yd'),
(409, 12056, 1, 614.043, -806.284, 8, 'melee', 19695, 1, 0, 598.65, -775.852, -207.261, 0.892, 0.451, 3, 1000, 'Baron Geddon Inferno 19695: melee seat at Flameguard 11667 spawn 34.1 yd'),
(409, 12056, 1, 614.043, -806.284, 8, 'ranged', 19695, 0, 0, 636.585, -798.426, -208.449, -0.329, 0.944, 3, 1000, 'Baron Geddon Inferno 19695: ranged seat at Flameguard 11667 spawn 23.9 yd'),
(409, 12056, 1, 614.043, -806.284, 8, 'ranged', 19695, 1, 0, 598.65, -775.852, -207.261, 0.892, 0.451, 3, 1000, 'Baron Geddon Inferno 19695: ranged seat at Flameguard 11667 spawn 34.1 yd'),
(409, 12056, 1, 614.043, -806.284, 8, 'healer', 19695, 0, 0, 636.585, -798.426, -208.449, -0.329, 0.944, 3, 1000, 'Baron Geddon Inferno 19695: healer seat at Flameguard 11667 spawn 23.9 yd'),
(409, 12056, 1, 614.043, -806.284, 8, 'healer', 19695, 1, 0, 598.65, -775.852, -207.261, 0.892, 0.451, 3, 1000, 'Baron Geddon Inferno 19695: healer seat at Flameguard 11667 spawn 34.1 yd');
