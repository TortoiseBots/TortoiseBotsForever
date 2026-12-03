#!/usr/bin/env python3
"""Wiring and behaviour checks for skinning Farm orders.

The boot index of skin loot lives in TbHostGuildOrderSkin.cpp; the farm
planner and the read-side preview must both use it, so a leather item is
accepted at give and the bot walks to a skinnable creature zone. The pure
FarmVerdict rules are compiled and run here.

Run:
  python3 -m unittest forever/tools/test_guild_order_skin_wiring.py
  python3 forever/tools/test_guild_order_skin_wiring.py --mutate   # must FAIL (exit non-zero)
"""
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
MUTATE = False

SKIN_HEADER = ROOT / "forever/src/host/TbHostGuildOrderSkin.h"
SKIN_CPP = ROOT / "forever/src/host/TbHostGuildOrderSkin.cpp"
FARM_CPP = ROOT / "forever/src/host/TbHostGuildOrderFarm.cpp"
READ_CPP = ROOT / "forever/src/host/TbHostGuildOrderRead.cpp"
READ_POLICY = ROOT / "runtime/GuildOrderReadPolicy.h"
READ_TEST = ROOT / "forever/tools/test_guild_order_read.cpp"
LOOT_STACK = ROOT / "ai/playerbot/LootObjectStack.cpp"
GRIND_VALUE = ROOT / "ai/playerbot/strategy/values/GrindTargetValue.cpp"


def read(path):
    return path.read_text(encoding="utf-8")


def run_pure_test():
    if shutil.which("g++") is None:
        raise unittest.SkipTest("no g++")
    build = pathlib.Path(tempfile.mkdtemp(prefix="guild-order-skin-"))
    command = ["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-I", str(ROOT)]
    command += [str(READ_TEST), "-o", str(build / "test_guild_order_read")]
    built = subprocess.run(command, capture_output=True, text=True, timeout=180)
    if built.returncode != 0:
        raise AssertionError("compile failed:\n" + built.stdout + built.stderr)
    ran = subprocess.run([str(build / "test_guild_order_read")],
                         capture_output=True, text=True, timeout=120)
    if ran.returncode != 0:
        raise AssertionError("the read policy test failed:\n" + ran.stdout + ran.stderr)


class TestGuildOrderSkin(unittest.TestCase):
    def test_pure_farm_verdict_handles_skin_sources(self):
        run_pure_test()
        policy = read(READ_POLICY)
        if MUTATE:
            policy = policy.replace("bool skinSource, uint16_t skinReq", "bool, uint16_t")
        self.assertIn("bool skinSource, uint16_t skinReq", policy)
        self.assertIn("bool hasTool = true;", policy)
        self.assertIn("if (toolBlocked)", policy)

    def test_skin_index_reads_skin_loot_once(self):
        source = read(SKIN_CPP)
        self.assertIn("skinning_loot_template", source)
        self.assertIn("creature_template_difficulty", source)
        self.assertIn("if (state.loaded)", source)
        self.assertIn("SkinSourcesSnapshot", source)
        self.assertIn("SkinningSkillForMobLevel", source)
        # The same chance floor the farm planner applies: a source the plan
        # would never use is no skin source for the corpse gate either.
        self.assertIn("DropChanceFarmable(chance, false)", source)
        header = read(SKIN_HEADER)
        for symbol in ("struct SkinSource", "LoadSkinSources", "SkinSourcesSnapshot"):
            self.assertIn(symbol, header)

    def test_farm_order_skins_only_its_own_prey(self):
        # The free skin sweep emptied every skinnable corpse around the spot:
        # a Thick Leather order filled its bags with Heavy Leather from mobs
        # the plan never named. While a farm order runs, only its own skin
        # sources may be queued.
        stack = read(LOOT_STACK)
        self.assertIn('runtime/GuildOrderStore.h', stack)
        self.assertIn("FarmOrderSkipsCorpse(bot, creature->GetEntry())", stack)
        self.assertIn("GuildOrderSkinMobFor(bot, creatureEntry)", stack)
        self.assertIn("OrderState::Working", stack)
        self.assertIn("OrderType::Farm", stack)
        grind = read(GRIND_VALUE)
        self.assertIn("ai::GuildOrderSkinMobFor(bot, creature->GetEntry())", grind)
        farm_header = read(ROOT / "forever/src/host/TbHostGuildOrderFarm.h")
        self.assertIn("bool OrderPreyHuntActive(Player* bot);", farm_header)

    def test_preview_verdict_uses_the_live_plan(self):
        # Give and preview must answer with the plan the farm leg runs, not
        # the static "a source exists somewhere" row: Golden Sansam across the
        # sea was accepted and ended nosource 127 s later.
        reads = read(READ_CPP)
        self.assertIn('include "playerbot/GuildOrderSources.h"', reads)
        self.assertIn("verdict.reason = plan.zones.empty() ? plan.verdict : OrderReason::None;", reads)
        addon = read(ROOT / "forever/src/host/TbAddonOrders.cpp")
        self.assertIn('ParseUintOr(Field(rec, "zoneid"))', addon)
        orders = read(ROOT / "forever/src/host/TbHostGuildOrders.cpp")
        self.assertIn("PlanGuildOrderSources(bot, itemId, GuildOrders::OrderType::Farm, false)", orders)

    def test_farm_planner_plans_skin_zones(self):
        farm = read(FARM_CPP)
        if MUTATE:
            farm = farm.replace("source.flag = uint8_t(SourceSkin);", "source.flag = uint8_t(SourceHerb);")
        self.assertIn("#include \"host/TbHostGuildOrderSkin.h\"", farm)
        self.assertIn("tbhost::guild_order_skin::LoadSkinSources();", farm)
        self.assertIn("tbhost::guild_order_skin::SkinSourcesSnapshot()", farm)
        self.assertIn("uint8_t(SourceSkin)", farm)
        self.assertIn("GetAllCreatureData()", farm)
        # The plan gates the bot's own Skinning skill and its knife, and the
        # creature's own level (not the zone's) decides the level window.
        self.assertIn("TortoiseBots::kSkinningKnifeIds", farm)
        self.assertIn("source.flag != SourceSkin", farm)
        self.assertIn("? source.level", farm)
        # Travel uses the skin purpose and does not give the spot up while
        # the bot fights; the node dwell does not apply to it.
        self.assertIn("TravelDestinationPurpose::GatherSkinning", farm)
        self.assertIn("LivingSkinSourceNear", farm)
        self.assertIn("trip.skin", farm)

    def test_read_side_accepts_skin_at_give(self):
        reads = read(READ_CPP)
        if MUTATE:
            reads = reads.replace("row.sources |= SourceSkin;", "")
        self.assertIn("#include \"host/TbHostGuildOrderSkin.h\"", reads)
        self.assertIn("tbhost::guild_order_skin::SkinSourcesSnapshot()", reads)
        self.assertIn("row.sources |= SourceSkin;", reads)
        self.assertIn("row.skinReq = gather->second.skinReq;", reads)
        self.assertIn("FarmSkill BotSkinSkill(Player* bot)", reads)
        self.assertIn("TortoiseBots::kSkinningKnifeIds", reads)
        self.assertIn("(row.sources & SourceSkin) != 0, row.skinReq", reads)

    def test_hostility_gate_is_real(self):
        farm = read(FARM_CPP)
        self.assertIn("bool GuildOrderPreyAttackableByBot(Player* bot, int32_t entry)", farm)
        stubs = read(ROOT / "forever/src/slice/SliceLinkStubs.cpp")
        self.assertNotIn("bool GuildOrderPreyAttackableByBot(Player*, int32_t) { NotePool(); return false; }", stubs)

    def test_player_doc_names_skinning(self):
        doc = read(ROOT / "docs/play/guild-orders.md")
        self.assertIn("skinned from the animals", doc)
        self.assertIn("skinning knife", doc)


if __name__ == "__main__":
    if "--mutate" in sys.argv:
        MUTATE = True
        sys.argv.remove("--mutate")
    unittest.main()
