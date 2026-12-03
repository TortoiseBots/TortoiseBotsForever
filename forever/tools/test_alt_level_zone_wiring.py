#!/usr/bin/env python3
"""Wiring pins for the alt level-zone move.

The rule itself is forever/src/host/TbAltLevelZonePure.h and is exercised by
forever/tools/test_alt_level_zone_pure.cpp, which this file builds and runs. These pins prove the host half:

  * TortoiseBots.AltBots.LevelZone ships as 1, is read with default true, and is documented;
  * TryMove answers its refusals in one order: the switch, teleport/alive/combat/flight, an instance, the minimum level, a
    real player in the group, the engine's zone level, then the shared spot move (the guarded-town skip and the
    pet-preserving teleport both moves use);
  * the file reads no database and no translation-layer header, and carries no zone, map or safe-loc id of its own (the
    data is the generated table);
  * TbScripts.cpp loads the key and builds the index inside the slice guard, after the engine's config read has filled
    the world area levels, and BuildIndex checks the core's stores;
  * BuildIndex rates every destination with the world's own zone level (the engine lookup the start check uses, never the
    level compiled into the table) and keeps a spot only when the core's terrain data places its point in the zone the
    row names, read from the destination's loaded tile: the first ask loads the tile, and a cold grid answer that the
    loaded vmap tile corrects does not admit the row;
  * the alt start calls the move only when the exit picker asked for nothing (an instance/BG release stays first).

ALTLEVELZONE_MUTATE=1 runs the same checks against mutated text and expects each pin to fail (one check per mutation). It
compiles and runs nothing extra, so it can run anywhere g++ is.

Run: python3 -m unittest forever/tools/test_alt_level_zone_wiring.py
"""
import csv
import os
import pathlib
import re
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


def read(rel):
    return (ROOT / rel).read_text()


def body(text, signature):
    i = text.index(signature)
    depth = 0
    for k in range(text.index("{", i), len(text)):
        if text[k] == "{":
            depth += 1
        elif text[k] == "}":
            depth -= 1
            if depth == 0:
                return text[i:k + 1]
    raise AssertionError(signature)


CPP = read("forever/src/host/TbHostAltLevelZone.cpp")
HDR = read("forever/src/host/TbHostAltLevelZone.h")
PURE = read("forever/src/host/TbAltLevelZonePure.h")
GENERATED = read("forever/src/host/data/TbAltLevelSpots.gen.h")
SCRIPTS = read("forever/src/TbScripts.cpp")
CONF = read("forever/conf/tortoisebots.conf.dist")
DOC = read("docs/server/configuration.md")
ALT = read("forever/src/host/TbHostAltBots.cpp")
ENGINE_H = read("forever/src/host/TbEngineBrain.h")
ENGINE_CPP = read("forever/src/host/TbEngineBrain.cpp")
UNIT = read("forever/tools/test_alt_level_zone_pure.cpp")

KEY = 'sConfigMgr->GetBoolDefault("TortoiseBots.AltBots.LevelZone", true)'

ORDER = [
    "if (!g_enabled)",
    "IsBeingTeleported()",
    "IsAlive()",
    "IsInCombat()",
    "IsInFlight()",
    "Instanceable()",
    "kMinBotLevel",
    "GroupedWithPlayer(bot)",
    "TryGetValidatedAreaLevel",
    "MoveToSpot(bot, spot, teleportRefused)",
]

GROUP_GUARD = "if (!TortoiseBots::BotMgr::Instance().IsBot(member->GetGUID()))"

START_LEVEL = "std::uint32_t const zoneId = bot->GetZoneId()"
START_CALL = "TortoiseBots::engine::TryGetValidatedAreaLevel(zoneId, currentLevel)"


def check_start_level(cpp):
    move = body(cpp, "bool TryMove(Player* bot)")
    assert START_LEVEL in move, "the start check rates the current zone by its zone id"
    assert START_CALL in move, "the zone id answers the current level"
    assert "GetAreaId" not in move, "a subarea rating must not decide the band"


def check_switch(cpp):
    assert KEY in cpp, "the key is read with default true"
    assert "g_enabled = " + KEY in cpp, "LoadConfig stores the key"
    assert "if (!g_enabled)" in body(cpp, "bool TryMove(Player* bot)"), "the switch is the first refusal"


def guarded(text, call, guard="#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1"):
    at = text.index(call)
    start = text.rindex(guard, 0, at)
    assert "#endif" not in text[start:at], f"{call} is not inside the slice guard"


def check_order(cpp):
    move = body(cpp, "bool TryMove(Player* bot)")
    positions = []
    for token in ORDER:
        assert token in move, f"TryMove is missing {token}"
        positions.append(move.index(token))
    assert positions == sorted(positions), f"TryMove checks out of order: {list(zip(ORDER, positions))}"


def check_group_guard(cpp):
    guard = body(cpp, "bool GroupedWithPlayer(Player* bot)")
    assert GROUP_GUARD in guard, "a group member that is not a module bot refuses the move"
    assert "return true;" in guard


def check_shared_move(cpp):
    move = body(cpp, "bool MoveToSpot(Player* bot, pure::Spot const& spot, bool& teleportRefused)")
    assert "TortoiseBots::engine::AvoidHostileTowns()" in move, "a guarded hostile-town point is skipped"
    assert "TELE_TO_NOT_UNSUMMON_PET" in move, "the move keeps the bot's pet"
    assert "bot->TeleportTo(WorldLocation(spot.map, spot.x, spot.y, spot.z, bot->GetOrientation())" in move
    for signature in ("bool TryMove(Player* bot)", "bool TryRelocate(Player* bot, std::uint32_t sameMap)"):
        assert "MoveToSpot(bot, spot, teleportRefused)" in body(cpp, signature), \
            f"{signature} must go through the one spot move"


def check_world_level(cpp):
    build = body(cpp, "void BuildIndex()")
    assert "TortoiseBots::engine::TryGetValidatedAreaLevel(row.zone, level)" in build, \
        "the destination level is the world's own zone level, the same lookup the start check uses"
    assert "spot.level = row.level" not in build, "the shipped level must not reach the selector"


def check_landing_zone(cpp):
    build = body(cpp, "void BuildIndex()")
    helper = body(cpp, "pure::Placement TerrainPlacement(")
    assert "sTerrainMgr.GetZoneAndAreaId(phaseShift, placement.zone, placement.area," in helper, \
        "the core's terrain data places the landing point"
    assert "cold = TerrainPlacement(phaseShift, row.map, safeLoc->Loc);" in build, \
        "the first ask loads the destination's tile"
    assert "loaded = TerrainPlacement(phaseShift, row.map, safeLoc->Loc);" in build, \
        "the answer is read again from the loaded tile"
    assert build.index("cold = TerrainPlacement(") < build.index("loaded = TerrainPlacement("), \
        "the loaded answer is the second ask"
    assert "cold, loaded, row.zone, levelKnown" in build, "the loaded answer is judged against the row's zone"
    assert "if (loaded.area != row.zone)" in build, "the capital and faction answers come from the loaded area"
    assert '#include "TerrainMgr.h"' in cpp


def check_no_compat_or_db(cpp):
    for token in ("compat/", "Database", "QueryResult", "WorldDatabase", "CharacterDatabase"):
        assert token not in cpp, f"the host file must not use {token}"


def check_no_data_literals(text):
    rows = list(csv.DictReader(line for line in read("forever/data/zones/alt-level-spots.csv").splitlines()
                               if not line.startswith("#")))
    for row in rows:
        for column in ("zone_id", "safe_loc_id"):
            value = int(row[column])
            if value < 100:  # small numbers collide with code constants on purpose (maps 0/1, windows 5/8)
                continue
            pattern = rf"(?<![\d.]){value}(?![\d.])"
            assert not re.search(pattern, text), f"{column} {value} must live in the generated table only"


def check_engine_seam():
    for needle in ("bool TryGetValidatedAreaLevel(uint32 areaId, int32& level);", "bool AvoidHostileTowns();",
                   "bool IsGuardedHostileTownFor(Player const* bot,"):
        assert needle in ENGINE_H, f"TbEngineBrain.h is missing {needle}"
    assert "sTravelMgr.TryGetValidatedAreaLevel(areaId, level)" in ENGINE_CPP
    assert "sPlayerbotAIConfig.avoidHostileTowns" in ENGINE_CPP
    assert "IsGuardedHostileTownFor(bot, radius, false)" in ENGINE_CPP


class TheSwitch(unittest.TestCase):
    def test_the_key_ships_as_1_and_is_read_with_default_true(self):
        self.assertIn(KEY, CPP)
        self.assertIn("TortoiseBots.AltBots.LevelZone = 1", CONF)
        self.assertIn("| `TortoiseBots.AltBots.LevelZone` | `1` |", DOC)

    def test_the_config_block_is_next_to_the_player_block(self):
        block = CONF[CONF.index("#    --- Alt-bots ---"):]
        self.assertIn("TortoiseBots.AltBots.LevelZone = 1", block)
        self.assertLess(CONF.index("TortoiseBots.Player.MaxBots = 4"), CONF.index("#    --- Alt-bots ---"))

    def test_the_switch_refuses_before_anything_else(self):
        check_switch(CPP)


class TheMove(unittest.TestCase):
    def test_the_refusals_come_in_the_documented_order(self):
        check_order(CPP)

    def test_the_start_check_rates_the_current_zone_not_its_subarea(self):
        check_start_level(CPP)
        # The shipped data rates Goldshire (area 87) 5 inside Elwynn Forest (zone 12) 6: a level-11 alt standing there
        # is in band by its zone, which is also the level the destinations are scored with.
        levels = read("forever/sql/world/2026_11_24_00_tortoisebots_zonelevels.sql")
        self.assertIn("(87, 5)", levels)
        self.assertIn("(12, 6)", levels)

    def test_the_group_guard_only_fires_for_a_real_player(self):
        check_group_guard(CPP)

    def test_the_teleport_keeps_a_pet(self):
        check_shared_move(CPP)

    def test_the_host_file_reads_no_database_and_no_translation_layer(self):
        check_no_compat_or_db(CPP)

    def test_the_host_and_pure_files_carry_no_table_ids(self):
        for text in (CPP, HDR, PURE):
            check_no_data_literals(text)

    def test_the_data_lives_in_the_generated_header(self):
        self.assertIn('#include "host/data/TbAltLevelSpots.gen.h"', CPP)
        self.assertIn("kAltLevelSpotCount", GENERATED)
        self.assertEqual(GENERATED.count("std::uint32_t safeLoc;"), 1)

    def test_build_index_checks_the_core_stores(self):
        build = body(CPP, "void BuildIndex()")
        for needle in ("sObjectMgr->GetWorldSafeLoc(", "IsContinent()", "Instanceable()", "FactionGroupMask",
                       "AreaFlags::LinkedChat"):
            self.assertIn(needle, build)
        self.assertIn("UncoveredLevels(", build)
        self.assertIn("no spot for", build)

    def test_the_destination_level_is_the_world_value_not_the_shipped_seed(self):
        check_world_level(CPP)
        self.assertIn("Drop::NoLevel", PURE)

    def test_a_spot_is_kept_only_when_the_core_places_its_point_in_the_named_zone(self):
        check_landing_zone(CPP)
        self.assertIn("pure::WhyDropSpot(", CPP)
        self.assertIn("Drop::ZoneMismatch", PURE)

    def test_the_engine_facts_go_through_the_host_seam(self):
        check_engine_seam()
        self.assertIn("TortoiseBots::engine::TryGetValidatedAreaLevel(", CPP)
        self.assertIn("TortoiseBots::engine::AvoidHostileTowns()", CPP)
        self.assertIn("TortoiseBots::engine::IsGuardedHostileTownFor(", CPP)


class TheWiring(unittest.TestCase):
    def test_the_scripts_load_the_key_and_build_the_index_under_the_slice_guard(self):
        for call in ("tbhost::altlevelzone::LoadConfig();", "tbhost::altlevelzone::BuildIndex();"):
            guarded(SCRIPTS, call)
        self.assertIn('#include "host/TbHostAltLevelZone.h"', SCRIPTS)

    def test_build_index_follows_the_stores_it_reads(self):
        self.assertLess(SCRIPTS.index("TortoiseBots::resistgear::BuildIndex();"),
                        SCRIPTS.index("tbhost::altlevelzone::BuildIndex();"))

    def test_build_index_runs_after_the_engine_loads_the_world_area_levels(self):
        # The row levels come from the engine's own cache, which the config read fills; a build before it would rate
        # every destination from the client's exploration level while the start check used the world's average.
        world = body(SCRIPTS, "void OnWorldInitialized() override")
        at = world.index("tbhost::altlevelzone::BuildIndex();")
        config = world.index("LoadEngineConfig();")
        enabled = world.rindex("if (BotMgr::Instance().Enabled())", 0, config)
        self.assertLess(enabled, config, "the engine config read is the enabled block's first step")
        self.assertLess(config, at, "the index is built after the engine's area levels are loaded")

    def test_try_start_calls_the_move_only_when_the_exit_picker_asked_for_nothing(self):
        start = body(ALT, "void TryStart(ObjectGuid guid, ObjectGuid queuedOwner)")
        pick = start.index("PickAltBotStartExit(DescribeLocation(bot), false)")
        none_branch = start.index("target == TortoiseBots::AltBotExitTarget::None")
        move = start.index("altlevelzone::TryMove(bot)")
        self.assertLess(pick, none_branch)
        self.assertLess(none_branch, move)
        self.assertEqual(start.count("altlevelzone::TryMove(bot)"), 1)

    def test_the_level_zone_exit_case_calls_the_move(self):
        rel = body(ALT, "bool Relocate(Player* bot, TortoiseBots::AltBotExitTarget target)")
        self.assertIn("case TortoiseBots::AltBotExitTarget::LevelZone:\n            return altlevelzone::TryMove(bot);", rel)
        self.assertNotIn("no Forever counterpart", ALT)


class ThePureRules(unittest.TestCase):
    def test_the_pure_test_builds_and_passes(self):
        build = tempfile.mkdtemp(prefix="altlevelzone-")
        binary = os.path.join(build, "test_alt_level_zone_pure")
        subprocess.run(["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT), "-I", str(ROOT / "forever" / "src"),
                        str(ROOT / "forever/tools/test_alt_level_zone_pure.cpp"), "-o", binary],
                       check=True, cwd=str(ROOT))
        run = subprocess.run([binary], capture_output=True, text=True, timeout=120)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        self.assertIn("test_alt_level_zone_pure: ", run.stdout)
        self.assertIn("checks passed", run.stdout)

    def test_the_required_cases_are_named(self):
        for case in ("InWindow matches LevelFittingTeleportAllowsZone", "WhySkip", "EnemyHome", "Improves", "Candidates",
                     "every near spot is planned", "the near band leaves the wider band its reserve",
                     "the wider band uses its whole reserve", "an overlapping spot is planned once",
                     "distance 7 is inside +-8", "levels 46..60 are uncovered", "every reason word is unique",
                     "every drop word is unique", "an agreeing row is kept",
                     "a point in the capital the row does not name drops", "a zone the world rates no level drops",
                     "the zone is checked before the level", "a cold read the loaded terrain corrects drops the row",
                     "the loaded terrain's answer keeps the row", "a point only the cold read placed drops",
                     "a changed zone is seen"):
            self.assertIn(case, UNIT, f"missing case {case}")

    def test_the_pure_header_is_core_free(self):
        includes = re.findall(r'^#include "([^"]+)"', PURE, re.M)
        self.assertEqual(includes, [])


MUTANTS = [
    ("instance-check-dropped", lambda text: text.replace("if (!map || map->Instanceable())", "if (!map)"), check_order),
    ("group-guard-dropped", lambda text: text.replace(GROUP_GUARD, "if (false)"), check_group_guard),
    ("key-defaults-off", lambda text: text.replace(KEY, KEY.replace(", true)", ", false)")), check_switch),
    ("start-level-reads-the-subarea", lambda text: text.replace(START_LEVEL, START_LEVEL.replace(
        "bot->GetZoneId()", "bot->GetAreaId()")), check_start_level),
    ("destination-level-from-the-seed", lambda text: text.replace("spot.level = level;", "spot.level = row.level;"),
     check_world_level),
    ("landing-zone-not-checked", lambda text: text.replace("cold, loaded, row.zone, levelKnown",
                                                            "cold, loaded, loaded.zone, levelKnown"),
     check_landing_zone),
    ("landing-tile-not-loaded", lambda text: text.replace(
        "loaded = TerrainPlacement(phaseShift, row.map, safeLoc->Loc);", "loaded = cold;"), check_landing_zone),
    ("landed-area-from-the-cold-read", lambda text: text.replace(
        "if (loaded.area != row.zone)", "if (cold.area != row.zone)"), check_landing_zone),
]


@unittest.skipUnless(os.environ.get("ALTLEVELZONE_MUTATE") == "1", "mutations are run on purpose: ALTLEVELZONE_MUTATE=1")
class Mutations(unittest.TestCase):
    def test_every_mutation_fails_its_pin(self):
        for name, mutate, check in MUTANTS:
            with self.subTest(mutation=name):
                changed = mutate(CPP)
                self.assertNotEqual(changed, CPP, f"{name} changed nothing")
                with self.assertRaises(AssertionError):
                    check(changed)


if __name__ == "__main__":
    unittest.main()
