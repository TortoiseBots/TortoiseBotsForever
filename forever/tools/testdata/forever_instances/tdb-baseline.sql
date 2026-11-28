-- Stand-in for an imported world dump handed to --tdb: the baseline carries spawn 21300020 on map 3039, which a core
-- migration deletes again (2026_01_02_00_world_test_deletes.sql), and one Witherfang row the custom SQL does not have.
INSERT INTO `creature` (`guid`,`id`,`map`) VALUES
(21300020,255001,3039),
(21300040,250483,2999);
