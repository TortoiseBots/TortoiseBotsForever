-- TortoiseBotsForever: take ForeverCore's hire brokers off our servers (0.1.40).
--
-- 0.1.40's world migration 2026_10_31_20_world_forever_hire_brokers.sql spawns PlayerbotV2's sellsword brokers on 39
-- innkeepers' spots (entries 6110000-6110202, spawn guids 61100000-61100038). Those spawns sit at the same x/y/z as
-- our <Mercenary Hire> recruiters (guids 4000000-4000054), so every covered inn would show two hire NPCs on one spot
-- with two hire systems and two prices. Our recruiters win on our servers; only the brokers' spawns go.
--
-- The pairs below are exactly the file's own (guid, entry) rows, so a spawn whose guid was reused for another creature
-- is left alone. Their creature_template, creature_template_model, creature_template_difficulty and gossip rows stay:
-- the core owns those rows, and this file deletes `creature` rows only. The Westfall sellsword (guid 61100039, from
-- 2026_11_25_30_world_forever_westfall_sellsword.sql) does not share a spot with a recruiter and is not in the list.
--
-- On a 0.1.39.1 database none of these rows exist and the delete removes nothing. The updater records the file then,
-- and skips it after the move to 0.1.40 while the core's file inserts the brokers, so the module deletes the same
-- pairs again at world start (forever/src/host/TbCoreHireBrokers.h). Idempotent: the file only deletes.

DELETE FROM `creature` WHERE (`guid`, `id`) IN (
(61100000, 6110000),
(61100001, 6110001),
(61100002, 6110002),
(61100003, 6110003),
(61100004, 6110004),
(61100005, 6110005),
(61100006, 6110006),
(61100007, 6110007),
(61100008, 6110008),
(61100009, 6110009),
(61100010, 6110010),
(61100011, 6110011),
(61100012, 6110012),
(61100013, 6110013),
(61100014, 6110014),
(61100015, 6110015),
(61100016, 6110016),
(61100017, 6110017),
(61100018, 6110018),
(61100019, 6110019),
(61100020, 6110020),
(61100021, 6110021),
(61100022, 6110022),
(61100023, 6110023),
(61100024, 6110024),
(61100025, 6110025),
(61100026, 6110026),
(61100027, 6110027),
(61100028, 6110028),
(61100029, 6110029),
(61100030, 6110100),
(61100031, 6110101),
(61100032, 6110102),
(61100033, 6110103),
(61100034, 6110104),
(61100035, 6110105),
(61100036, 6110200),
(61100037, 6110201),
(61100038, 6110202)
);
